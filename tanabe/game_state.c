/***************************************************************
 * tanabe/game_state.c : 共有ゲーム状態・排他ロジック実装 (SPEC.md 準拠)
 *
 *   - 共有状態はすべて static (BSS) に配置し、動的確保・スタック圧迫を排除。
 *   - すべてのロック取得は 1(META) -> 2(ACTORS) -> 3(BOMBS) -> 4(MAP)
 *     の厳格な昇順取得・逆順解放を順守する。
 *   - 32bit ソフトウェア乗除算 (__mulsi3/__udivsi3/__umodsi3) 不使用。
 ***************************************************************/
#include <string.h>
#include "tanabe/app_config.h"
#include "tanabe/hal.h"
#include "tanabe/event_queue.h"
#include "tanabe/game_state.h"

#ifdef __GNUC__
#define GS_NOINLINE __attribute__((noinline))
#else
#define GS_NOINLINE
#endif

/* 共有ゲームデータ (すべて BSS 領域) */
static GAME_META     g_game_meta;
static ACTOR_STATE   g_actors[MAX_ACTORS];
static BOMB_STATE    g_bombs[MAX_BOMBS];
static MAP_CELL      g_map_grid[MAP_H][MAP_W];
static unsigned long g_prng_state = 0x2468ACE1UL;

/* 爆発連鎖ワーク (スタック節約のため static 配置) */
static int           g_detonate_queue[MAX_BOMBS];
static int           g_down_killer[MAX_ACTORS];
static unsigned char g_down_x[MAX_ACTORS];
static unsigned char g_down_y[MAX_ACTORS];
static unsigned char g_down_flag[MAX_ACTORS];

/* =============================================================
 * 内部ヘルパ (呼び出し側で必要なロックを取得済みであること)
 * ============================================================= */
static unsigned long gs_rand32(void)
{
    unsigned long x = g_prng_state;
    if (x == 0UL) {
        x = 0x2468ACE1UL;
    }
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g_prng_state = x;
    return x;
}

/* 除算不使用の小範囲剰余 (0..divisor-1, divisor <= 16) */
static int gs_rand_mod_small(int divisor)
{
    int v = (int)(gs_rand32() & 0xFFUL);
    if (divisor <= 1) {
        return 0;
    }
    while (v >= divisor) {
        v -= divisor;
    }
    return v;
}

static unsigned char gs_actor_owner(int actor_id)
{
    switch (actor_id) {
    case ACTOR_P1:   return OWNER_P1;
    case ACTOR_P2:   return OWNER_P2;
    case ACTOR_CPU1: return OWNER_CPU1;
    case ACTOR_CPU2: return OWNER_CPU2;
    default:         return OWNER_NONE;
    }
}

static int gs_owner_to_actor(unsigned char owner)
{
    switch (owner) {
    case OWNER_P1:   return ACTOR_P1;
    case OWNER_P2:   return ACTOR_P2;
    case OWNER_CPU1: return ACTOR_CPU1;
    case OWNER_CPU2: return ACTOR_CPU2;
    default:         return -1;
    }
}

static int gs_actor_is_alive_locked(int actor_id)
{
    if (actor_id < 0 || actor_id >= MAX_ACTORS) {
        return 0;
    }
    return (g_actors[actor_id].active != 0U &&
            g_actors[actor_id].hp > 0U &&
            g_actors[actor_id].respawn_ticks == 0U);
}

static void gs_actor_home(int actor_id, int *hx, int *hy)
{
    switch (actor_id) {
    case ACTOR_P1:
        *hx = 1;
        *hy = 1;
        break;
    case ACTOR_P2:
        *hx = MAP_W - 2;
        *hy = MAP_H - 2;
        break;
    case ACTOR_CPU1:
        *hx = MAP_W - 2;
        *hy = 1;
        break;
    default:
        *hx = 1;
        *hy = MAP_H - 2;
        break;
    }
}

/* 戦況ログ更新 (SEM_MTX_META 保持中または初期化時に呼ぶ) */
static void gs_set_log_locked(const char *msg)
{
    int i = 0;
    if (msg == 0) {
        g_game_meta.log[0] = '\0';
        g_game_meta.log_seq++;
        return;
    }
    while (msg[i] != '\0' && i < (LOG_TEXT_LEN - 1)) {
        g_game_meta.log[i] = msg[i];
        i++;
    }
    g_game_meta.log[i] = '\0';
    g_game_meta.log_seq++;
}

/* 4 隅の 2x2 スポーン周辺 (P1, P2, CPU1, CPU2) は常に通行可能を保証 */
static int gs_is_spawn_safe_zone(int x, int y)
{
    if (x <= 2 && y <= 2) {
        return 1; /* P1: (1,1) */
    }
    if (x >= (MAP_W - 3) && y >= (MAP_H - 3)) {
        return 1; /* P2: (MAP_W-2, MAP_H-2) */
    }
    if (x >= (MAP_W - 3) && y <= 2) {
        return 1; /* CPU1: (MAP_W-2, 1) */
    }
    if (x <= 2 && y >= (MAP_H - 3)) {
        return 1; /* CPU2: (1, MAP_H-2) */
    }
    return 0;
}

static GS_NOINLINE void gs_build_map_locked(unsigned char preset)
{
    int x, y;

    for (y = 0; y < MAP_H; y++) {
        for (x = 0; x < MAP_W; x++) {
            MAP_CELL *c = &g_map_grid[y][x];
            c->owner = OWNER_NONE;
            c->item  = ITEM_NONE;
            c->blast = 0U;

            if (x == 0 || x == MAP_W - 1 || y == 0 || y == MAP_H - 1) {
                c->terrain = TILE_WALL_HARD;
            } else {
                c->terrain = TILE_FLOOR;
            }
        }
    }

    if (preset == 0U) {
        /* プリセット 0 (13x9 ピラー型): 対称ピラー 4 本 + 破壊可能壁 '+' 6 個 */
        for (y = 2; y <= MAP_H - 3; y++) {
            for (x = 2; x <= MAP_W - 3; x++) {
                if (gs_is_spawn_safe_zone(x, y)) {
                    continue;
                }
                if ((y == 2 || y == MAP_H - 3) && (x == 4 || x == MAP_W - 5)) {
                    g_map_grid[y][x].terrain = TILE_WALL_HARD;
                } else if ((y == 2 || y == MAP_H - 3) && x == (MAP_W / 2)) {
                    g_map_grid[y][x].terrain = TILE_WALL_SOFT;
                } else if (y == (MAP_H / 2) &&
                           (x == 3 || x == 5 || x == 7 || x == 9)) {
                    g_map_grid[y][x].terrain = TILE_WALL_SOFT;
                }
            }
        }
    } else {
        /* プリセット 1 (13x9 回廊型): 対称カバー壁 6 個 + 破壊可能壁 '+' 6 個 */
        for (y = 2; y <= MAP_H - 3; y++) {
            for (x = 2; x <= MAP_W - 3; x++) {
                if (gs_is_spawn_safe_zone(x, y)) {
                    continue;
                }
                if ((x == 3 || x == MAP_W - 4) && (y == 3 || y == MAP_H - 4)) {
                    g_map_grid[y][x].terrain = TILE_WALL_HARD;
                } else if (x == (MAP_W / 2) && (y == 2 || y == MAP_H - 3)) {
                    g_map_grid[y][x].terrain = TILE_WALL_HARD;
                } else if ((y == 3 || y == MAP_H - 4) && (x == 5 || x == 7)) {
                    g_map_grid[y][x].terrain = TILE_WALL_SOFT;
                } else if (y == (MAP_H / 2) && (x == 2 || x == MAP_W - 3)) {
                    g_map_grid[y][x].terrain = TILE_WALL_SOFT;
                }
            }
        }
    }
}

/* 陣地塗替えヘルパ (ACTORS + MAP ロック保持中に呼ぶこと、床のみ対象) */
static void gs_claim_cell_locked(int actor_id, int x, int y)
{
    unsigned char my_owner;
    unsigned char prev_owner;

    if (x <= 0 || x >= MAP_W - 1 || y <= 0 || y >= MAP_H - 1) {
        return;
    }
    if (g_map_grid[y][x].terrain != TILE_FLOOR) {
        return;
    }

    my_owner   = gs_actor_owner(actor_id);
    prev_owner = g_map_grid[y][x].owner;

    if (my_owner == OWNER_NONE || prev_owner == my_owner) {
        return;
    }
    if (prev_owner != OWNER_NONE) {
        int prev_actor = gs_owner_to_actor(prev_owner);
        if (prev_actor >= 0 && g_actors[prev_actor].territory > 0U) {
            g_actors[prev_actor].territory--;
        }
    }
    g_map_grid[y][x].owner = my_owner;
    g_actors[actor_id].territory++;
}

/* 陣地の中立化ヘルパ (自爆ダウン時の 3x3 剥がし用、ACTORS + MAP 保持中) */
static void gs_clear_cell_owner_locked(int x, int y)
{
    unsigned char prev_owner;

    if (x <= 0 || x >= MAP_W - 1 || y <= 0 || y >= MAP_H - 1) {
        return;
    }
    if (g_map_grid[y][x].terrain != TILE_FLOOR) {
        return;
    }

    prev_owner = g_map_grid[y][x].owner;
    if (prev_owner != OWNER_NONE) {
        int prev_actor = gs_owner_to_actor(prev_owner);
        if (prev_actor >= 0 && g_actors[prev_actor].territory > 0U) {
            g_actors[prev_actor].territory--;
        }
        g_map_grid[y][x].owner = OWNER_NONE;
    }
}

/* 周囲 3x3 の床マス一括塗り替え (owner_id < 0 なら中立化、ACTORS + MAP 保持中) */
static void gs_paint_area_3x3_locked(int owner_id, int cx, int cy)
{
    int dy, dx;
    for (dy = -1; dy <= 1; dy++) {
        for (dx = -1; dx <= 1; dx++) {
            int nx = cx + dx;
            int ny = cy + dy;
            if (owner_id >= 0 && owner_id < MAX_ACTORS) {
                gs_claim_cell_locked(owner_id, nx, ny);
            } else {
                gs_clear_cell_owner_locked(nx, ny);
            }
        }
    }
}

/* 周囲十字 1 マスの床マス塗り替え (HP 満タン時の H アイテム効果) */
static void gs_paint_cross1_locked(int owner_id, int cx, int cy)
{
    gs_claim_cell_locked(owner_id, cx, cy);
    gs_claim_cell_locked(owner_id, cx, cy - 1);
    gs_claim_cell_locked(owner_id, cx, cy + 1);
    gs_claim_cell_locked(owner_id, cx - 1, cy);
    gs_claim_cell_locked(owner_id, cx + 1, cy);
}

/* アイテム取得ヘルパ (ACTORS + MAP ロック保持中に呼ぶこと、2重取得防止) */
static unsigned char gs_pickup_item_locked(int actor_id, int x, int y, int *heal_painted)
{
    unsigned char item = g_map_grid[y][x].item;

    if (heal_painted != 0) {
        *heal_painted = 0;
    }
    if (item == ITEM_NONE) {
        return ITEM_NONE;
    }

    /* 取得・効果反映・マス消去を 1 つのクリティカルセクション内で完結 */
    g_map_grid[y][x].item = ITEM_NONE;
    if (item == ITEM_PAINT) {
        /* P: 周囲 3x3 の床マスを自陣に一括塗り替え */
        gs_paint_area_3x3_locked(actor_id, x, y);
    } else if (item == ITEM_HEAL) {
        /* H: HP +1 (上限 5。満タン時は周囲十字 1 マスを自陣塗り替え) */
        if (g_actors[actor_id].hp < MAX_HP) {
            g_actors[actor_id].hp++;
        } else {
            gs_paint_cross1_locked(actor_id, x, y);
            if (heal_painted != 0) {
                *heal_painted = 1;
            }
        }
    } else if (item == ITEM_SHIELD) {
        /* S: シールド付与 (爆発 1 回無効化) */
        g_actors[actor_id].shield = 1U;
    }
    return item;
}

static int gs_cell_occupied_locked(int skip_actor, int x, int y)
{
    int i;
    for (i = 0; i < MAX_ACTORS; i++) {
        if (i != skip_actor && gs_actor_is_alive_locked(i) &&
            (int)g_actors[i].x == x && (int)g_actors[i].y == y) {
            return 1;
        }
    }
    return 0;
}

static int gs_bomb_at_locked(int x, int y)
{
    int k;
    for (k = 0; k < MAX_BOMBS; k++) {
        if (g_bombs[k].active && (int)g_bombs[k].x == x && (int)g_bombs[k].y == y) {
            return k;
        }
    }
    return -1;
}

static int gs_abs_int(int v)
{
    return (v < 0) ? -v : v;
}

/* リスポーン先: 初期スポーン座標に最も近い空き床マスを選択 (ACTORS + BOMBS + MAP 保持中) */
static void gs_find_respawn_cell_locked(int actor_id, int check_bombs, int *out_x, int *out_y)
{
    int hx, hy;
    int x, y;
    int best_x, best_y;
    int best_cost = 9999;

    gs_actor_home(actor_id, &hx, &hy);
    best_x = hx;
    best_y = hy;

    for (y = 1; y < MAP_H - 1; y++) {
        for (x = 1; x < MAP_W - 1; x++) {
            int cost;
            if (g_map_grid[y][x].terrain != TILE_FLOOR) {
                continue;
            }
            if (gs_cell_occupied_locked(actor_id, x, y)) {
                continue;
            }
            cost = (gs_abs_int(x - hx) + gs_abs_int(y - hy)) * 2;
            if (check_bombs && gs_bomb_at_locked(x, y) >= 0) {
                cost += 1;
            }
            if (cost < best_cost) {
                best_cost = cost;
                best_x = x;
                best_y = y;
            }
        }
    }
    *out_x = best_x;
    *out_y = best_y;
}

static int gs_place_bomb_locked(int actor_id, unsigned short cd_ticks)
{
    int k;
    int bx = (int)g_actors[actor_id].x;
    int by = (int)g_actors[actor_id].y;

    if (!gs_actor_is_alive_locked(actor_id) || g_actors[actor_id].cooldown > 0U) {
        return 0;
    }
    if (gs_bomb_at_locked(bx, by) >= 0) {
        return 0;
    }

    for (k = 0; k < MAX_BOMBS; k++) {
        if (!g_bombs[k].active) {
            g_bombs[k].active     = 1U;
            g_bombs[k].x          = (unsigned char)bx;
            g_bombs[k].y          = (unsigned char)by;
            g_bombs[k].owner      = (unsigned char)actor_id;
            g_bombs[k].ticks_left = BOMB_FUSE_TICKS;
            g_bombs[k].pad_align  = 0U;
            g_actors[actor_id].cooldown = cd_ticks;
            return 1;
        }
    }
    return 0;
}

/* 1 歩移動の共通本体 (ACTORS + MAP ロック保持中に呼ぶこと。ボム上は素通り可能) */
static int gs_move_actor_locked(int actor_id, unsigned char dir,
                                unsigned char *out_item, int *out_heal_painted)
{
    int nx, ny;

    if (out_item != 0) {
        *out_item = ITEM_NONE;
    }
    if (out_heal_painted != 0) {
        *out_heal_painted = 0;
    }
    if (!gs_actor_is_alive_locked(actor_id)) {
        return 0;
    }

    g_actors[actor_id].facing = (unsigned char)(dir & 3U);

    nx = (int)g_actors[actor_id].x;
    ny = (int)g_actors[actor_id].y;
    switch (dir & 3U) {
    case DIR_UP:    ny--; break;
    case DIR_DOWN:  ny++; break;
    case DIR_LEFT:  nx--; break;
    case DIR_RIGHT: nx++; break;
    default: break;
    }

    if (nx < 0 || nx >= MAP_W || ny < 0 || ny >= MAP_H) {
        return 0;
    }
    if (g_map_grid[ny][nx].terrain != TILE_FLOOR) {
        return 0;
    }
    if (gs_cell_occupied_locked(actor_id, nx, ny)) {
        return 0;
    }

    g_actors[actor_id].x = (unsigned char)nx;
    g_actors[actor_id].y = (unsigned char)ny;
    gs_claim_cell_locked(actor_id, nx, ny);
    if (out_item != 0) {
        *out_item = gs_pickup_item_locked(actor_id, nx, ny, out_heal_painted);
    } else {
        (void)gs_pickup_item_locked(actor_id, nx, ny, 0);
    }
    return 1;
}

static GS_NOINLINE void gs_setup_world_locked(unsigned char map_preset,
                                              unsigned char cpu_enable,
                                              unsigned char short_time,
                                              int read_timer)
{
    unsigned char prev_gen = g_game_meta.reset_gen;
    unsigned char prev_sw  = g_game_meta.sw_snapshot;
    unsigned char prev_btn = g_game_meta.btn_snapshot;
    unsigned long prev_io  = g_game_meta.io_ticks;
    unsigned long prev_dr  = g_game_meta.draw_frames;
    unsigned long gen_mix;

    memset(&g_game_meta, 0, sizeof(g_game_meta));
    memset(g_actors, 0, sizeof(g_actors));
    memset(g_bombs, 0, sizeof(g_bombs));

    g_game_meta.state        = STATE_READY;
    g_game_meta.map_preset   = (map_preset != 0U) ? 1U : 0U;
    g_game_meta.sw_snapshot  = prev_sw;
    g_game_meta.btn_snapshot = prev_btn;
    g_game_meta.cpu_enabled  = (cpu_enable != 0U) ? 1U : 0U;
    g_game_meta.winner       = WINNER_NONE;
    g_game_meta.end_reason   = END_REASON_NONE;
    g_game_meta.reset_gen    = (unsigned char)(prev_gen + 1U);
    g_game_meta.short_time   = (short_time != 0U) ? 1U : 0U;
    g_game_meta.ready_ticks  = READY_DURATION_TICKS;
    g_game_meta.time_ticks   = g_game_meta.short_time
                               ? MATCH_TIME_SHORT_TICKS
                               : MATCH_TIME_LONG_TICKS;
    g_game_meta.io_ticks     = prev_io;
    g_game_meta.draw_frames  = prev_dr;

    gs_build_map_locked(g_game_meta.map_preset);

    /* P1: 左上 (1, 1) */
    g_actors[ACTOR_P1].active    = 1U;
    g_actors[ACTOR_P1].x         = 1U;
    g_actors[ACTOR_P1].y         = 1U;
    g_actors[ACTOR_P1].facing    = DIR_RIGHT;
    g_actors[ACTOR_P1].hp        = INITIAL_HP;
    g_actors[ACTOR_P1].territory = 1U;
    g_map_grid[1][1].owner       = OWNER_P1;

    /* P2: 右下 (MAP_W-2, MAP_H-2) */
    g_actors[ACTOR_P2].active    = 1U;
    g_actors[ACTOR_P2].x         = (unsigned char)(MAP_W - 2);
    g_actors[ACTOR_P2].y         = (unsigned char)(MAP_H - 2);
    g_actors[ACTOR_P2].facing    = DIR_LEFT;
    g_actors[ACTOR_P2].hp        = INITIAL_HP;
    g_actors[ACTOR_P2].territory = 1U;
    g_map_grid[MAP_H - 2][MAP_W - 2].owner = OWNER_P2;

    /* CPU1: 右上 / CPU2: 左下 (B5=1 で有効化) */
    g_actors[ACTOR_CPU1].active  = g_game_meta.cpu_enabled;
    g_actors[ACTOR_CPU1].x       = (unsigned char)(MAP_W - 2);
    g_actors[ACTOR_CPU1].y       = 1U;
    g_actors[ACTOR_CPU1].facing  = DIR_LEFT;
    g_actors[ACTOR_CPU1].hp      = INITIAL_HP;
    if (g_actors[ACTOR_CPU1].active) {
        g_actors[ACTOR_CPU1].territory = 1U;
        g_map_grid[1][MAP_W - 2].owner = OWNER_CPU1;
    }

    g_actors[ACTOR_CPU2].active  = g_game_meta.cpu_enabled;
    g_actors[ACTOR_CPU2].x       = 1U;
    g_actors[ACTOR_CPU2].y       = (unsigned char)(MAP_H - 2);
    g_actors[ACTOR_CPU2].facing  = DIR_RIGHT;
    g_actors[ACTOR_CPU2].hp      = INITIAL_HP;
    if (g_actors[ACTOR_CPU2].active) {
        g_actors[ACTOR_CPU2].territory = 1U;
        g_map_grid[MAP_H - 2][1].owner = OWNER_CPU2;
    }

    /* 乱数シード混合 (__mulsi3 不使用・シフト/XOR のみ。TCN1 はタイマ起動後のみ読取) */
    gen_mix = (unsigned long)g_game_meta.reset_gen;
    gen_mix = (gen_mix << 21) ^ (gen_mix << 11) ^ (gen_mix << 3) ^ gen_mix;
    g_prng_state ^= gen_mix ^ 0x13579BDFUL;
    if (read_timer) {
        g_prng_state ^= ((unsigned long)hal_read_tcn1() << 16) ^
                        (unsigned long)hal_read_tcn1();
    }
    if (g_prng_state == 0UL) {
        g_prng_state = 0xCAFEBABEUL;
    }

    gs_set_log_locked("READY... 3");
}

/* =============================================================
 * 公開 API: 初期化・リセット・IO 状態同期
 * ============================================================= */
void gs_init_world(unsigned char map_preset, unsigned char cpu_enable, unsigned char short_time)
{
    g_game_meta.reset_gen = 0U;
    g_prng_state = 0x12345678UL ^
                   ((unsigned long)map_preset << 8) ^
                   ((unsigned long)cpu_enable << 4) ^
                   ((unsigned long)short_time << 2);
    gs_setup_world_locked(map_preset, cpu_enable, short_time, 0);
}

void gs_reset_world(unsigned char map_preset, unsigned char cpu_enable, unsigned char short_time)
{
    /* ロック階層厳守: META(1) -> ACTORS(2) -> BOMBS(3) -> MAP(4) */
    P(SEM_MTX_META);
    P(SEM_MTX_ACTORS);
    P(SEM_MTX_BOMBS);
    P(SEM_MTX_MAP);

    /* キュー内の残留イベントを世代番号更新で無効化 */
    ev_queue_invalidate_pending();

    /* STATE_INIT -> STATE_READY 遷移相当の再構築 (B4/B5/B6 を再反映) */
    g_game_meta.state = STATE_INIT;
    gs_setup_world_locked(map_preset, cpu_enable, short_time, 1);

    /* 逆順解放: MAP(4) -> BOMBS(3) -> ACTORS(2) -> META(1) */
    V(SEM_MTX_MAP);
    V(SEM_MTX_BOMBS);
    V(SEM_MTX_ACTORS);
    V(SEM_MTX_META);
}

/* B5 の実行中切替で CPU1/CPU2 の有効/無効を安全に反映 (ACTORS(2) -> MAP(4)) */
static void gs_apply_cpu_enable(unsigned char cpu_enable)
{
    int cid;

    P(SEM_MTX_ACTORS);
    P(SEM_MTX_MAP);

    for (cid = ACTOR_CPU1; cid <= ACTOR_CPU2; cid++) {
        if (cpu_enable) {
            if (!g_actors[cid].active) {
                int sx, sy;
                gs_find_respawn_cell_locked(cid, 0, &sx, &sy);
                g_actors[cid].x             = (unsigned char)sx;
                g_actors[cid].y             = (unsigned char)sy;
                g_actors[cid].hp            = INITIAL_HP;
                g_actors[cid].shield        = 0U;
                g_actors[cid].respawn_ticks = 0U;
                g_actors[cid].invinc_ticks  = 0U;
                g_actors[cid].cooldown      = 0U;
                g_actors[cid].active        = 1U;
                gs_claim_cell_locked(cid, sx, sy);
            }
        } else {
            g_actors[cid].active        = 0U;
            g_actors[cid].respawn_ticks = 0U;
            g_actors[cid].invinc_ticks  = 0U;
        }
    }

    V(SEM_MTX_MAP);
    V(SEM_MTX_ACTORS);
}

unsigned char gs_sync_io_state(unsigned char sw, unsigned char btn)
{
    unsigned char cur_state;
    unsigned char new_cpu = (sw & SW_CPU_ENABLE) ? 1U : 0U;
    int cpu_changed = 0;

    /* ロック階層 1 のみ短時間取得 */
    P(SEM_MTX_META);
    g_game_meta.sw_snapshot  = sw;
    g_game_meta.btn_snapshot = btn;
    g_game_meta.io_ticks++;

    if (g_game_meta.state == STATE_PLAY && (sw & SW_RESET_PAUSE)) {
        g_game_meta.state = STATE_PAUSE;
        gs_set_log_locked("PAUSED (PD0+PD2:RST)");
    } else if (g_game_meta.state == STATE_PAUSE && !(sw & SW_RESET_PAUSE)) {
        g_game_meta.state = STATE_PLAY;
        gs_set_log_locked("RESUMED");
    }

    if (g_game_meta.state != STATE_RESULT && new_cpu != g_game_meta.cpu_enabled) {
        g_game_meta.cpu_enabled = new_cpu;
        cpu_changed = 1;
    }

    cur_state = g_game_meta.state;
    V(SEM_MTX_META);

    /* META 解放後に ACTORS(2) -> MAP(4) で CPU 有効状態を反映 */
    if (cpu_changed) {
        gs_apply_cpu_enable(new_cpu);
    }

    return cur_state;
}

/* =============================================================
 * 公開 API: プレイヤー移動・ボム設置 (PD1/PD3 専用、B4 非依存)
 * ============================================================= */
int gs_try_move_actor_gen(int actor_id, unsigned char dir, unsigned char ev_gen)
{
    int moved = 0;
    unsigned char picked = ITEM_NONE;
    int heal_painted = 0;

    if (actor_id < 0 || actor_id >= MAX_ACTORS) {
        return 0;
    }

    /* ロック階層厳守: META(1) -> ACTORS(2) -> MAP(4) */
    P(SEM_MTX_META);
    P(SEM_MTX_ACTORS);
    P(SEM_MTX_MAP);

    if (g_game_meta.state == STATE_PLAY && ev_gen == ev_queue_current_gen()) {
        moved = gs_move_actor_locked(actor_id, dir, &picked, &heal_painted);
        if (picked != ITEM_NONE) {
            if (actor_id == ACTOR_P1) {
                if (picked == ITEM_PAINT)       gs_set_log_locked("P1 PAINT 3x3!");
                else if (picked == ITEM_HEAL)   gs_set_log_locked(heal_painted ? "P1 HEAL PAINT!" : "P1 HEAL +1HP!");
                else if (picked == ITEM_SHIELD) gs_set_log_locked("P1 GOT SHIELD!");
            } else if (actor_id == ACTOR_P2) {
                if (picked == ITEM_PAINT)       gs_set_log_locked("P2 PAINT 3x3!");
                else if (picked == ITEM_HEAL)   gs_set_log_locked(heal_painted ? "P2 HEAL PAINT!" : "P2 HEAL +1HP!");
                else if (picked == ITEM_SHIELD) gs_set_log_locked("P2 GOT SHIELD!");
            }
        }
    }

    /* 逆順解放: MAP(4) -> ACTORS(2) -> META(1) */
    V(SEM_MTX_MAP);
    V(SEM_MTX_ACTORS);
    V(SEM_MTX_META);

    return moved;
}

int gs_try_move_actor(int actor_id, unsigned char dir)
{
    return gs_try_move_actor_gen(actor_id, dir, ev_queue_current_gen());
}

int gs_place_bomb_gen(int actor_id, unsigned char ev_gen)
{
    int ok = 0;

    if (actor_id != ACTOR_P1 && actor_id != ACTOR_P2) {
        return 0;
    }

    /* ロック階層厳守: META(1) -> ACTORS(2) -> BOMBS(3) -> MAP(4) */
    P(SEM_MTX_META);
    if (g_game_meta.state != STATE_PLAY || ev_gen != ev_queue_current_gen()) {
        V(SEM_MTX_META);
        return 0;
    }

    P(SEM_MTX_ACTORS);
    P(SEM_MTX_BOMBS);
    P(SEM_MTX_MAP);

    ok = gs_place_bomb_locked(actor_id, BOMB_CD_TICKS);
    if (ok) {
        gs_set_log_locked((actor_id == ACTOR_P1) ? "P1 SET BOMB!" : "P2 SET BOMB!");
    }

    /* 逆順解放: MAP(4) -> BOMBS(3) -> ACTORS(2) -> META(1) */
    V(SEM_MTX_MAP);
    V(SEM_MTX_BOMBS);
    V(SEM_MTX_ACTORS);
    V(SEM_MTX_META);

    return ok;
}

int gs_place_bomb(int actor_id)
{
    return gs_place_bomb_gen(actor_id, ev_queue_current_gen());
}

/* =============================================================
 * 公開 API: Task_RNG (250ms 周期: READY・爆発・リスポーン・アイテム・時間)
 * ============================================================= */
#define RNG_EV_NONE    0
#define RNG_EV_BOOM    1
#define RNG_EV_SHIELD  2
#define RNG_EV_HIT     3
#define RNG_EV_DOWN    4
#define RNG_EV_CPU_KO  5

/* 1 マスの爆発処理 (ACTORS(2) -> BOMBS(3) -> MAP(4) 保持中に呼ぶこと) */
static void gs_blast_cell_locked(int owner_id, int cx, int cy,
                                 unsigned char *hit_mask, int *ev_flag,
                                 int *q_tail)
{
    int a;
    int other_bomb;

    /* 破壊可能壁の消去 */
    if (g_map_grid[cy][cx].terrain == TILE_WALL_SOFT) {
        g_map_grid[cy][cx].terrain = TILE_FLOOR;
    }

    /* 陣地オーナー塗替え (爆発エフェクト設定) */
    g_map_grid[cy][cx].blast = BLAST_FLASH_TICKS;
    gs_claim_cell_locked(owner_id, cx, cy);

    /* 連鎖爆発チェック */
    other_bomb = gs_bomb_at_locked(cx, cy);
    if (other_bomb >= 0 && g_bombs[other_bomb].active) {
        g_bombs[other_bomb].active = 0U;
        if (*q_tail < MAX_BOMBS) {
            g_detonate_queue[(*q_tail)++] = other_bomb;
        }
    }

    /* 範囲内アクターへのダメージ判定 (同一爆発で 1 回まで) */
    for (a = 0; a < MAX_ACTORS; a++) {
        unsigned char amask = (unsigned char)(1U << a);
        if (!gs_actor_is_alive_locked(a)) {
            continue;
        }
        if ((int)g_actors[a].x == cx && (int)g_actors[a].y == cy &&
            ((*hit_mask & amask) == 0U)) {
            *hit_mask = (unsigned char)(*hit_mask | amask);

            if (g_actors[a].invinc_ticks > 0U) {
                /* リスポーン直後の無敵時間: ダメージ・シールド消費なし */
                continue;
            }
            if (g_actors[a].shield > 0U) {
                /* シールド消費でダメージ無効化 */
                g_actors[a].shield = 0U;
                if (*ev_flag < RNG_EV_SHIELD) {
                    *ev_flag = RNG_EV_SHIELD;
                }
            } else {
                g_actors[a].hp--;
                if (g_actors[a].hp == 0U) {
                    /* ダウン状態へ遷移 (プレイヤー 2.0s / CPU 3.0s) */
                    g_actors[a].shield        = 0U;
                    g_actors[a].cooldown      = 0U;
                    g_actors[a].respawn_ticks = (a >= ACTOR_CPU1)
                                                ? CPU_RESPAWN_TICKS
                                                : PLAYER_RESPAWN_TICKS;
                    /* 3x3 ペナルティ/撃破ボーナスは爆風適用後に確定させる */
                    g_down_flag[a]   = 1U;
                    g_down_killer[a] = (owner_id == a) ? -1 : owner_id;
                    g_down_x[a]      = (unsigned char)cx;
                    g_down_y[a]      = (unsigned char)cy;
                    if (a >= ACTOR_CPU1 && owner_id >= ACTOR_P1 && owner_id <= ACTOR_P2) {
                        *ev_flag = RNG_EV_CPU_KO;
                    } else if (*ev_flag < RNG_EV_DOWN) {
                        *ev_flag = RNG_EV_DOWN;
                    }
                } else {
                    if (*ev_flag < RNG_EV_HIT) {
                        *ev_flag = RNG_EV_HIT;
                    }
                }
            }
        }
    }
}

static GS_NOINLINE void gs_detonate_all_locked(int q_count, int *ev_flag)
{
    static const int dx[4] = { 0,  0, -1, 1 };
    static const int dy[4] = { -1, 1,  0, 0 };
    int q_head = 0;
    int q_tail = q_count;
    int a;

    for (a = 0; a < MAX_ACTORS; a++) {
        g_down_flag[a] = 0U;
    }

    while (q_head < q_tail) {
        int bidx = g_detonate_queue[q_head++];
        int bx = (int)g_bombs[bidx].x;
        int by = (int)g_bombs[bidx].y;
        int owner_id = (int)g_bombs[bidx].owner;
        unsigned char hit_mask = 0U;
        int d, step;

        if (*ev_flag < RNG_EV_BOOM) {
            *ev_flag = RNG_EV_BOOM;
        }

        /* 中心セル */
        gs_blast_cell_locked(owner_id, bx, by, &hit_mask, ev_flag, &q_tail);

        /* 十字 2 マスへ伝播 */
        for (d = 0; d < 4; d++) {
            for (step = 1; step <= BOMB_BLAST_RANGE; step++) {
                int cx = bx + dx[d] * step;
                int cy = by + dy[d] * step;
                unsigned char prev_terrain;

                if (cx < 0 || cx >= MAP_W || cy < 0 || cy >= MAP_H) {
                    break;
                }
                prev_terrain = g_map_grid[cy][cx].terrain;
                if (prev_terrain == TILE_WALL_HARD) {
                    break; /* 破壊不可壁で遮断 */
                }
                gs_blast_cell_locked(owner_id, cx, cy, &hit_mask, ev_flag, &q_tail);
                if (prev_terrain == TILE_WALL_SOFT) {
                    break; /* 破壊可能壁は壊してその先を遮断 */
                }
            }
        }
    }

    /* ダウン発生地点の周囲 3x3 塗り替え (相手撃破→攻撃者陣地 / 自爆→中立 '.') */
    for (a = 0; a < MAX_ACTORS; a++) {
        if (g_down_flag[a]) {
            gs_paint_area_3x3_locked(g_down_killer[a], (int)g_down_x[a], (int)g_down_y[a]);
            g_down_flag[a] = 0U;
        }
    }
}

static GS_NOINLINE void gs_try_spawn_item_locked(void)
{
    int x, y;
    unsigned int item_count = 0U;
    int tries;

    for (y = 1; y < MAP_H - 1; y++) {
        for (x = 1; x < MAP_W - 1; x++) {
            if (g_map_grid[y][x].item != ITEM_NONE) {
                item_count++;
            }
        }
    }
    if (item_count >= MAX_ITEMS_ON_MAP) {
        return;
    }

    /* 250ms ごとに約 25% 確率で湧かせる */
    if ((gs_rand32() & 3UL) != 0UL) {
        return;
    }

    for (tries = 0; tries < 12; tries++) {
        int rx = 1 + gs_rand_mod_small(MAP_W - 2);
        int ry = 1 + gs_rand_mod_small(MAP_H - 2);

        if (g_map_grid[ry][rx].terrain != TILE_FLOOR ||
            g_map_grid[ry][rx].item != ITEM_NONE) {
            continue;
        }
        if (gs_cell_occupied_locked(-1, rx, ry) || gs_bomb_at_locked(rx, ry) >= 0) {
            continue;
        }

        /* P(Paint): 50% / H(Heal): 25% / S(Shield): 25% (ビットマスクのみ) */
        {
            unsigned long r = gs_rand32() & 3UL;
            if (r < 2UL) {
                g_map_grid[ry][rx].item = ITEM_PAINT;
            } else if (r == 2UL) {
                g_map_grid[ry][rx].item = ITEM_HEAL;
            } else {
                g_map_grid[ry][rx].item = ITEM_SHIELD;
            }
        }
        return;
    }
}

void gs_rng_tick(void)
{
    int playing = 0;
    int ev_flag = RNG_EV_NONE;
    int i, k, x, y;
    int det_count = 0;

    /* 1. 状態確認 & STATE_READY カウントダウン進行 (META ロックのみ) */
    P(SEM_MTX_META);
    if (g_game_meta.state == STATE_READY) {
        if (g_game_meta.ready_ticks > 0U) {
            g_game_meta.ready_ticks--;
        }
        if (g_game_meta.ready_ticks == 0U) {
            g_game_meta.state = STATE_PLAY;
            gs_set_log_locked("GO! BATTLE START!");
        } else if (g_game_meta.ready_ticks == 8U) {
            gs_set_log_locked("READY... 2");
        } else if (g_game_meta.ready_ticks == 4U) {
            gs_set_log_locked("READY... 1");
        }
        V(SEM_MTX_META);
        return;
    }
    playing = (g_game_meta.state == STATE_PLAY);
    V(SEM_MTX_META);
    if (!playing) {
        return;
    }

    /* 2. クールダウン・無敵・リスポーン・爆発・アイテム湧き
     *    ロック階層厳守: ACTORS(2) -> BOMBS(3) -> MAP(4) */
    P(SEM_MTX_ACTORS);
    P(SEM_MTX_BOMBS);
    P(SEM_MTX_MAP);

    for (i = 0; i < MAX_ACTORS; i++) {
        if (!g_actors[i].active) {
            continue;
        }
        if (g_actors[i].cooldown > 0U) {
            g_actors[i].cooldown--;
        }
        if (g_actors[i].invinc_ticks > 0U) {
            g_actors[i].invinc_ticks--;
        }
        if (g_actors[i].respawn_ticks > 0U) {
            g_actors[i].respawn_ticks--;
            if (g_actors[i].respawn_ticks == 0U) {
                int rx, ry;
                gs_find_respawn_cell_locked(i, 1, &rx, &ry);
                g_actors[i].x            = (unsigned char)rx;
                g_actors[i].y            = (unsigned char)ry;
                g_actors[i].hp           = INITIAL_HP;
                g_actors[i].shield       = 0U;
                g_actors[i].cooldown     = 0U;
                g_actors[i].invinc_ticks = INVINCIBLE_TICKS;
                gs_claim_cell_locked(i, rx, ry);
            }
        }
    }

    /* 爆発エフェクト減算 */
    for (y = 0; y < MAP_H; y++) {
        for (x = 0; x < MAP_W; x++) {
            if (g_map_grid[y][x].blast > 0U) {
                g_map_grid[y][x].blast--;
            }
        }
    }

    /* ボムカウントダウンと起爆リスト収集 */
    for (k = 0; k < MAX_BOMBS; k++) {
        if (g_bombs[k].active) {
            if (g_bombs[k].ticks_left > 0U) {
                g_bombs[k].ticks_left--;
            }
            if (g_bombs[k].ticks_left == 0U) {
                g_bombs[k].active = 0U;
                if (det_count < MAX_BOMBS) {
                    g_detonate_queue[det_count++] = k;
                }
            }
        }
    }

    if (det_count > 0) {
        gs_detonate_all_locked(det_count, &ev_flag);
    }

    /* タイマ起動後の TCN1 下位ビットを PRNG に軽く混合 */
    g_prng_state ^= (unsigned long)hal_read_tcn1();
    gs_try_spawn_item_locked();

    /* 逆順解放: MAP(4) -> BOMBS(3) -> ACTORS(2) */
    V(SEM_MTX_MAP);
    V(SEM_MTX_BOMBS);
    V(SEM_MTX_ACTORS);

    /* 3. 制限時間カウントダウン & 終了判定 (TERR のみで勝敗決定、KO 即終了なし)
     *    ロック階層厳守: META(1) -> ACTORS(2) */
    P(SEM_MTX_META);
    P(SEM_MTX_ACTORS);

    if (g_game_meta.state == STATE_PLAY) {
        if (ev_flag == RNG_EV_CPU_KO) {
            gs_set_log_locked("CPU KO! +3x3 BONUS!");
        } else if (ev_flag == RNG_EV_DOWN) {
            gs_set_log_locked("DOWN! 3x3 PAINTED!");
        } else if (ev_flag == RNG_EV_HIT) {
            gs_set_log_locked("BOOM! DIRECT HIT!");
        } else if (ev_flag == RNG_EV_SHIELD) {
            gs_set_log_locked("SHIELD BLOCKED!");
        } else if (ev_flag == RNG_EV_BOOM) {
            gs_set_log_locked("BOMB EXPLODED!");
        }

        if (g_game_meta.time_ticks > 0U) {
            g_game_meta.time_ticks--;
        }

        if (g_game_meta.time_ticks == 0U) {
            g_game_meta.state      = STATE_RESULT;
            g_game_meta.end_reason = END_REASON_TIMEUP;

            if (g_actors[ACTOR_P1].territory > g_actors[ACTOR_P2].territory) {
                g_game_meta.winner = WINNER_P1;
            } else if (g_actors[ACTOR_P2].territory > g_actors[ACTOR_P1].territory) {
                g_game_meta.winner = WINNER_P2;
            } else {
                g_game_meta.winner = WINNER_DRAW;
            }

            gs_set_log_locked("TIME UP!");
        }
    }

    /* 逆順解放: ACTORS(2) -> META(1) */
    V(SEM_MTX_ACTORS);
    V(SEM_MTX_META);
}

/* =============================================================
 * 公開 API: Task_CPU (500ms 周期: 自律回避・ボム・接近アルゴリズム)
 * ============================================================= */
static int gs_cell_in_bomb_danger_locked(int cx, int cy, int max_ticks)
{
    int k;
    for (k = 0; k < MAX_BOMBS; k++) {
        int bx, by, dist;
        if (!g_bombs[k].active) {
            continue;
        }
        if ((int)g_bombs[k].ticks_left > max_ticks) {
            continue;
        }
        bx = (int)g_bombs[k].x;
        by = (int)g_bombs[k].y;
        if (bx == cx) {
            dist = gs_abs_int(by - cy);
            if (dist <= BOMB_BLAST_RANGE) {
                return 1;
            }
        } else if (by == cy) {
            dist = gs_abs_int(bx - cx);
            if (dist <= BOMB_BLAST_RANGE) {
                return 1;
            }
        }
    }
    return 0;
}

static GS_NOINLINE void gs_cpu_step_one_locked(int cid)
{
    static const int dx[4] = { 0,  0, -1, 1 };
    static const int dy[4] = { -1, 1,  0, 0 };
    int cx = (int)g_actors[cid].x;
    int cy = (int)g_actors[cid].y;
    int in_danger;
    int d;
    int best_dir = -1;
    int best_val = -10000;
    int tx = -1, ty = -1;
    int best_dist = 9999;

    if (!gs_actor_is_alive_locked(cid)) {
        return;
    }

    in_danger = gs_cell_in_bomb_danger_locked(cx, cy, (int)BOMB_FUSE_TICKS);

    /* 1. 危険でない場合、敵プレイヤーやソフト壁が十字2マス以内ならボム設置検討 */
    if (!in_danger && g_actors[cid].cooldown == 0U && gs_bomb_at_locked(cx, cy) < 0) {
        int want_bomb = 0;
        int has_escape = 0;
        int p;

        for (p = ACTOR_P1; p <= ACTOR_P2; p++) {
            if (gs_actor_is_alive_locked(p)) {
                int md = gs_abs_int((int)g_actors[p].x - cx) +
                         gs_abs_int((int)g_actors[p].y - cy);
                if (md <= 2) {
                    want_bomb = 1;
                }
            }
        }
        if (!want_bomb) {
            for (d = 0; d < 4; d++) {
                int nx = cx + dx[d];
                int ny = cy + dy[d];
                if (nx >= 0 && nx < MAP_W && ny >= 0 && ny < MAP_H &&
                    g_map_grid[ny][nx].terrain == TILE_WALL_SOFT) {
                    want_bomb = 1;
                    break;
                }
            }
        }
        if (want_bomb) {
            for (d = 0; d < 4; d++) {
                int nx = cx + dx[d];
                int ny = cy + dy[d];
                if (nx >= 0 && nx < MAP_W && ny >= 0 && ny < MAP_H &&
                    g_map_grid[ny][nx].terrain == TILE_FLOOR &&
                    !gs_cell_occupied_locked(cid, nx, ny)) {
                    has_escape = 1;
                    break;
                }
            }
        }
        if (want_bomb && has_escape) {
            (void)gs_place_bomb_locked(cid, CPU_BOMB_CD_TICKS);
            return;
        }
    }

    /* 2. 最寄りアイテムを探索、なければ最寄り生存プレイヤーを目標にする */
    {
        int x, y;
        for (y = 1; y < MAP_H - 1; y++) {
            for (x = 1; x < MAP_W - 1; x++) {
                if (g_map_grid[y][x].item != ITEM_NONE) {
                    int dist = gs_abs_int(x - cx) + gs_abs_int(y - cy);
                    if (dist < best_dist) {
                        best_dist = dist;
                        tx = x;
                        ty = y;
                    }
                }
            }
        }
    }
    if (tx < 0) {
        int p;
        for (p = ACTOR_P1; p <= ACTOR_P2; p++) {
            if (gs_actor_is_alive_locked(p)) {
                int dist = gs_abs_int((int)g_actors[p].x - cx) +
                           gs_abs_int((int)g_actors[p].y - cy);
                if (dist < best_dist) {
                    best_dist = dist;
                    tx = (int)g_actors[p].x;
                    ty = (int)g_actors[p].y;
                }
            }
        }
    }

    /* 3. 4 方向の候補を評価して最適な 1 歩を選択 */
    {
        unsigned char my_owner = gs_actor_owner(cid);
        int start_d = (int)(gs_rand32() & 3UL);
        int i;

        for (i = 0; i < 4; i++) {
            int dir = (start_d + i) & 3;
            int nx = cx + dx[dir];
            int ny = cy + dy[dir];
            int sc = 0;

            if (nx < 0 || nx >= MAP_W || ny < 0 || ny >= MAP_H) {
                continue;
            }
            if (g_map_grid[ny][nx].terrain != TILE_FLOOR) {
                continue;
            }
            if (gs_cell_occupied_locked(cid, nx, ny)) {
                continue;
            }

            if (gs_cell_in_bomb_danger_locked(nx, ny, (int)BOMB_FUSE_TICKS)) {
                sc -= 200;
            }
            if (in_danger && !gs_cell_in_bomb_danger_locked(nx, ny, (int)BOMB_FUSE_TICKS)) {
                sc += 300;
            }
            if (tx >= 0) {
                int nd = gs_abs_int(tx - nx) + gs_abs_int(ty - ny);
                sc += (50 - nd * 3);
            }
            if (g_map_grid[ny][nx].item != ITEM_NONE) {
                sc += 60;
            }
            if (g_map_grid[ny][nx].owner != my_owner) {
                sc += 10;
            }

            if (sc > best_val) {
                best_val = sc;
                best_dir = dir;
            }
        }
    }

    if (best_dir >= 0) {
        (void)gs_move_actor_locked(cid, (unsigned char)best_dir, 0, 0);
    }
}

void gs_cpu_tick(void)
{
    int should_run;

    /* STATE_PLAY かつ B5=1 の間のみ動作 (STATE_READY 中は動かない) */
    P(SEM_MTX_META);
    should_run = (g_game_meta.state == STATE_PLAY && g_game_meta.cpu_enabled != 0U);
    V(SEM_MTX_META);
    if (!should_run) {
        return;
    }

    /* ロック階層厳守: ACTORS(2) -> BOMBS(3) -> MAP(4) */
    P(SEM_MTX_ACTORS);
    P(SEM_MTX_BOMBS);
    P(SEM_MTX_MAP);

    gs_cpu_step_one_locked(ACTOR_CPU1);
    gs_cpu_step_one_locked(ACTOR_CPU2);

    /* 逆順解放: MAP(4) -> BOMBS(3) -> ACTORS(2) */
    V(SEM_MTX_MAP);
    V(SEM_MTX_BOMBS);
    V(SEM_MTX_ACTORS);
}

/* =============================================================
 * 公開 API: Task_Draw スナップショット取得
 * ============================================================= */
void gs_take_draw_snapshot(DRAW_SNAPSHOT *out_snap)
{
    if (out_snap == 0) {
        return;
    }

    /* ロック階層厳守: META(1) -> ACTORS(2) -> BOMBS(3) -> MAP(4) */
    P(SEM_MTX_META);
    P(SEM_MTX_ACTORS);
    P(SEM_MTX_BOMBS);
    P(SEM_MTX_MAP);

    g_game_meta.draw_frames++;
    memcpy(&out_snap->meta, &g_game_meta, sizeof(GAME_META));
    memcpy(out_snap->actors, g_actors, sizeof(g_actors));
    memcpy(out_snap->bombs, g_bombs, sizeof(g_bombs));
    memcpy(out_snap->map, g_map_grid, sizeof(g_map_grid));

    /* 逆順解放: MAP(4) -> BOMBS(3) -> ACTORS(2) -> META(1) */
    V(SEM_MTX_MAP);
    V(SEM_MTX_BOMBS);
    V(SEM_MTX_ACTORS);
    V(SEM_MTX_META);
}
