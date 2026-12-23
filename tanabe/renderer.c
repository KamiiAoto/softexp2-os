/***************************************************************
 * tanabe/renderer.c : 2 端末独立差分描画エンジン実装 (Phase C 完全版)
 ***************************************************************/
#include <string.h>
#include "tanabe/app_config.h"
#include "tanabe/hal.h"
#include "tanabe/game_state.h"
#include "tanabe/renderer.h"

#ifdef __GNUC__
#define RND_NOINLINE __attribute__((noinline))
#else
#define RND_NOINLINE
#endif

/* 1 セルの表示状態 (4 バイト、68000 偶数整列) */
typedef struct {
    char          ch;
    unsigned char fg;
    unsigned char bg;
    unsigned char bold;
} RENDER_CELL;

/* HUD 差分比較用の前回値構造体 (68000 偶数整列) */
typedef struct {
    unsigned char  state;
    unsigned char  you_x;
    unsigned char  you_y;
    unsigned char  you_hp;
    unsigned char  you_shield;
    unsigned char  opp_x;
    unsigned char  opp_y;
    unsigned char  opp_hp;
    unsigned char  opp_shield;
    unsigned char  sw_snapshot;
    unsigned char  cpu_enabled;
    unsigned char  pad_align;
    unsigned short time_sec;
    unsigned short you_cd;
    unsigned short you_terr;
    unsigned short you_score;
    unsigned short opp_cd;
    unsigned short opp_terr;
    unsigned short opp_score;
    unsigned short log_seq;
    unsigned long  p1_drops;
    unsigned long  p2_drops;
} RENDER_HUD_CACHE;

/* すべて static (BSS 配置、スタック不使用) */
static DRAW_SNAPSHOT    g_rnd_snap;
static RENDER_CELL      g_rnd_prev_frame[HAL_NUM_PORTS][MAP_H][MAP_W];
static unsigned char    g_rnd_bomb_grid[MAP_H][MAP_W]; /* O(1) ボム参照テーブル (0=なし, 1=B, 2=!) */
static RENDER_HUD_CACHE g_rnd_prev_hud[HAL_NUM_PORTS];
static RENDER_HUD_CACHE g_rnd_cur_hud;
static int              g_rnd_port_inited[HAL_NUM_PORTS];
static unsigned char    g_rnd_last_screen[HAL_NUM_PORTS]; /* 0=none, 1=play/pause, 2=result */
static unsigned char    g_rnd_last_gen[HAL_NUM_PORTS];

static const char * const g_rnd_dir_label[4] = {
    "UP   ",
    "DOWN ",
    "LEFT ",
    "RIGHT"
};

void rnd_init(void)
{
    memset(&g_rnd_snap, 0, sizeof(g_rnd_snap));
    memset(g_rnd_prev_frame, 0, sizeof(g_rnd_prev_frame));
    memset(g_rnd_bomb_grid, 0, sizeof(g_rnd_bomb_grid));
    memset(g_rnd_prev_hud, 0, sizeof(g_rnd_prev_hud));
    g_rnd_port_inited[0] = 0;
    g_rnd_port_inited[1] = 0;
    g_rnd_last_screen[0] = 0U;
    g_rnd_last_screen[1] = 0U;
    g_rnd_last_gen[0]    = 0U;
    g_rnd_last_gen[1]    = 0U;
}

static void rnd_build_bomb_grid(const DRAW_SNAPSHOT *snap)
{
    int k;
    memset(g_rnd_bomb_grid, 0, sizeof(g_rnd_bomb_grid));
    for (k = 0; k < MAX_BOMBS; k++) {
        if (snap->bombs[k].active &&
            snap->bombs[k].x < MAP_W && snap->bombs[k].y < MAP_H) {
            unsigned char code = (snap->bombs[k].ticks_left <= 4U) ? 2U : 1U;
            if (code > g_rnd_bomb_grid[snap->bombs[k].y][snap->bombs[k].x]) {
                g_rnd_bomb_grid[snap->bombs[k].y][snap->bombs[k].x] = code;
            }
        }
    }
}

static char rnd_cd_char(unsigned short cd)
{
    if (cd == 0U) {
        return '0';
    }
    if (cd <= 9U) {
        return (char)('0' + cd);
    }
    return '+';
}

/* 端末視点 (port: 0=P1視点, 1=P2視点) に応じた 1 マスの描画表現を決定 */
static RND_NOINLINE void rnd_compute_cell(int port, const DRAW_SNAPSHOT *snap,
                                          int x, int y, RENDER_CELL *out)
{
    int self_id = (port == HAL_PORT_P1) ? ACTOR_P1 : ACTOR_P2;
    int opp_id  = (port == HAL_PORT_P1) ? ACTOR_P2 : ACTOR_P1;
    const MAP_CELL *mc = &snap->map[y][x];
    int cid;

    /* 1. 自機を最優先で強調表示 */
    if (snap->actors[self_id].active && snap->actors[self_id].hp > 0U &&
        (int)snap->actors[self_id].x == x && (int)snap->actors[self_id].y == y) {
        out->ch   = '@';
        out->bold = 1U;
        if (mc->blast > 0U) {
            out->fg = HAL_FG_WHITE;
            out->bg = HAL_BG_RED;
        } else if (port == HAL_PORT_P1) {
            out->fg = HAL_FG_WHITE;
            out->bg = HAL_BG_BLUE;
        } else {
            out->fg = HAL_FG_YELLOW;
            out->bg = HAL_BG_RED;
        }
        return;
    }

    /* 2. 相手プレイヤー */
    if (snap->actors[opp_id].active && snap->actors[opp_id].hp > 0U &&
        (int)snap->actors[opp_id].x == x && (int)snap->actors[opp_id].y == y) {
        out->ch   = 'E';
        out->bold = 1U;
        out->bg   = (mc->blast > 0U) ? HAL_BG_RED : HAL_COLOR_NONE;
        out->fg   = (opp_id == ACTOR_P1) ? HAL_FG_CYAN : HAL_FG_RED;
        return;
    }

    /* 3. CPU エージェント (CPU1 / CPU2) */
    for (cid = ACTOR_CPU1; cid <= ACTOR_CPU2; cid++) {
        if (snap->actors[cid].active && snap->actors[cid].hp > 0U &&
            (int)snap->actors[cid].x == x && (int)snap->actors[cid].y == y) {
            out->ch   = 'C';
            out->bold = 1U;
            out->fg   = HAL_FG_MAGENTA;
            out->bg   = (mc->blast > 0U) ? HAL_BG_RED : HAL_COLOR_NONE;
            return;
        }
    }

    /* 4. 設置中ボム (O(1) テーブル参照: 残り 1 秒以下で '!' 強調) */
    if (g_rnd_bomb_grid[y][x] != 0U) {
        int urgent = (g_rnd_bomb_grid[y][x] >= 2U);
        out->ch   = urgent ? '!' : 'B';
        out->bold = 1U;
        out->fg   = HAL_FG_YELLOW;
        out->bg   = urgent ? HAL_BG_RED : HAL_COLOR_NONE;
        return;
    }

    /* 5. 爆発エフェクト */
    if (mc->blast > 0U) {
        out->ch   = '*';
        out->fg   = HAL_FG_YELLOW;
        out->bg   = HAL_BG_RED;
        out->bold = 1U;
        return;
    }

    /* 6. アイテム */
    if (mc->item != ITEM_NONE) {
        out->fg   = HAL_FG_GREEN;
        out->bg   = HAL_COLOR_NONE;
        out->bold = 1U;
        if (mc->item == ITEM_SCORE) {
            out->ch = '$';
        } else if (mc->item == ITEM_HEAL) {
            out->ch = 'H';
        } else {
            out->ch = 'S';
        }
        return;
    }

    /* 7. 壁 / 障害物 */
    if (mc->terrain == TILE_WALL_HARD) {
        out->ch   = '#';
        out->fg   = HAL_FG_WHITE;
        out->bg   = HAL_COLOR_NONE;
        out->bold = 0U;
        return;
    }
    if (mc->terrain == TILE_WALL_SOFT) {
        out->ch   = '+';
        out->fg   = HAL_FG_YELLOW;
        out->bg   = HAL_COLOR_NONE;
        out->bold = 0U;
        return;
    }

    /* 8. 陣地・空き床 */
    if (mc->owner == OWNER_P1) {
        out->ch   = '1';
        out->fg   = HAL_FG_CYAN;
        out->bg   = HAL_COLOR_NONE;
        out->bold = (port == HAL_PORT_P1) ? 1U : 0U;
    } else if (mc->owner == OWNER_P2) {
        out->ch   = '2';
        out->fg   = HAL_FG_RED;
        out->bg   = HAL_COLOR_NONE;
        out->bold = (port == HAL_PORT_P2) ? 1U : 0U;
    } else if (mc->owner == OWNER_CPU1 || mc->owner == OWNER_CPU2) {
        out->ch   = 'c';
        out->fg   = HAL_FG_MAGENTA;
        out->bg   = HAL_COLOR_NONE;
        out->bold = 0U;
    } else {
        out->ch   = '.';
        out->fg   = HAL_COLOR_NONE;
        out->bg   = HAL_COLOR_NONE;
        out->bold = 0U;
    }
}

static int rnd_cell_equal(const RENDER_CELL *a, const RENDER_CELL *b)
{
    return (a->ch == b->ch &&
            a->fg == b->fg &&
            a->bg == b->bg &&
            a->bold == b->bold);
}

/* 試合画面の固定枠描画 (初回・リセット・RESULT からの復帰時のみ \x1b[2J) */
static RND_NOINLINE void rnd_draw_play_static(int port, unsigned char map_preset)
{
    int y;

    hal_term_cursor(port, 0);
    hal_term_reset_attr(port);
    hal_term_clear(port);

    /* Row 1: タイトル・残り時間・状態・マッププリセット */
    hal_term_move(port, 1, 1);
    if (port == HAL_PORT_P1) {
        hal_term_color(port, HAL_FG_CYAN, HAL_COLOR_NONE, 1);
        hal_uart_puts(port, "=== TERRITORY [USB0:P1] TIME:--s [-----] MAP:- ===");
    } else {
        hal_term_color(port, HAL_FG_RED, HAL_COLOR_NONE, 1);
        hal_uart_puts(port, "=== TERRITORY [USB1:P2] TIME:--s [-----] MAP:- ===");
    }
    hal_term_move(port, 1, 46);
    hal_uart_putc(port, map_preset ? '1' : '0');
    hal_term_reset_attr(port);

    /* 13x9 マップ外枠 (Row 2..12, Col 1..15) */
    hal_term_move(port, 2, 1);
    hal_uart_puts(port, "+-------------+");
    for (y = 0; y < MAP_H; y++) {
        hal_term_move(port, 3 + y, 1);
        hal_uart_putc(port, '|');
        hal_term_move(port, 3 + y, MAP_W + 2);
        hal_uart_putc(port, '|');
    }
    hal_term_move(port, MAP_H + 3, 1);
    hal_uart_puts(port, "+-------------+");

    /* 右側 HUD 固定ラベル (Col 18〜, Row 3..12 のコンパクト配置) */
    hal_term_move(port, 3, 18);
    if (port == HAL_PORT_P1) {
        hal_term_color(port, HAL_FG_CYAN, HAL_COLOR_NONE, 1);
        hal_uart_puts(port, "[YOU] P1  HP:- SHD:- CD:-");
    } else {
        hal_term_color(port, HAL_FG_RED, HAL_COLOR_NONE, 1);
        hal_uart_puts(port, "[YOU] P2  HP:- SHD:- CD:-");
    }
    hal_term_reset_attr(port);

    hal_term_move(port, 4, 18);
    hal_uart_puts(port, "  POS=(--,--) TERR=--- SCR=-----");

    hal_term_move(port, 5, 18);
    if (port == HAL_PORT_P1) {
        hal_uart_puts(port, "[OPP] P2  HP:- SHD:- CD:-");
    } else {
        hal_uart_puts(port, "[OPP] P1  HP:- SHD:- CD:-");
    }
    hal_term_move(port, 6, 18);
    hal_uart_puts(port, "  POS=(--,--) TERR=--- SCR=-----");

    hal_term_move(port, 7, 18);
    hal_uart_puts(port, "B4:---- B5:--- D1:----- D2:-----");
    hal_term_move(port, 8, 18);
    hal_uart_puts(port, "LOG: ");
    hal_term_move(port, 9, 18);
    hal_uart_puts(port, "DROP: P1=----- P2=-----");

    hal_term_move(port, 10, 18);
    hal_uart_puts(port, "@=YOU E=OPP C=CPU B=Bmb *=Blst");
    hal_term_move(port, 11, 18);
    hal_uart_puts(port, "$=Pts H=HP S=Shd +=Soft #=Wall");
    hal_term_move(port, 12, 18);
    hal_uart_puts(port, "1=P1 2=P2 c=CPU .=Flr B7=Pause");
}

static RND_NOINLINE void rnd_draw_map_diff(int port, const DRAW_SNAPSHOT *snap, int force_all)
{
    int x, y;
    int dirty_any = 0;
    /* 連続セル描画時に冗長な \x1b[r;cH および \x1b[0m/\x1b[...m を省略するトラッカ */
    int cur_row = -1;
    int cur_col = -1;
    unsigned char attr_fg   = HAL_COLOR_NONE;
    unsigned char attr_bg   = HAL_COLOR_NONE;
    unsigned char attr_bold = 0U;
    int attr_known = 0;

    for (y = 0; y < MAP_H; y++) {
        for (x = 0; x < MAP_W; x++) {
            RENDER_CELL cur;
            rnd_compute_cell(port, snap, x, y, &cur);
            if (force_all || !rnd_cell_equal(&cur, &g_rnd_prev_frame[port][y][x])) {
                int target_row = 3 + y;
                int target_col = 2 + x;

                if (cur_row != target_row || cur_col != target_col) {
                    hal_term_move(port, target_row, target_col);
                    cur_row = target_row;
                    cur_col = target_col;
                }

                if (!attr_known ||
                    cur.fg != attr_fg ||
                    cur.bg != attr_bg ||
                    cur.bold != attr_bold) {
                    if (cur.fg == HAL_COLOR_NONE && cur.bg == HAL_COLOR_NONE && cur.bold == 0U) {
                        hal_term_reset_attr(port);
                    } else {
                        /* 前セルに色/太字が残っていたらリセットしてから新属性を設定 */
                        if (!attr_known ||
                            attr_fg != HAL_COLOR_NONE ||
                            attr_bg != HAL_COLOR_NONE ||
                            attr_bold != 0U) {
                            hal_term_reset_attr(port);
                        }
                        hal_term_color(port, cur.fg, cur.bg, cur.bold);
                    }
                    attr_fg    = cur.fg;
                    attr_bg    = cur.bg;
                    attr_bold  = cur.bold;
                    attr_known = 1;
                }

                hal_uart_putc(port, cur.ch);
                cur_col++;
                g_rnd_prev_frame[port][y][x] = cur;
                dirty_any = 1;
            }
        }
    }

    if (dirty_any && (attr_fg != HAL_COLOR_NONE || attr_bg != HAL_COLOR_NONE || attr_bold != 0U)) {
        hal_term_reset_attr(port);
    }
}

static RND_NOINLINE void rnd_draw_hud_diff(int port, const DRAW_SNAPSHOT *snap, int force_all)
{
    int self_id = (port == HAL_PORT_P1) ? ACTOR_P1 : ACTOR_P2;
    int opp_id  = (port == HAL_PORT_P1) ? ACTOR_P2 : ACTOR_P1;
    RENDER_HUD_CACHE *cur  = &g_rnd_cur_hud;
    RENDER_HUD_CACHE *prev = &g_rnd_prev_hud[port];

    cur->state       = snap->meta.state;
    cur->you_x       = snap->actors[self_id].x;
    cur->you_y       = snap->actors[self_id].y;
    cur->you_hp      = snap->actors[self_id].hp;
    cur->you_shield  = snap->actors[self_id].shield;
    cur->you_cd      = snap->actors[self_id].cooldown;
    cur->you_terr    = snap->actors[self_id].territory;
    cur->you_score   = snap->actors[self_id].score;

    cur->opp_x       = snap->actors[opp_id].x;
    cur->opp_y       = snap->actors[opp_id].y;
    cur->opp_hp      = snap->actors[opp_id].hp;
    cur->opp_shield  = snap->actors[opp_id].shield;
    cur->opp_cd      = snap->actors[opp_id].cooldown;
    cur->opp_terr    = snap->actors[opp_id].territory;
    cur->opp_score   = snap->actors[opp_id].score;

    cur->sw_snapshot = snap->meta.sw_snapshot;
    cur->cpu_enabled = snap->meta.cpu_enabled;
    cur->pad_align   = 0U;
    cur->time_sec    = (unsigned short)((snap->meta.time_ticks + (RNG_TICKS_PER_SEC - 1U)) /
                                       RNG_TICKS_PER_SEC);
    cur->log_seq     = snap->meta.log_seq;
    cur->p1_drops    = snap->p1_drops;
    cur->p2_drops    = snap->p2_drops;

    /* 残り時間 & 状態 (Row 1) */
    if (force_all || cur->time_sec != prev->time_sec) {
        hal_term_move(port, 1, 30);
        hal_uart_put_uint_pad(port, (unsigned long)cur->time_sec, 2, ' ');
    }
    if (force_all || cur->state != prev->state) {
        hal_term_move(port, 1, 35);
        if (cur->state == STATE_PAUSE) {
            hal_term_color(port, HAL_FG_YELLOW, HAL_BG_RED, 1);
            hal_uart_puts(port, "PAUSE");
            hal_term_reset_attr(port);
        } else {
            hal_term_color(port, HAL_FG_GREEN, HAL_COLOR_NONE, 1);
            hal_uart_puts(port, "PLAY ");
            hal_term_reset_attr(port);
        }
    }

    /* [YOU] HP / SHD / CD / POS / TERR / SCORE (Row 3..4, Col 18〜) */
    if (force_all || cur->you_hp != prev->you_hp) {
        hal_term_move(port, 3, 31);
        hal_uart_putc(port, (char)('0' + (cur->you_hp <= 9U ? cur->you_hp : 9U)));
    }
    if (force_all || cur->you_shield != prev->you_shield) {
        hal_term_move(port, 3, 37);
        hal_uart_putc(port, cur->you_shield ? 'Y' : '-');
    }
    if (force_all || cur->you_cd != prev->you_cd) {
        hal_term_move(port, 3, 42);
        hal_uart_putc(port, rnd_cd_char(cur->you_cd));
    }
    if (force_all || cur->you_x != prev->you_x || cur->you_y != prev->you_y) {
        hal_term_move(port, 4, 25);
        hal_uart_put_uint_pad(port, (unsigned long)cur->you_x, 2, ' ');
        hal_term_move(port, 4, 28);
        hal_uart_put_uint_pad(port, (unsigned long)cur->you_y, 2, ' ');
    }
    if (force_all || cur->you_terr != prev->you_terr || cur->you_score != prev->you_score) {
        hal_term_move(port, 4, 37);
        hal_uart_put_uint_pad(port, (unsigned long)cur->you_terr, 3, ' ');
        hal_term_move(port, 4, 45);
        hal_uart_put_uint_pad(port, (unsigned long)cur->you_score, 5, ' ');
    }

    /* [OPP] HP / SHD / CD / POS / TERR / SCORE (Row 5..6, Col 18〜) */
    if (force_all || cur->opp_hp != prev->opp_hp) {
        hal_term_move(port, 5, 31);
        hal_uart_putc(port, (char)('0' + (cur->opp_hp <= 9U ? cur->opp_hp : 9U)));
    }
    if (force_all || cur->opp_shield != prev->opp_shield) {
        hal_term_move(port, 5, 37);
        hal_uart_putc(port, cur->opp_shield ? 'Y' : '-');
    }
    if (force_all || cur->opp_cd != prev->opp_cd) {
        hal_term_move(port, 5, 42);
        hal_uart_putc(port, rnd_cd_char(cur->opp_cd));
    }
    if (force_all || cur->opp_x != prev->opp_x || cur->opp_y != prev->opp_y) {
        hal_term_move(port, 6, 25);
        hal_uart_put_uint_pad(port, (unsigned long)cur->opp_x, 2, ' ');
        hal_term_move(port, 6, 28);
        hal_uart_put_uint_pad(port, (unsigned long)cur->opp_y, 2, ' ');
    }
    if (force_all || cur->opp_terr != prev->opp_terr || cur->opp_score != prev->opp_score) {
        hal_term_move(port, 6, 37);
        hal_uart_put_uint_pad(port, (unsigned long)cur->opp_terr, 3, ' ');
        hal_term_move(port, 6, 45);
        hal_uart_put_uint_pad(port, (unsigned long)cur->opp_score, 5, ' ');
    }

    /* B4 / B5 / 方向SW (Row 7) */
    if (force_all || cur->sw_snapshot != prev->sw_snapshot ||
        cur->cpu_enabled != prev->cpu_enabled) {
        unsigned int p1_d = (unsigned int)((cur->sw_snapshot & SW_P1_DIR_MASK) >> SW_P1_DIR_SHIFT);
        unsigned int p2_d = (unsigned int)((cur->sw_snapshot & SW_P2_DIR_MASK) >> SW_P2_DIR_SHIFT);

        hal_term_move(port, 7, 21);
        hal_uart_puts(port, (cur->sw_snapshot & SW_SKILL_MODE) ? "SHLD" : "BOMB");
        hal_term_move(port, 7, 29);
        hal_uart_puts(port, cur->cpu_enabled ? "ON " : "OFF");

        hal_term_move(port, 7, 36);
        hal_uart_puts(port, g_rnd_dir_label[p1_d & 3U]);
        hal_term_move(port, 7, 45);
        hal_uart_puts(port, g_rnd_dir_label[p2_d & 3U]);
    }

    /* 簡易イベントログ (Row 8) */
    if (force_all || cur->log_seq != prev->log_seq) {
        hal_term_move(port, 8, 23);
        hal_uart_puts(port, snap->meta.log);
        hal_term_clear_eol(port);
    }

    /* キュー ドロップ数 (Row 9) */
    if (force_all || cur->p1_drops != prev->p1_drops || cur->p2_drops != prev->p2_drops) {
        hal_term_move(port, 9, 27);
        hal_uart_put_uint_pad(port, cur->p1_drops, 5, ' ');
        hal_term_move(port, 9, 36);
        hal_uart_put_uint_pad(port, cur->p2_drops, 5, ' ');
    }

    *prev = *cur;
}

/* リザルト画面の描画 (STATE_RESULT 遷移時に 1 回だけ \x1b[2J で切替) */
static RND_NOINLINE void rnd_draw_result_screen(int port, const DRAW_SNAPSHOT *snap)
{
    unsigned char self_win = (port == HAL_PORT_P1) ? WINNER_P1 : WINNER_P2;
    unsigned short cpu_terr =
        (unsigned short)(snap->actors[ACTOR_CPU1].territory +
                         snap->actors[ACTOR_CPU2].territory);
    unsigned short cpu_score =
        (unsigned short)(snap->actors[ACTOR_CPU1].score +
                         snap->actors[ACTOR_CPU2].score);

    hal_term_cursor(port, 0);
    hal_term_reset_attr(port);
    hal_term_clear(port);

    hal_term_move(port, 2, 1);
    hal_uart_puts(port, "==================================================");
    hal_term_move(port, 3, 1);
    if (port == HAL_PORT_P1) {
        hal_term_color(port, HAL_FG_CYAN, HAL_COLOR_NONE, 1);
        hal_uart_puts(port, "       MATCH RESULT   [USB0: P1 VIEW]");
    } else {
        hal_term_color(port, HAL_FG_RED, HAL_COLOR_NONE, 1);
        hal_uart_puts(port, "       MATCH RESULT   [USB1: P2 VIEW]");
    }
    hal_term_reset_attr(port);
    hal_term_move(port, 4, 1);
    hal_uart_puts(port, "==================================================");

    /* 勝敗バナー */
    hal_term_move(port, 6, 12);
    if (snap->meta.winner == self_win) {
        hal_term_color(port, HAL_FG_GREEN, HAL_COLOR_NONE, 1);
        hal_uart_puts(port, ">>>  YOU WIN!  <<<");
    } else if (snap->meta.winner == WINNER_DRAW) {
        hal_term_color(port, HAL_FG_YELLOW, HAL_COLOR_NONE, 1);
        hal_uart_puts(port, ">>>   DRAW!    <<<");
    } else {
        hal_term_color(port, HAL_FG_RED, HAL_COLOR_NONE, 1);
        hal_uart_puts(port, ">>>  YOU LOSE  <<<");
    }
    hal_term_reset_attr(port);

    /* 終了理由 */
    hal_term_move(port, 8, 4);
    hal_uart_puts(port, "Reason : ");
    if (snap->meta.end_reason == END_REASON_TIMEUP) {
        hal_uart_puts(port, "TIME UP (60s)");
    } else if (snap->meta.end_reason == END_REASON_P1_KO) {
        hal_uart_puts(port, "P1 HP DEPLETED (KO)");
    } else if (snap->meta.end_reason == END_REASON_P2_KO) {
        hal_uart_puts(port, "P2 HP DEPLETED (KO)");
    } else {
        hal_uart_puts(port, "DOUBLE KO");
    }

    /* スコア・陣地サマリ表 */
    hal_term_move(port, 10, 4);
    hal_uart_puts(port, "PLAYER     HP    TERRITORY    SCORE");
    hal_term_move(port, 11, 4);
    hal_uart_puts(port, "------------------------------------");

    hal_term_move(port, 12, 4);
    hal_uart_puts(port, "P1         ");
    hal_uart_put_uint_pad(port, (unsigned long)snap->actors[ACTOR_P1].hp, 2, ' ');
    hal_uart_puts(port, "       ");
    hal_uart_put_uint_pad(port, (unsigned long)snap->actors[ACTOR_P1].territory, 3, ' ');
    hal_uart_puts(port, "      ");
    hal_uart_put_uint_pad(port, (unsigned long)snap->actors[ACTOR_P1].score, 5, ' ');

    hal_term_move(port, 13, 4);
    hal_uart_puts(port, "P2         ");
    hal_uart_put_uint_pad(port, (unsigned long)snap->actors[ACTOR_P2].hp, 2, ' ');
    hal_uart_puts(port, "       ");
    hal_uart_put_uint_pad(port, (unsigned long)snap->actors[ACTOR_P2].territory, 3, ' ');
    hal_uart_puts(port, "      ");
    hal_uart_put_uint_pad(port, (unsigned long)snap->actors[ACTOR_P2].score, 5, ' ');

    if (snap->meta.cpu_enabled || cpu_terr > 0U) {
        hal_term_move(port, 14, 4);
        hal_uart_puts(port, "CPU1+2     --       ");
        hal_uart_put_uint_pad(port, (unsigned long)cpu_terr, 3, ' ');
        hal_uart_puts(port, "      ");
        hal_uart_put_uint_pad(port, (unsigned long)cpu_score, 5, ' ');
    }

    /* リセット操作ガイド */
    hal_term_move(port, 16, 4);
    hal_term_color(port, HAL_FG_YELLOW, HAL_COLOR_NONE, 1);
    hal_uart_puts(port, "[REMATCH] Press PD0 + PD2 together to RESET");
    hal_term_reset_attr(port);
    hal_term_move(port, 17, 4);
    hal_uart_puts(port, "          (B6: Map Preset, B5: CPU ON/OFF)");
}

void rnd_render_frame(void)
{
    int port;

    /* 1. 共有ロック取得 (1->2->3->4) -> static スナップショットへ memcpy -> 全解放 */
    gs_take_draw_snapshot(&g_rnd_snap);
    rnd_build_bomb_grid(&g_rnd_snap);

    /* 2. 共有ロック完全解放後に USB0 / USB1 へ描画 (階層 5 のみ使用) */
    for (port = 0; port < HAL_NUM_PORTS; port++) {
        unsigned char target_screen = (g_rnd_snap.meta.state == STATE_RESULT) ? 2U : 1U;
        int need_full = (!g_rnd_port_inited[port] ||
                         g_rnd_last_screen[port] != target_screen ||
                         g_rnd_last_gen[port] != g_rnd_snap.meta.reset_gen);

        hal_uart_lock(port);

        if (target_screen == 2U) {
            /* STATE_RESULT: 状態遷移した瞬間のみ 1 回だけリザルト画面を描画 */
            if (need_full) {
                rnd_draw_result_screen(port, &g_rnd_snap);
                g_rnd_port_inited[port] = 1;
                g_rnd_last_screen[port] = 2U;
                g_rnd_last_gen[port]    = g_rnd_snap.meta.reset_gen;
            }
        } else {
            /* STATE_PLAY / STATE_PAUSE: 初回・リセット・RESULT 復帰時のみ枠再描画 */
            if (need_full) {
                rnd_draw_play_static(port, g_rnd_snap.meta.map_preset);
                g_rnd_port_inited[port] = 1;
                g_rnd_last_screen[port] = 1U;
                g_rnd_last_gen[port]    = g_rnd_snap.meta.reset_gen;
            }
            rnd_draw_map_diff(port, &g_rnd_snap, need_full);
            rnd_draw_hud_diff(port, &g_rnd_snap, need_full);
        }

        hal_uart_unlock(port);
    }
}
