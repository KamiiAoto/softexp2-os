/* user_yasumori.c : モグラ叩き対戦ゲーム */
#include <stdio.h>
#include <string.h>
#include "mtk_c.h"

/* 0にするとCOM0だけで動作確認できる */
#define ENABLE_COM2 1

#define TICKS_PER_SEC 10
#define GAME_SEC      30
#define TOTAL_TICKS   (GAME_SEC * TICKS_PER_SEC)
#define FEVER_SEC     10

/* 実機で1秒になるように調整した値 */
#define SUBTICKS      5
#define WAIT_LOOP     4000UL

#define NUM_HOLES     9
#define INIT_SPAWN    3
#define MIN_ACTIVE    2
#define MAX_NORMAL    5
#define MAX_FEVER     6

#define TTL_MOLE      22
#define TTL_GOLD      14
#define TTL_BOMB      18
#define STUN_TICKS    15
#define FLASH_TICKS   5
#define CONFLICT_WIN  6

#define CPU_MOLE_MIN  6
#define CPU_MOLE_VAR  5
#define CPU_GOLD_MIN  5
#define CPU_GOLD_VAR  4

/* セマフォ番号 0,1はCOM出力用 */
#define SEM_BOARD     2
#define SEM_DRAW      3
#define SEM_RNG       4
#define SEM_SPAWN     5
#define SEM_CPU       6
#define SEM_IDLE      7

extern int init_com_streams(void);
extern FILE *com0in, *com0out, *com1in, *com1out;
extern int inkey(int ch);
extern void skipmt(void);

#define ST_TITLE      0
#define ST_PLAY       1
#define ST_RESULT     2

#define H_EMPTY       0
#define H_MOLE        1
#define H_GOLD        2
#define H_BOMB        3

#define P1            0
#define P2            1
#define CPU           2
#define NUM_PLAYERS   3

#define FL_NONE       0
#define FL_MOLE       1
#define FL_GOLD       2
#define FL_COMBO      3
#define FL_BOMB       4
#define FL_CONFLICT   5

typedef struct {
    int type;
    int ttl;
    int last_who;
    int last_tick;
    int fl_kind;
    int fl_who;
    int fl_pts;
    int fl_ticks;
} Hole;

typedef struct {
    int score;
    int combo;
    int max_combo;
    int hits;
    int gold_hits;
    int bombs;
    int whiffs;
    int race_lost;
    int stun;
} Player;

typedef struct {
    int state;
    int time_left;
    int fever;
    int conflicts;
    unsigned long lock_cnt;
    int redraw_all;
    int hud_dirty;
    int log_dirty;
    int hole_dirty[NUM_HOLES];
    int show_stack;
    Hole holes[NUM_HOLES];
    Player players[NUM_PLAYERS];
    char log[64];
} DrawBuf;

/* 共有データ SEM_BOARDで排他する */
static int g_state = ST_TITLE;
static int g_tick = 0;
static int g_time_left = GAME_SEC;
static int g_next_spawn = 0;
static int g_conflicts = 0;
static unsigned long g_lock_cnt = 0;

static Hole g_holes[NUM_HOLES];
static Player g_players[NUM_PLAYERS];
static char g_log[64];

static int g_draw_req = 0;
static int g_spawn_req = 0;
static int g_cpu_req = 0;
static int g_cpu_init = 1;
static int g_init_spawn = 0;

static int g_redraw_all = 1;
static int g_hud_dirty = 1;
static int g_log_dirty = 1;
static int g_hole_dirty[NUM_HOLES];
static int g_show_stack = 0;

/* 乱数用 */
static unsigned long g_seed = 2463534242UL;
static volatile unsigned long g_noise = 1UL;

/* 描画タスク用バッファ スタック節約でstaticに置く */
static DrawBuf s_buf;

static const char *P_NAME[NUM_PLAYERS] = { "P1", "P2", "CPU" };
static const char *P_COL[NUM_PLAYERS] = {
    "\x1b[1;31m",
    "\x1b[1;34m",
    "\x1b[1;33m"
};
static const char *KEY_LBL[NUM_HOLES] = {
    "1/Q", "2/W", "3/E",
    "4/A", "5/S", "6/D",
    "7/Z", "8/X", "9/C"
};

void exit(int status)
{
    (void)status;
    for (;;) {
    }
}

static void busy_wait(unsigned long n)
{
    volatile unsigned long i;
    for (i = 0; i < n; i++) {
    }
}

/* XORShift32 */
static unsigned long my_rand(void)
{
    unsigned long x;

    P(SEM_RNG);
    x = g_seed ^ g_noise;
    if (x == 0UL) {
        x = 2463534242UL;
    }
    x ^= (x << 13);
    x ^= (x >> 17);
    x ^= (x << 5);
    g_seed = x;
    V(SEM_RNG);

    return x;
}

static int key_to_hole(int ch)
{
    if (ch >= '1' && ch <= '9') {
        return ch - '1';
    }
    switch (ch) {
    case 'q': case 'Q': return 0;
    case 'w': case 'W': return 1;
    case 'e': case 'E': return 2;
    case 'a': case 'A': return 3;
    case 's': case 'S': return 4;
    case 'd': case 'D': return 5;
    case 'z': case 'Z': return 6;
    case 'x': case 'X': return 7;
    case 'c': case 'C': return 8;
    default:            return -1;
    }
}

static void kick_draw(void)
{
    if (!g_draw_req) {
        g_draw_req = 1;
        V(SEM_DRAW);
    }
}

static void kick_spawn(void)
{
    if (!g_spawn_req) {
        g_spawn_req = 1;
        V(SEM_SPAWN);
    }
}

static void kick_cpu(void)
{
    if (!g_cpu_req) {
        g_cpu_req = 1;
        V(SEM_CPU);
    }
}

static void set_log(const char *msg)
{
    strncpy(g_log, msg, sizeof(g_log) - 1);
    g_log[sizeof(g_log) - 1] = '\0';
    g_log_dirty = 1;
}

static void start_game(void)
{
    int i;

    g_state = ST_PLAY;
    g_tick = 0;
    g_time_left = GAME_SEC;
    g_next_spawn = 0;
    g_conflicts = 0;
    g_lock_cnt = 0;
    g_show_stack = 0;
    g_cpu_init = 1;
    g_init_spawn = 1;

    for (i = 0; i < NUM_HOLES; i++) {
        g_holes[i].type = H_EMPTY;
        g_holes[i].ttl = 0;
        g_holes[i].last_who = -1;
        g_holes[i].last_tick = -100;
        g_holes[i].fl_kind = FL_NONE;
        g_holes[i].fl_who = 0;
        g_holes[i].fl_pts = 0;
        g_holes[i].fl_ticks = 0;
        g_hole_dirty[i] = 1;
    }

    for (i = 0; i < NUM_PLAYERS; i++) {
        g_players[i].score = 0;
        g_players[i].combo = 0;
        g_players[i].max_combo = 0;
        g_players[i].hits = 0;
        g_players[i].gold_hits = 0;
        g_players[i].bombs = 0;
        g_players[i].whiffs = 0;
        g_players[i].race_lost = 0;
        g_players[i].stun = 0;
    }

    set_log("GO! Hit M(+10) / G(+30), avoid X(-20)!");
    g_redraw_all = 1;
    g_hud_dirty = 1;
    kick_spawn();
    kick_cpu();
    kick_draw();
}

/* 穴を叩いたときの判定 SEM_BOARDを取った状態で呼ぶ */
static void hit_hole(int who, int idx)
{
    Hole *h;
    Player *p;
    int bonus;
    int pts;
    char buf[64];

    if (g_state != ST_PLAY || idx < 0 || idx >= NUM_HOLES) {
        return;
    }

    g_lock_cnt++;
    h = &g_holes[idx];
    p = &g_players[who];

    if (p->stun > 0) {
        sprintf(buf, "%s is STUNNED! (%d.%ds left)",
                P_NAME[who], p->stun / TICKS_PER_SEC, p->stun % TICKS_PER_SEC);
        set_log(buf);
        kick_draw();
        return;
    }

    if (h->type == H_MOLE || h->type == H_GOLD) {
        p->combo++;
        if (p->combo > p->max_combo) {
            p->max_combo = p->combo;
        }
        bonus = (p->combo >= 3) ? 5 : 0;

        if (h->type == H_GOLD) {
            pts = 30 + bonus;
            p->gold_hits++;
            h->fl_kind = FL_GOLD;
            sprintf(buf, "%s got GOLD at #%d (+%d, combo %d)!",
                    P_NAME[who], idx + 1, pts, p->combo);
        } else {
            pts = 10 + bonus;
            h->fl_kind = (bonus > 0) ? FL_COMBO : FL_MOLE;
            sprintf(buf, "%s hit MOLE at #%d (+%d, combo %d)",
                    P_NAME[who], idx + 1, pts, p->combo);
        }
        p->score += pts;
        p->hits++;

        h->type = H_EMPTY;
        h->ttl = 0;
        h->last_who = who;
        h->last_tick = g_tick;
        h->fl_who = who;
        h->fl_pts = pts;
        h->fl_ticks = FLASH_TICKS;

        g_hole_dirty[idx] = 1;
        g_hud_dirty = 1;
        set_log(buf);
        kick_draw();
    } else if (h->type == H_BOMB) {
        p->score -= 20;
        p->combo = 0;
        p->bombs++;
        p->stun = STUN_TICKS;

        h->type = H_EMPTY;
        h->ttl = 0;
        h->last_who = who;
        h->last_tick = g_tick;
        h->fl_kind = FL_BOMB;
        h->fl_who = who;
        h->fl_pts = -20;
        h->fl_ticks = FLASH_TICKS;

        sprintf(buf, "BOOM! %s hit BOMB at #%d (-20, STUNNED!)",
                P_NAME[who], idx + 1);
        g_hole_dirty[idx] = 1;
        g_hud_dirty = 1;
        set_log(buf);
        kick_draw();
    } else {
        /* 直前に他の人が取っていたら同時競合として扱う */
        if (h->last_who >= 0 && h->last_who != who &&
            (g_tick - h->last_tick) <= CONFLICT_WIN) {
            g_conflicts++;
            p->race_lost++;
            h->fl_kind = FL_CONFLICT;
            h->fl_who = who;
            h->fl_ticks = FLASH_TICKS;

            sprintf(buf, "CONFLICT! %s beaten at #%d by %s",
                    P_NAME[who], idx + 1, P_NAME[h->last_who]);
            g_hole_dirty[idx] = 1;
            g_hud_dirty = 1;
            set_log(buf);
            kick_draw();
        } else {
            p->score -= 2;
            p->combo = 0;
            p->whiffs++;

            sprintf(buf, "%s missed at #%d (-2)", P_NAME[who], idx + 1);
            g_hud_dirty = 1;
            set_log(buf);
            kick_draw();
        }
    }
}

static void player_loop(int who, int ch)
{
    int c;
    int idx;

    while (1) {
        g_noise++;
        c = inkey(ch);
        if (c < 0) {
            skipmt();
            continue;
        }

        P(SEM_BOARD);
        if (g_state == ST_TITLE) {
            if (c == ' ' || c == '\r' || c == '\n') {
                start_game();
            }
        } else if (g_state == ST_PLAY) {
            idx = key_to_hole(c);
            if (idx >= 0) {
                hit_hole(who, idx);
            }
        } else if (g_state == ST_RESULT) {
            if (c == 'r' || c == 'R' || c == ' ' || c == '\r' || c == '\n') {
                start_game();
            } else if (c == 'i' || c == 'I') {
                g_show_stack = 1;
                kick_draw();
            }
        }
        V(SEM_BOARD);

        skipmt();
    }
}

void task_p1(void)
{
    player_loop(P1, 0);
}

void task_p2(void)
{
#if ENABLE_COM2
    player_loop(P2, 1);
#else
    for (;;) {
        P(SEM_IDLE);
    }
#endif
}

/* 自律CPU 黄金モグラ優先で爆弾は避ける */
void task_cpu(void)
{
    int target = -1;
    int hit_at = 0;
    int cool_until = 0;
    unsigned long r1, r2;
    int i, idx, start;
    int gold_idx, mole_idx;

    while (1) {
        P(SEM_CPU);

        r1 = my_rand();
        r2 = my_rand();

        P(SEM_BOARD);
        g_cpu_req = 0;

        if (g_state != ST_PLAY) {
            target = -1;
            cool_until = 0;
            V(SEM_BOARD);
            continue;
        }

        if (g_cpu_init) {
            target = -1;
            cool_until = 2;
            g_cpu_init = 0;
        }

        if (g_players[CPU].stun > 0) {
            target = -1;
        } else if (target >= 0) {
            if (g_holes[target].type == H_BOMB) {
                target = -1;
            } else if (g_holes[target].type == H_EMPTY &&
                       (g_holes[target].last_who < 0 ||
                        (g_tick - g_holes[target].last_tick) > CONFLICT_WIN)) {
                target = -1;
            } else if (g_tick >= hit_at) {
                hit_hole(CPU, target);
                target = -1;
                cool_until = g_tick + 4 + (int)(r1 % 4UL);
            }
        } else if (g_tick >= cool_until) {
            start = (int)(r1 % (unsigned long)NUM_HOLES);
            gold_idx = -1;
            mole_idx = -1;

            for (i = 0; i < NUM_HOLES; i++) {
                idx = (start + i) % NUM_HOLES;
                if (g_holes[idx].type == H_GOLD && gold_idx < 0) {
                    gold_idx = idx;
                } else if (g_holes[idx].type == H_MOLE && mole_idx < 0) {
                    mole_idx = idx;
                }
            }

            if (gold_idx >= 0) {
                target = gold_idx;
                hit_at = g_tick + CPU_GOLD_MIN + (int)(r2 % (unsigned long)CPU_GOLD_VAR);
            } else if (mole_idx >= 0) {
                target = mole_idx;
                hit_at = g_tick + CPU_MOLE_MIN + (int)(r2 % (unsigned long)CPU_MOLE_VAR);
            }
        }
        V(SEM_BOARD);
    }
}

static void spawn_one(int empty[], int *cnt, unsigned long r_pos,
                      unsigned long r_type, int fever, int use_bomb)
{
    int p, idx, pct;
    int mole_p, gold_p;

    if (*cnt <= 0) {
        return;
    }

    p = (int)(r_pos % (unsigned long)(*cnt));
    idx = empty[p];
    empty[p] = empty[*cnt - 1];
    (*cnt)--;

    pct = (int)(r_type % 100UL);
    if (!use_bomb) {
        if (pct < 75) {
            g_holes[idx].type = H_MOLE;
            g_holes[idx].ttl = TTL_MOLE;
        } else {
            g_holes[idx].type = H_GOLD;
            g_holes[idx].ttl = TTL_GOLD;
        }
    } else {
        mole_p = fever ? 48 : 60;
        gold_p = fever ? 83 : 82;
        if (pct < mole_p) {
            g_holes[idx].type = H_MOLE;
            g_holes[idx].ttl = fever ? (TTL_MOLE - 5) : TTL_MOLE;
        } else if (pct < gold_p) {
            g_holes[idx].type = H_GOLD;
            g_holes[idx].ttl = fever ? (TTL_GOLD - 3) : TTL_GOLD;
        } else {
            g_holes[idx].type = H_BOMB;
            g_holes[idx].ttl = TTL_BOMB;
        }
    }

    g_holes[idx].fl_kind = FL_NONE;
    g_holes[idx].fl_ticks = 0;
    g_holes[idx].last_who = -1;
    g_hole_dirty[idx] = 1;
}

/* モグラの出現と時間切れ消滅 */
void task_spawner(void)
{
    unsigned long rh[3], rk[3], r_int;
    int i, active, max_act;
    int empty[NUM_HOLES], empty_cnt;
    int n_spawn, changed, fever;

    while (1) {
        P(SEM_SPAWN);

        for (i = 0; i < 3; i++) {
            rh[i] = my_rand();
            rk[i] = my_rand();
        }
        r_int = my_rand();

        P(SEM_BOARD);
        g_spawn_req = 0;

        if (g_state != ST_PLAY) {
            V(SEM_BOARD);
            continue;
        }

        changed = 0;
        fever = (g_time_left <= FEVER_SEC) ? 1 : 0;

        active = 0;
        empty_cnt = 0;
        for (i = 0; i < NUM_HOLES; i++) {
            if (g_holes[i].type != H_EMPTY) {
                g_holes[i].ttl--;
                if (g_holes[i].ttl <= 0) {
                    g_holes[i].type = H_EMPTY;
                    g_holes[i].ttl = 0;
                    g_holes[i].last_who = -1;
                    g_hole_dirty[i] = 1;
                    changed = 1;
                    empty[empty_cnt++] = i;
                } else {
                    active++;
                }
            } else {
                empty[empty_cnt++] = i;
            }
        }

        max_act = fever ? MAX_FEVER : MAX_NORMAL;
        if (g_init_spawn) {
            g_init_spawn = 0;
            for (i = 0; i < INIT_SPAWN && empty_cnt > 0; i++) {
                spawn_one(empty, &empty_cnt, rh[i], rk[i], 0, 0);
                active++;
                changed = 1;
            }
            g_next_spawn = g_tick + 3;
        } else if (empty_cnt > 0 &&
                   ((g_tick >= g_next_spawn && active < max_act) ||
                    active < MIN_ACTIVE)) {
            n_spawn = (fever && active <= 2 && empty_cnt >= 2) ? 2 : 1;
            for (i = 0; i < n_spawn && active < max_act && empty_cnt > 0; i++) {
                spawn_one(empty, &empty_cnt, rh[i], rk[i], fever, 1);
                active++;
                changed = 1;
            }

            if (fever) {
                g_next_spawn = g_tick + 2 + (int)(r_int % 2UL);
            } else {
                g_next_spawn = g_tick + 3 + (int)(r_int % 3UL);
            }
        }

        if (changed) {
            kick_draw();
        }
        V(SEM_BOARD);
    }
}

/* 0.1秒ごとにtickを進めて他タスクを起こす */
void task_timer(void)
{
    int sub = 0;
    int i, left, changed;

    while (1) {
        busy_wait(WAIT_LOOP);
        g_noise += 7UL;
        skipmt();

        P(SEM_BOARD);
        if (g_state != ST_PLAY) {
            sub = 0;
            V(SEM_BOARD);
            continue;
        }

        sub++;
        if (sub < SUBTICKS) {
            V(SEM_BOARD);
            continue;
        }
        sub = 0;

        changed = 0;
        g_tick++;

        for (i = 0; i < NUM_PLAYERS; i++) {
            if (g_players[i].stun > 0) {
                g_players[i].stun--;
                if (g_players[i].stun == 0) {
                    g_hud_dirty = 1;
                    changed = 1;
                }
            }
        }

        for (i = 0; i < NUM_HOLES; i++) {
            if (g_holes[i].fl_ticks > 0) {
                g_holes[i].fl_ticks--;
                if (g_holes[i].fl_ticks == 0) {
                    g_holes[i].fl_kind = FL_NONE;
                    g_hole_dirty[i] = 1;
                    changed = 1;
                }
            }
        }

        left = GAME_SEC - (g_tick / TICKS_PER_SEC);
        if (left < 0) {
            left = 0;
        }
        if (left != g_time_left) {
            g_time_left = left;
            g_hud_dirty = 1;
            changed = 1;
        }

        if (g_tick >= TOTAL_TICKS) {
            g_state = ST_RESULT;
            g_redraw_all = 1;
            changed = 1;
        } else {
            kick_spawn();
            kick_cpu();
        }

        if (changed) {
            kick_draw();
        }
        V(SEM_BOARD);

        skipmt();
    }
}

static void draw_title(FILE *fp, int viewer)
{
    fprintf(fp, "\x1b[2J\x1b[H\x1b[?25l");
    fprintf(fp, "============================================================\n");
    fprintf(fp, "   REALTIME WHACK-A-MOLE BATTLE   %s[YOU: %s]\x1b[0m\n",
            P_COL[viewer], P_NAME[viewer]);
    fprintf(fp, "============================================================\n\n");
    fprintf(fp, "  [TARGETS]\n");
    fprintf(fp, "    \x1b[1;32m[ M ]\x1b[0m  Normal Mole : +10 pts\n");
    fprintf(fp, "    \x1b[1;33m<<G>>\x1b[0m  Gold Mole   : +30 pts (fast escape!)\n");
    fprintf(fp, "    \x1b[1;31m!!X!!\x1b[0m  Bomb Trap   : -20 pts + 1.5s STUN\n");
    fprintf(fp, "    .      Empty Hole  :  -2 pts (whiff penalty)\n");
    fprintf(fp, "    Combo  3+ in a row :  +5 bonus per hit!\n\n");
    fprintf(fp, "  [CONTROLS]\n");
    fprintf(fp, "    [1][2][3]   or   [Q][W][E]\n");
    fprintf(fp, "    [4][5][6]   or   [A][S][D]\n");
    fprintf(fp, "    [7][8][9]   or   [Z][X][C]\n\n");
#if ENABLE_COM2
    fprintf(fp, "  [MODE] 2-Port VS (P1:COM0 vs P2:COM1 vs CPU)\n\n");
#else
    fprintf(fp, "  [MODE] 1-Port Debug (P1:COM0 vs CPU)\n\n");
#endif
    fprintf(fp, "  >>> Press [SPACE] or [ENTER] to START (30s) <<<\n");
    fflush(fp);
}

static void draw_frame(FILE *fp, int viewer)
{
    int r;

    fprintf(fp, "\x1b[2J\x1b[H\x1b[?25l");
    fprintf(fp, "============================================================\n");
    fprintf(fp, "  REALTIME WHACK-A-MOLE (%ds)         %s[YOU: %s]\x1b[0m\n",
            GAME_SEC, P_COL[viewer], P_NAME[viewer]);
    fprintf(fp, "============================================================\n");
    fprintf(fp, "\n\n\n");

    for (r = 0; r < 3; r++) {
        fprintf(fp, "        +-----------+-----------+-----------+\n");
        fprintf(fp, "        | %-9s | %-9s | %-9s |\n",
                KEY_LBL[r * 3 + 0],
                KEY_LBL[r * 3 + 1],
                KEY_LBL[r * 3 + 2]);
        fprintf(fp, "        |           |           |           |\n");
        fprintf(fp, "        |           |           |           |\n");
    }
    fprintf(fp, "        +-----------+-----------+-----------+\n\n");
    fprintf(fp, "\x1b[22;1HKeys: [1-9] or [QWE/ASD/ZXC] | \x1b[1;32mM:+10\x1b[0m \x1b[1;33mG:+30\x1b[0m \x1b[1;31mX:-20(STUN)\x1b[0m .:-2");
}

static void draw_hud(FILE *fp, const DrawBuf *b, int viewer)
{
    fprintf(fp, "\x1b[4;1H\x1b[K");
    if (b->fever) {
        fprintf(fp, "TIME: \x1b[1;31m%2ds [FEVER!]\x1b[0m    CONFLICTS: %d",
                b->time_left, b->conflicts);
    } else {
        fprintf(fp, "TIME: \x1b[1;36m%2ds\x1b[0m [NORMAL]    CONFLICTS: %d",
                b->time_left, b->conflicts);
    }

    fprintf(fp, "\x1b[5;1H\x1b[K");
    fprintf(fp, "%sP1%s:%4d(c%d)%s\x1b[0m | ",
            P_COL[P1],
            (viewer == P1) ? "*" : " ",
            b->players[P1].score,
            b->players[P1].combo,
            (b->players[P1].stun > 0) ? "[STUN]" : "      ");

#if ENABLE_COM2
    fprintf(fp, "%sP2%s:%4d(c%d)%s\x1b[0m | ",
            P_COL[P2],
            (viewer == P2) ? "*" : " ",
            b->players[P2].score,
            b->players[P2].combo,
            (b->players[P2].stun > 0) ? "[STUN]" : "      ");
#else
    fprintf(fp, "P2 : OFF          | ");
#endif

    fprintf(fp, "%sCPU:%4d(c%d)%s\x1b[0m",
            P_COL[CPU],
            b->players[CPU].score,
            b->players[CPU].combo,
            (b->players[CPU].stun > 0) ? "[STUN]" : "      ");
}

static void draw_cell(FILE *fp, int idx, const Hole *h)
{
    int r = idx / 3;
    int c = idx % 3;
    int col = 10 + c * 12;
    int row1 = 9 + r * 4;
    int row2 = 10 + r * 4;

    fprintf(fp, "\x1b[%d;%dH", row1, col);
    if (h->type == H_MOLE) {
        fprintf(fp, "\x1b[1;32m   [ M ]   \x1b[0m");
    } else if (h->type == H_GOLD) {
        fprintf(fp, "\x1b[1;33m  << G >>  \x1b[0m");
    } else if (h->type == H_BOMB) {
        fprintf(fp, "\x1b[1;31m  !! X !!  \x1b[0m");
    } else {
        fprintf(fp, "     .     ");
    }

    fprintf(fp, "\x1b[%d;%dH", row2, col);
    if (h->fl_kind == FL_MOLE) {
        fprintf(fp, "%s  %-3s+10!  \x1b[0m", P_COL[h->fl_who], P_NAME[h->fl_who]);
    } else if (h->fl_kind == FL_GOLD) {
        fprintf(fp, "%s  %-3s+%2d!  \x1b[0m",
                P_COL[h->fl_who], P_NAME[h->fl_who], h->fl_pts);
    } else if (h->fl_kind == FL_COMBO) {
        fprintf(fp, "%s %-3s+%2d!!  \x1b[0m",
                P_COL[h->fl_who], P_NAME[h->fl_who], h->fl_pts);
    } else if (h->fl_kind == FL_BOMB) {
        fprintf(fp, "\x1b[1;31m %-3s BOMB! \x1b[0m", P_NAME[h->fl_who]);
    } else if (h->fl_kind == FL_CONFLICT) {
        fprintf(fp, "\x1b[1;35m  CONFLICT \x1b[0m");
    } else {
        fprintf(fp, "           ");
    }
}

static void draw_result(FILE *fp, const DrawBuf *b, int viewer)
{
    int i;
    int best = -99999;
    int win = -1;
    int tie = 0;

    for (i = 0; i < NUM_PLAYERS; i++) {
#if !ENABLE_COM2
        if (i == P2) {
            continue;
        }
#endif
        if (b->players[i].score > best) {
            best = b->players[i].score;
            win = i;
            tie = 0;
        } else if (b->players[i].score == best) {
            tie = 1;
        }
    }

    fprintf(fp, "\x1b[2J\x1b[H\x1b[?25h");
    fprintf(fp, "============================================================\n");
    fprintf(fp, "               TIME UP!  FINAL RESULT  [%s]\n", P_NAME[viewer]);
    fprintf(fp, "============================================================\n\n");

    if (tie || win < 0) {
        fprintf(fp, "   >>>  DRAW!  (Top Score: %d)  <<<\n\n", best);
    } else {
        fprintf(fp, "   >>>  WINNER: %s%s\x1b[0m  (Score: %d)  <<<\n\n",
                P_COL[win], P_NAME[win], best);
    }

    fprintf(fp, "  Player | Score | Hits(Gold) | MaxCmb | Bomb | Miss | RaceLost\n");
    fprintf(fp, "  -------+-------+------------+--------+------+------+---------\n");
    for (i = 0; i < NUM_PLAYERS; i++) {
#if !ENABLE_COM2
        if (i == P2) {
            continue;
        }
#endif
        fprintf(fp, "  %s%-6s\x1b[0m | %5d |  %3d (%2d)  |   %2d   |  %2d  |  %2d  |    %2d\n",
                P_COL[i], P_NAME[i],
                b->players[i].score,
                b->players[i].hits, b->players[i].gold_hits,
                b->players[i].max_combo,
                b->players[i].bombs,
                b->players[i].whiffs,
                b->players[i].race_lost);
    }

    fprintf(fp, "\n  [MULTITASK STATS]\n");
    fprintf(fp, "    SEM_BOARD hit entries : %lu\n", b->lock_cnt);
    fprintf(fp, "    Simultaneous conflicts: %d\n\n", b->conflicts);
    fprintf(fp, "  [R / SPACE / ENTER] Play Again   |   [I] Show Stack Usage\n");
    fflush(fp);
}

static void render_to(FILE *fp, int sem_out, const DrawBuf *b, int viewer)
{
    int i;

    if (fp == NULL) {
        return;
    }

    P(sem_out);
    if (b->state == ST_TITLE) {
        if (b->redraw_all) {
            draw_title(fp, viewer);
        }
    } else if (b->state == ST_PLAY) {
        if (b->redraw_all) {
            draw_frame(fp, viewer);
            draw_hud(fp, b, viewer);
            for (i = 0; i < NUM_HOLES; i++) {
                draw_cell(fp, i, &b->holes[i]);
            }
            fprintf(fp, "\x1b[21;1H\x1b[K[LOG] %s", b->log);
        } else {
            if (b->hud_dirty) {
                draw_hud(fp, b, viewer);
            }
            for (i = 0; i < NUM_HOLES; i++) {
                if (b->hole_dirty[i]) {
                    draw_cell(fp, i, &b->holes[i]);
                }
            }
            if (b->log_dirty) {
                fprintf(fp, "\x1b[21;1H\x1b[K[LOG] %s", b->log);
            }
        }
        fflush(fp);
    } else if (b->state == ST_RESULT) {
        if (b->redraw_all) {
            draw_result(fp, b, viewer);
        }
    }
    V(sem_out);
}

/* 差分描画タスク */
void task_draw(void)
{
    int i;

    while (1) {
        P(SEM_DRAW);

        /* ロック中にコピーだけ済ませてから出力する */
        P(SEM_BOARD);
        s_buf.state = g_state;
        s_buf.time_left = g_time_left;
        s_buf.fever = (g_time_left <= FEVER_SEC) ? 1 : 0;
        s_buf.conflicts = g_conflicts;
        s_buf.lock_cnt = g_lock_cnt;
        s_buf.redraw_all = g_redraw_all;
        s_buf.hud_dirty = g_hud_dirty;
        s_buf.log_dirty = g_log_dirty;
        s_buf.show_stack = g_show_stack;
        memcpy(s_buf.holes, g_holes, sizeof(g_holes));
        memcpy(s_buf.players, g_players, sizeof(g_players));
        memcpy(s_buf.log, g_log, sizeof(g_log));
        for (i = 0; i < NUM_HOLES; i++) {
            s_buf.hole_dirty[i] = g_hole_dirty[i];
            g_hole_dirty[i] = 0;
        }
        g_redraw_all = 0;
        g_hud_dirty = 0;
        g_log_dirty = 0;
        g_show_stack = 0;
        g_draw_req = 0;
        V(SEM_BOARD);

        render_to(com0out, SEM_COM0_OUT, &s_buf, P1);
#if ENABLE_COM2
        render_to(com1out, SEM_COM1_OUT, &s_buf, P2);
#endif

        if (s_buf.state == ST_RESULT && s_buf.show_stack) {
            fshow_stack_usage(com0out);
            fflush(com0out);
        }
    }
}

int main(void)
{
    init_com_streams();
    init_kernel();
    fill_stacks();
    init_sem_count();

    semaphore[SEM_BOARD].count = 1;
    semaphore[SEM_RNG].count = 1;

    g_redraw_all = 1;
    g_draw_req = 1;
    semaphore[SEM_DRAW].count = 1;

    set_task(task_p1);
    set_task(task_p2);
    set_task(task_cpu);
    set_task(task_spawner);
    set_task(task_timer);
    set_task(task_draw);

    begin_sch();
    return 0;
}

