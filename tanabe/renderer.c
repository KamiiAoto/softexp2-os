/***************************************************************
 * tanabe/renderer.c : 2 端末独立差分描画エンジン + 8 桁 LED 出力
 *                     (SPEC.md 準拠・13x9 軽量版)
 *
 *   - すべてのスナップショット・prev_frame[2]・LED キャッシュは static (BSS)。
 *   - 共有ロック 1..4 取得 -> memcpy -> 全解放 の後にのみ
 *     UART 送信 (階層 5) および 8 桁 LED 出力を行う。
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

/* HUD 差分比較用の前回値構造体 (68000 偶数整列・POS/DROP/SCR 廃止) */
typedef struct {
    unsigned char  state;
    unsigned char  ready_sec;
    unsigned char  you_hp;
    unsigned char  you_shield;
    unsigned char  you_status;   /* 0=OK, 1=DOWN, 2=INVNC, 3=SHLD */
    unsigned char  opp_hp;
    unsigned char  opp_shield;
    unsigned char  opp_status;
    unsigned char  short_time;
    unsigned char  cpu_enabled;
    unsigned short time_sec;
    unsigned short you_cd;
    unsigned short you_terr;
    unsigned short opp_cd;
    unsigned short opp_terr;
    unsigned short log_seq;
} RENDER_HUD_CACHE;

/* すべて static (BSS 配置、スタック不使用) */
static DRAW_SNAPSHOT    g_rnd_snap;
static RENDER_CELL      g_rnd_prev_frame[HAL_NUM_PORTS][MAP_H][MAP_W];
static unsigned char    g_rnd_bomb_grid[MAP_H][MAP_W]; /* O(1) ボム参照 (0=なし, 1=B, 2=!) */
static RENDER_HUD_CACHE g_rnd_prev_hud[HAL_NUM_PORTS];
static RENDER_HUD_CACHE g_rnd_cur_hud;
static int              g_rnd_port_inited[HAL_NUM_PORTS];
static unsigned char    g_rnd_last_screen[HAL_NUM_PORTS]; /* 0=none, 1=play/ready/pause, 2=result */
static unsigned char    g_rnd_last_gen[HAL_NUM_PORTS];
static unsigned char    g_rnd_res_btn[HAL_NUM_PORTS];
static unsigned char    g_rnd_res_sw[HAL_NUM_PORTS];
static char             g_rnd_prev_led[8];
static char             g_rnd_cur_led[8];

/* 方向ラッチ (00=上, 01=下, 10=左, 11=右) -> 自機矢印文字 */
static const char g_rnd_dir_arrow[4] = { '^', 'v', '<', '>' };

static const char * const g_rnd_status_label[4] = {
    "OK   ",
    "DOWN ",
    "INVNC",
    "SHLD "
};

void rnd_init(void)
{
    memset(&g_rnd_snap, 0, sizeof(g_rnd_snap));
    memset(g_rnd_prev_frame, 0, sizeof(g_rnd_prev_frame));
    memset(g_rnd_bomb_grid, 0, sizeof(g_rnd_bomb_grid));
    memset(g_rnd_prev_hud, 0, sizeof(g_rnd_prev_hud));
    memset(g_rnd_prev_led, 0, sizeof(g_rnd_prev_led));
    memset(g_rnd_cur_led, 0, sizeof(g_rnd_cur_led));
    g_rnd_port_inited[0] = 0;
    g_rnd_port_inited[1] = 0;
    g_rnd_last_screen[0] = 0U;
    g_rnd_last_screen[1] = 0U;
    g_rnd_last_gen[0]    = 0U;
    g_rnd_last_gen[1]    = 0U;
    g_rnd_res_btn[0]     = 0xFFU;
    g_rnd_res_btn[1]     = 0xFFU;
    g_rnd_res_sw[0]      = 0xFFU;
    g_rnd_res_sw[1]      = 0xFFU;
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

static unsigned char rnd_ready_sec(unsigned char ready_ticks)
{
    unsigned int sec = ((unsigned int)ready_ticks + (RNG_TICKS_PER_SEC - 1U)) >> 2;
    if (sec < 1U) {
        sec = 1U;
    } else if (sec > 3U) {
        sec = 3U;
    }
    return (unsigned char)sec;
}

static unsigned char rnd_actor_status_code(const ACTOR_STATE *a)
{
    if (a->hp == 0U || a->respawn_ticks > 0U) {
        return 1U; /* DOWN */
    }
    if (a->invinc_ticks > 0U) {
        return 2U; /* INVNC */
    }
    if (a->shield > 0U) {
        return 3U; /* SHLD */
    }
    return 0U;     /* OK */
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

/* 0..99 を除算なしで 2 桁 (先頭空白) へ展開 */
static void rnd_fmt_u2(unsigned int val, char *out2)
{
    unsigned int tens = 0U;
    if (val > 99U) {
        val = 99U;
    }
    while (val >= 10U) {
        val -= 10U;
        tens++;
    }
    out2[0] = (tens > 0U) ? (char)('0' + tens) : ' ';
    out2[1] = (char)('0' + val);
}

/* ボード 8 桁 LED (PD4435) 差分出力 (共有ロック全解放後に呼ぶこと!)
 *   HARDWARE.md: LED7 (idx 7) が左端、LED0 (idx 0) が右端 */
static RND_NOINLINE void rnd_update_led_diff(const DRAW_SNAPSHOT *snap)
{
    int i;
    const char *fixed = 0;

    if (snap->meta.state == STATE_READY) {
        g_rnd_cur_led[0] = 'R';
        g_rnd_cur_led[1] = 'E';
        g_rnd_cur_led[2] = 'A';
        g_rnd_cur_led[3] = 'D';
        g_rnd_cur_led[4] = 'Y';
        g_rnd_cur_led[5] = ' ';
        g_rnd_cur_led[6] = ' ';
        g_rnd_cur_led[7] = (char)('0' + rnd_ready_sec(snap->meta.ready_ticks));
    } else if (snap->meta.state == STATE_PAUSE) {
        fixed = "PAUSE   ";
    } else if (snap->meta.state == STATE_RESULT) {
        if (snap->meta.winner == WINNER_P1) {
            fixed = "P1 WIN! ";
        } else if (snap->meta.winner == WINNER_P2) {
            fixed = "P2 WIN! ";
        } else {
            fixed = "  DRAW! ";
        }
    } else {
        /* STATE_PLAY: "PP-QQ TT" (例: "24-18 45") */
        unsigned int time_sec =
            ((unsigned int)snap->meta.time_ticks + (RNG_TICKS_PER_SEC - 1U)) >> 2;
        rnd_fmt_u2((unsigned int)snap->actors[ACTOR_P1].territory, &g_rnd_cur_led[0]);
        g_rnd_cur_led[2] = '-';
        rnd_fmt_u2((unsigned int)snap->actors[ACTOR_P2].territory, &g_rnd_cur_led[3]);
        g_rnd_cur_led[5] = ' ';
        rnd_fmt_u2(time_sec, &g_rnd_cur_led[6]);
    }

    if (fixed != 0) {
        for (i = 0; i < 8; i++) {
            g_rnd_cur_led[i] = fixed[i];
        }
    }

    /* 前回表示と変化があった桁のみ PD4435 へ書込 */
    for (i = 0; i < 8; i++) {
        if (g_rnd_cur_led[i] != g_rnd_prev_led[i]) {
            hal_led_putc(7 - i, g_rnd_cur_led[i]);
            g_rnd_prev_led[i] = g_rnd_cur_led[i];
        }
    }
}

/* 端末視点 (port: 0=P1視点, 1=P2視点) に応じた 1 マスの描画表現を決定 */
static RND_NOINLINE void rnd_compute_cell(int port, const DRAW_SNAPSHOT *snap,
                                          int x, int y, RENDER_CELL *out)
{
    int self_id = (port == HAL_PORT_P1) ? ACTOR_P1 : ACTOR_P2;
    int opp_id  = (port == HAL_PORT_P1) ? ACTOR_P2 : ACTOR_P1;
    const MAP_CELL *mc = &snap->map[y][x];
    int has_bomb = (g_rnd_bomb_grid[y][x] != 0U);
    int cid;

    /* 1. 自機を最優先表示 (B0:B1 / B2:B3 のラッチ方向とリアルタイム連動する ^ v < >) */
    if (snap->actors[self_id].active && snap->actors[self_id].hp > 0U &&
        snap->actors[self_id].respawn_ticks == 0U &&
        (int)snap->actors[self_id].x == x && (int)snap->actors[self_id].y == y) {
        unsigned int sw_dir = (port == HAL_PORT_P1)
            ? (unsigned int)((snap->meta.sw_snapshot & SW_P1_DIR_MASK) >> SW_P1_DIR_SHIFT)
            : (unsigned int)((snap->meta.sw_snapshot & SW_P2_DIR_MASK) >> SW_P2_DIR_SHIFT);

        out->ch   = g_rnd_dir_arrow[sw_dir & 3U];
        out->bold = 1U;
        if (has_bomb || mc->blast > 0U) {
            /* 足元ボム / 爆風中は赤背景で強く警告 */
            out->fg = HAL_FG_YELLOW;
            out->bg = HAL_BG_RED;
        } else if (snap->actors[self_id].invinc_ticks > 0U) {
            /* 復帰後無敵中: 黄背景で明示 */
            out->fg = HAL_FG_BLACK;
            out->bg = HAL_BG_YELLOW;
        } else if (snap->actors[self_id].shield > 0U) {
            /* シールド展開中: 緑背景で明示 */
            out->fg = HAL_FG_WHITE;
            out->bg = HAL_BG_GREEN;
        } else if (port == HAL_PORT_P1) {
            out->fg = HAL_FG_WHITE;
            out->bg = HAL_BG_BLUE;
        } else {
            /* USB1 (P2) 通常時はマゼンタ背景 (赤背景=ボム警告と明確に区別) */
            out->fg = HAL_FG_WHITE;
            out->bg = HAL_BG_MAGENTA;
        }
        return;
    }

    /* 2. 相手プレイヤー (生存中のみ) */
    if (snap->actors[opp_id].active && snap->actors[opp_id].hp > 0U &&
        snap->actors[opp_id].respawn_ticks == 0U &&
        (int)snap->actors[opp_id].x == x && (int)snap->actors[opp_id].y == y) {
        out->ch   = 'E';
        out->bold = 1U;
        if (has_bomb || mc->blast > 0U) {
            out->fg = HAL_FG_YELLOW;
            out->bg = HAL_BG_RED;
        } else if (snap->actors[opp_id].invinc_ticks > 0U) {
            out->fg = HAL_FG_BLACK;
            out->bg = HAL_BG_YELLOW;
        } else if (snap->actors[opp_id].shield > 0U) {
            out->fg = HAL_FG_WHITE;
            out->bg = HAL_BG_GREEN;
        } else {
            out->fg = (opp_id == ACTOR_P1) ? HAL_FG_CYAN : HAL_FG_RED;
            out->bg = HAL_COLOR_NONE;
        }
        return;
    }

    /* 3. CPU エージェント (生存中のみ) */
    for (cid = ACTOR_CPU1; cid <= ACTOR_CPU2; cid++) {
        if (snap->actors[cid].active && snap->actors[cid].hp > 0U &&
            snap->actors[cid].respawn_ticks == 0U &&
            (int)snap->actors[cid].x == x && (int)snap->actors[cid].y == y) {
            out->ch   = 'C';
            out->bold = 1U;
            if (has_bomb || mc->blast > 0U) {
                out->fg = HAL_FG_YELLOW;
                out->bg = HAL_BG_RED;
            } else if (snap->actors[cid].invinc_ticks > 0U) {
                out->fg = HAL_FG_BLACK;
                out->bg = HAL_BG_YELLOW;
            } else if (snap->actors[cid].shield > 0U) {
                out->fg = HAL_FG_WHITE;
                out->bg = HAL_BG_GREEN;
            } else {
                out->fg = HAL_FG_MAGENTA;
                out->bg = HAL_COLOR_NONE;
            }
            return;
        }
    }

    /* 4. 設置中ボム (O(1) テーブル参照: 残り 1 秒以下で '!' + 赤背景強調) */
    if (has_bomb) {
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

    /* 6. アイテム (P=3x3塗り替え / H=HP回復 / S=シールド) */
    if (mc->item != ITEM_NONE) {
        out->fg   = HAL_FG_GREEN;
        out->bg   = HAL_COLOR_NONE;
        out->bold = 1U;
        if (mc->item == ITEM_PAINT) {
            out->ch = 'P';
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

    /* 右側 HUD 固定ラベル (Col 18〜, POS/DROP/SCR を外し TERR・HP・SHD・CD・方向早見表を配置) */
    hal_term_move(port, 3, 18);
    if (port == HAL_PORT_P1) {
        hal_term_color(port, HAL_FG_CYAN, HAL_COLOR_NONE, 1);
        hal_uart_puts(port, "[YOU] P1  TERR:---  HP:- SHD:-");
    } else {
        hal_term_color(port, HAL_FG_RED, HAL_COLOR_NONE, 1);
        hal_uart_puts(port, "[YOU] P2  TERR:---  HP:- SHD:-");
    }
    hal_term_reset_attr(port);

    hal_term_move(port, 4, 18);
    hal_uart_puts(port, "  CD:-  ST:-----");

    hal_term_move(port, 5, 18);
    if (port == HAL_PORT_P1) {
        hal_uart_puts(port, "[OPP] P2  TERR:---  HP:- SHD:-");
    } else {
        hal_uart_puts(port, "[OPP] P1  TERR:---  HP:- SHD:-");
    }
    hal_term_move(port, 6, 18);
    hal_uart_puts(port, "  CD:-  ST:-----");

    hal_term_move(port, 7, 18);
    hal_uart_puts(port, "SW: T=--s CPU:---");
    hal_term_move(port, 8, 18);
    hal_uart_puts(port, "DIR: 00=^ 01=v 10=< 11=>");
    hal_term_move(port, 9, 18);
    hal_uart_puts(port, "LOG: ");

    hal_term_move(port, 10, 18);
    hal_uart_puts(port, "^v<>=YOU E=OPP C=CPU B/!=Bmb");
    hal_term_move(port, 11, 18);
    hal_uart_puts(port, "P=3x3 H=HP S=Shd +=Soft #=Wall");
    hal_term_move(port, 12, 18);
    hal_uart_puts(port, "PD0/2=Mv PD1/3=Bmb B7=Pause");
}

static RND_NOINLINE void rnd_draw_map_diff(int port, const DRAW_SNAPSHOT *snap, int force_all)
{
    int x, y;
    int dirty_any = 0;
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
    cur->ready_sec   = (snap->meta.state == STATE_READY)
                       ? rnd_ready_sec(snap->meta.ready_ticks) : 0U;
    cur->you_hp      = snap->actors[self_id].hp;
    cur->you_shield  = snap->actors[self_id].shield;
    cur->you_status  = rnd_actor_status_code(&snap->actors[self_id]);
    cur->you_cd      = snap->actors[self_id].cooldown;
    cur->you_terr    = snap->actors[self_id].territory;

    cur->opp_hp      = snap->actors[opp_id].hp;
    cur->opp_shield  = snap->actors[opp_id].shield;
    cur->opp_status  = rnd_actor_status_code(&snap->actors[opp_id]);
    cur->opp_cd      = snap->actors[opp_id].cooldown;
    cur->opp_terr    = snap->actors[opp_id].territory;

    cur->short_time  = snap->meta.short_time;
    cur->cpu_enabled = snap->meta.cpu_enabled;
    cur->time_sec    = (unsigned short)(((unsigned int)snap->meta.time_ticks +
                                         (RNG_TICKS_PER_SEC - 1U)) >> 2);
    cur->log_seq     = snap->meta.log_seq;

    /* 残り時間 & 状態 (Row 1) */
    if (force_all || cur->time_sec != prev->time_sec) {
        hal_term_move(port, 1, 30);
        hal_uart_put_uint_pad(port, (unsigned long)cur->time_sec, 2, ' ');
    }
    if (force_all || cur->state != prev->state || cur->ready_sec != prev->ready_sec) {
        hal_term_move(port, 1, 35);
        if (cur->state == STATE_READY) {
            hal_term_color(port, HAL_FG_YELLOW, HAL_COLOR_NONE, 1);
            hal_uart_puts(port, "RDY ");
            hal_uart_putc(port, (char)('0' + cur->ready_sec));
            hal_term_reset_attr(port);
        } else if (cur->state == STATE_PAUSE) {
            hal_term_color(port, HAL_FG_YELLOW, HAL_BG_RED, 1);
            hal_uart_puts(port, "PAUSE");
            hal_term_reset_attr(port);
        } else {
            hal_term_color(port, HAL_FG_GREEN, HAL_COLOR_NONE, 1);
            hal_uart_puts(port, "PLAY ");
            hal_term_reset_attr(port);
        }
    }

    /* [YOU] TERR / HP / SHD / CD / ST (Row 3..4) */
    if (force_all || cur->you_terr != prev->you_terr) {
        hal_term_move(port, 3, 33);
        hal_uart_put_uint_pad(port, (unsigned long)cur->you_terr, 3, ' ');
    }
    if (force_all || cur->you_hp != prev->you_hp) {
        hal_term_move(port, 3, 41);
        hal_uart_putc(port, (char)('0' + (cur->you_hp <= 9U ? cur->you_hp : 9U)));
    }
    if (force_all || cur->you_shield != prev->you_shield) {
        hal_term_move(port, 3, 47);
        hal_uart_putc(port, cur->you_shield ? 'Y' : '-');
    }
    if (force_all || cur->you_cd != prev->you_cd) {
        hal_term_move(port, 4, 23);
        hal_uart_putc(port, rnd_cd_char(cur->you_cd));
    }
    if (force_all || cur->you_status != prev->you_status) {
        hal_term_move(port, 4, 29);
        hal_uart_puts(port, g_rnd_status_label[cur->you_status & 3U]);
    }

    /* [OPP] TERR / HP / SHD / CD / ST (Row 5..6) */
    if (force_all || cur->opp_terr != prev->opp_terr) {
        hal_term_move(port, 5, 33);
        hal_uart_put_uint_pad(port, (unsigned long)cur->opp_terr, 3, ' ');
    }
    if (force_all || cur->opp_hp != prev->opp_hp) {
        hal_term_move(port, 5, 41);
        hal_uart_putc(port, (char)('0' + (cur->opp_hp <= 9U ? cur->opp_hp : 9U)));
    }
    if (force_all || cur->opp_shield != prev->opp_shield) {
        hal_term_move(port, 5, 47);
        hal_uart_putc(port, cur->opp_shield ? 'Y' : '-');
    }
    if (force_all || cur->opp_cd != prev->opp_cd) {
        hal_term_move(port, 6, 23);
        hal_uart_putc(port, rnd_cd_char(cur->opp_cd));
    }
    if (force_all || cur->opp_status != prev->opp_status) {
        hal_term_move(port, 6, 29);
        hal_uart_puts(port, g_rnd_status_label[cur->opp_status & 3U]);
    }

    /* ルールSW (Row 7: 試合時間 B4 / CPU B5) */
    if (force_all || cur->short_time != prev->short_time ||
        cur->cpu_enabled != prev->cpu_enabled) {
        hal_term_move(port, 7, 24);
        hal_uart_puts(port, cur->short_time ? "30" : "60");
        hal_term_move(port, 7, 32);
        hal_uart_puts(port, cur->cpu_enabled ? "ON " : "OFF");
    }

    /* 簡易イベントログ (Row 9) */
    if (force_all || cur->log_seq != prev->log_seq) {
        hal_term_move(port, 9, 23);
        hal_uart_puts(port, snap->meta.log);
        hal_term_clear_eol(port);
    }

    *prev = *cur;
}

/* リザルト画面の描画 (STATE_RESULT 遷移時に 1 回だけ \x1b[2J で切替、陣地数のみ表示) */
static RND_NOINLINE void rnd_draw_result_screen(int port, const DRAW_SNAPSHOT *snap)
{
    unsigned char self_win = (port == HAL_PORT_P1) ? WINNER_P1 : WINNER_P2;
    unsigned short cpu_terr =
        (unsigned short)(snap->actors[ACTOR_CPU1].territory +
                         snap->actors[ACTOR_CPU2].territory);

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

    /* 終了理由 (時間切れのみ) */
    hal_term_move(port, 8, 4);
    hal_uart_puts(port, snap->meta.short_time
                        ? "Reason : TIME UP (30s)"
                        : "Reason : TIME UP (60s)");

    /* 最終陣地サマリ表 (スコア廃止・陣地数一本化) */
    hal_term_move(port, 10, 4);
    hal_uart_puts(port, "PLAYER       TERRITORY");
    hal_term_move(port, 11, 4);
    hal_uart_puts(port, "---------------------------");

    hal_term_move(port, 12, 4);
    hal_uart_puts(port, "P1             ");
    hal_uart_put_uint_pad(port, (unsigned long)snap->actors[ACTOR_P1].territory, 3, ' ');
    hal_uart_puts(port, " cells");

    hal_term_move(port, 13, 4);
    hal_uart_puts(port, "P2             ");
    hal_uart_put_uint_pad(port, (unsigned long)snap->actors[ACTOR_P2].territory, 3, ' ');
    hal_uart_puts(port, " cells");

    if (snap->meta.cpu_enabled || cpu_terr > 0U) {
        hal_term_move(port, 14, 4);
        hal_uart_puts(port, "CPU1+2         ");
        hal_uart_put_uint_pad(port, (unsigned long)cpu_terr, 3, ' ');
        hal_uart_puts(port, " cells");
    }

    /* リセット操作ガイド */
    hal_term_move(port, 16, 4);
    hal_term_color(port, HAL_FG_YELLOW, HAL_COLOR_NONE, 1);
    hal_uart_puts(port, "[REMATCH] Press PD0 + PD2 to RESET");
    hal_term_reset_attr(port);
    hal_term_move(port, 17, 4);
    hal_uart_puts(port, "          (B4:30/60s B5:CPU B6:Map)");
}

/* RESULT 画面の入力ライブ表示 (ボタン/SW 変化時のみ 1 行差分更新、静止時は 0B) */
static RND_NOINLINE void rnd_draw_result_input_diff(int port, const DRAW_SNAPSHOT *snap, int force)
{
    unsigned char btn = (unsigned char)(snap->meta.btn_snapshot & 0x0FU);
    unsigned char sw  = snap->meta.sw_snapshot;

    if (!force && btn == g_rnd_res_btn[port] && sw == g_rnd_res_sw[port]) {
        return;
    }

    hal_term_move(port, 18, 4);
    hal_uart_puts(port, "[INPUT] BTN:");
    hal_uart_putc(port, (btn & BTN_P1_MOVE) ? '0' : '-');
    hal_uart_putc(port, (btn & BTN_P1_BOMB) ? '1' : '-');
    hal_uart_putc(port, (btn & BTN_P2_MOVE) ? '2' : '-');
    hal_uart_putc(port, (btn & BTN_P2_BOMB) ? '3' : '-');
    hal_uart_puts(port, " T:");
    hal_uart_puts(port, (sw & SW_TIME_SHORT) ? "30s" : "60s");
    hal_uart_puts(port, " M:");
    hal_uart_putc(port, (sw & SW_MAP_PRESET) ? '1' : '0');
    hal_uart_puts(port, " C:");
    hal_uart_puts(port, (sw & SW_CPU_ENABLE) ? "ON " : "OFF");
    hal_uart_puts(port, " B7:");
    hal_uart_puts(port, (sw & SW_RESET_PAUSE) ? "ON " : "OFF");

    g_rnd_res_btn[port] = btn;
    g_rnd_res_sw[port]  = sw;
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
            /* STATE_RESULT: 状態遷移時のみ全描画、以降は入力変化時のみ 1 行差分更新 */
            if (need_full) {
                rnd_draw_result_screen(port, &g_rnd_snap);
                g_rnd_port_inited[port] = 1;
                g_rnd_last_screen[port] = 2U;
                g_rnd_last_gen[port]    = g_rnd_snap.meta.reset_gen;
            }
            rnd_draw_result_input_diff(port, &g_rnd_snap, need_full);
        } else {
            /* STATE_READY / STATE_PLAY / STATE_PAUSE: 初回・リセット・RESULT 復帰時のみ枠再描画 */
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

    /* 3. 共有ロック 1..4 および UART ロック全解放後に 8 桁 LED 差分更新 */
    rnd_update_led_diff(&g_rnd_snap);
}
