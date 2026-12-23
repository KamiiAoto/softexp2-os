/***************************************************************
 * tanabe/tasks.c : 全 6 ユーザタスク群実装 (SPEC.md 準拠)
 ***************************************************************/
#include "tanabe/app_config.h"
#include "tanabe/hal.h"
#include "tanabe/event_queue.h"
#include "tanabe/game_state.h"
#include "tanabe/renderer.h"
#include "tanabe/tasks.h"

/* Task_IO デバウンス・同時押し検出状態 (すべて static / BSS に配置) */
static unsigned char g_io_stable_btn;
static unsigned char g_io_prev_btn;
static unsigned char g_io_prev_state;
static unsigned char g_io_cnt[4];
static unsigned char g_io_reset_latched;
static unsigned char g_io_reset_p0_win;
static unsigned char g_io_reset_p2_win;
static unsigned char g_io_raw_combo_cnt;

void tsk_init(void)
{
    int i;
    /* 起動時点で押されているボタンによる誤エッジ発火を防止 */
    g_io_stable_btn    = hal_read_pushsw();
    g_io_prev_btn      = g_io_stable_btn;
    g_io_prev_state    = STATE_READY;
    g_io_reset_latched = 0U;
    g_io_reset_p0_win  = 0U;
    g_io_reset_p2_win  = 0U;
    g_io_raw_combo_cnt = 0U;
    for (i = 0; i < 4; i++) {
        g_io_cnt[i] = 0U;
    }
}

/* 1 回分の IO ポーリング処理 (テストからも単体検証可能) */
static void tsk_io_poll_once(void)
{
    int b;
    unsigned char raw_btn = hal_read_pushsw();
    unsigned char sw_now  = hal_read_togglesw();
    unsigned char rising;
    unsigned char cur_state;
    int both_stable;
    int both_raw;
    int any_reset_btn;
    int trigger_reset = 0;

    /* 4 ボタン個別デバウンス (IO_DEBOUNCE_TICKS 回連続一致で確定) */
    for (b = 0; b < 4; b++) {
        unsigned char mask = (unsigned char)(1U << b);
        if ((raw_btn & mask) != (g_io_stable_btn & mask)) {
            g_io_cnt[b]++;
            if (g_io_cnt[b] >= IO_DEBOUNCE_TICKS) {
                g_io_stable_btn ^= mask;
                g_io_cnt[b] = 0U;
            }
        } else {
            g_io_cnt[b] = 0U;
        }
    }

    /* 立ち上がりエッジ検出 (0 -> 1) */
    rising = (unsigned char)(g_io_stable_btn & (~g_io_prev_btn) & 0x0FU);
    g_io_prev_btn = g_io_stable_btn;

    /* B7 ポーズ状態・B5 CPU 有効・最新入力スナップショット (自機矢印含む) を同期 */
    cur_state = gs_sync_io_state(sw_now, g_io_stable_btn);

    both_stable   = ((g_io_stable_btn & (BTN_P1_MOVE | BTN_P2_MOVE)) ==
                     (BTN_P1_MOVE | BTN_P2_MOVE));
    both_raw      = ((raw_btn & (BTN_P1_MOVE | BTN_P2_MOVE)) ==
                     (BTN_P1_MOVE | BTN_P2_MOVE));
    any_reset_btn = (((g_io_stable_btn | raw_btn) & (BTN_P1_MOVE | BTN_P2_MOVE)) != 0U);

    if (cur_state == STATE_PAUSE || cur_state == STATE_RESULT) {
        /* PLAY -> PAUSE/RESULT 遷移直後に押しっぱなしだった場合は誤スキップ防止 */
        if (g_io_prev_state == STATE_PLAY) {
            g_io_reset_p0_win  = 0U;
            g_io_reset_p2_win  = 0U;
            g_io_raw_combo_cnt = 0U;
            if (both_stable || both_raw) {
                g_io_reset_latched = 1U;
            }
        }

        if (g_io_reset_latched) {
            if (!any_reset_btn) {
                g_io_reset_latched = 0U;
            }
            g_io_reset_p0_win  = 0U;
            g_io_reset_p2_win  = 0U;
            g_io_raw_combo_cnt = 0U;
        } else {
            /* 1. 同時押し許容ウィンドウ (600ms): 指ズレやチャタリングを吸収 */
            if ((g_io_stable_btn & BTN_P1_MOVE) != 0U || (rising & BTN_P1_MOVE) != 0U) {
                g_io_reset_p0_win = RESET_COMBO_WINDOW_TICKS;
            } else if (g_io_reset_p0_win > 0U) {
                g_io_reset_p0_win--;
            }

            if ((g_io_stable_btn & BTN_P2_MOVE) != 0U || (rising & BTN_P2_MOVE) != 0U) {
                g_io_reset_p2_win = RESET_COMBO_WINDOW_TICKS;
            } else if (g_io_reset_p2_win > 0U) {
                g_io_reset_p2_win--;
            }

            /* 2. 生入力同時押下の連続検出 (デバウンス位相ズレ対策) */
            if (both_raw) {
                if (g_io_raw_combo_cnt < IO_DEBOUNCE_TICKS) {
                    g_io_raw_combo_cnt++;
                }
            } else {
                g_io_raw_combo_cnt = 0U;
            }

            if (both_stable ||
                (g_io_reset_p0_win > 0U && g_io_reset_p2_win > 0U) ||
                g_io_raw_combo_cnt >= IO_DEBOUNCE_TICKS) {
                trigger_reset = 1;
            }
        }

        if (trigger_reset) {
            unsigned char preset     = (sw_now & SW_MAP_PRESET) ? 1U : 0U;
            unsigned char cpu_en     = (sw_now & SW_CPU_ENABLE) ? 1U : 0U;
            unsigned char short_time = (sw_now & SW_TIME_SHORT) ? 1U : 0U;
            gs_reset_world(preset, cpu_en, short_time);
            /* リセット直後のボタン押下残留による誤発火防止 */
            g_io_stable_btn   |= (unsigned char)(raw_btn & (BTN_P1_MOVE | BTN_P2_MOVE));
            g_io_prev_btn      = g_io_stable_btn;
            g_io_reset_latched = 1U;
            g_io_reset_p0_win  = 0U;
            g_io_reset_p2_win  = 0U;
            g_io_raw_combo_cnt = 0U;
            cur_state          = STATE_READY;
        }
    } else {
        /* STATE_READY / STATE_PLAY 中はリセット用ウィンドウをクリア */
        g_io_reset_p0_win  = 0U;
        g_io_reset_p2_win  = 0U;
        g_io_raw_combo_cnt = 0U;
        if (!any_reset_btn) {
            g_io_reset_latched = 0U;
        }

        /* STATE_PLAY 中のみ P1 / P2 の移動・ボム設置イベントを投入 (READY 中は拒否) */
        if (cur_state == STATE_PLAY) {
            if (rising & BTN_P1_MOVE) {
                unsigned char p1_dir =
                    (unsigned char)((sw_now & SW_P1_DIR_MASK) >> SW_P1_DIR_SHIFT);
                ev_queue_enqueue(ev_queue_p1_ptr(), EVT_MOVE, p1_dir);
            }
            if (rising & BTN_P1_BOMB) {
                /* PD1 はボム設置専用 (B4 に依存しない) */
                ev_queue_enqueue(ev_queue_p1_ptr(), EVT_BOMB, 0U);
            }
            if (rising & BTN_P2_MOVE) {
                unsigned char p2_dir =
                    (unsigned char)((sw_now & SW_P2_DIR_MASK) >> SW_P2_DIR_SHIFT);
                ev_queue_enqueue(ev_queue_p2_ptr(), EVT_MOVE, p2_dir);
            }
            if (rising & BTN_P2_BOMB) {
                /* PD3 はボム設置専用 (B4 に依存しない) */
                ev_queue_enqueue(ev_queue_p2_ptr(), EVT_BOMB, 0U);
            }
        }
    }

    g_io_prev_state = cur_state;
}

/* -------------------------------------------------------------
 * Task_IO : 10ms 周期ポーリング + デバウンス + ポーズ/リセット + イベント投入
 * ------------------------------------------------------------- */
void task_io(void)
{
    for (;;) {
        tsk_io_poll_once();
        /* 10ms 周期ウェイト (内部で skipmt() 協調切替) */
        hal_wait_ms(IO_POLL_MS);
    }
}

/* -------------------------------------------------------------
 * Task_P1 : ev_queue_p1 消費・P1 移動とボム設置 (イベント駆動)
 * ------------------------------------------------------------- */
void task_p1(void)
{
    GAME_EVENT ev;

    for (;;) {
        if (ev_queue_dequeue(ev_queue_p1_ptr(), &ev)) {
            if (ev.type == EVT_MOVE) {
                gs_try_move_actor_gen(ACTOR_P1, ev.arg, ev.gen);
            } else if (ev.type == EVT_BOMB) {
                gs_place_bomb_gen(ACTOR_P1, ev.gen);
            }
        }
        hal_yield();
    }
}

/* -------------------------------------------------------------
 * Task_P2 : ev_queue_p2 消費・P2 移動とボム設置 (イベント駆動)
 * ------------------------------------------------------------- */
void task_p2(void)
{
    GAME_EVENT ev;

    for (;;) {
        if (ev_queue_dequeue(ev_queue_p2_ptr(), &ev)) {
            if (ev.type == EVT_MOVE) {
                gs_try_move_actor_gen(ACTOR_P2, ev.arg, ev.gen);
            } else if (ev.type == EVT_BOMB) {
                gs_place_bomb_gen(ACTOR_P2, ev.gen);
            }
        }
        hal_yield();
    }
}

/* -------------------------------------------------------------
 * Task_CPU : 500ms 周期・CPU1/CPU2 自律移動/回避/ボム設置
 * ------------------------------------------------------------- */
void task_cpu(void)
{
    for (;;) {
        gs_cpu_tick();
        hal_wait_ms(CPU_PERIOD_MS);
    }
}

/* -------------------------------------------------------------
 * Task_RNG : 250ms 周期・カウントダウン・乱数アイテム湧き・爆発・リスポーン・勝敗
 * ------------------------------------------------------------- */
void task_rng(void)
{
    for (;;) {
        gs_rng_tick();
        hal_wait_ms(RNG_PERIOD_MS);
    }
}

/* -------------------------------------------------------------
 * Task_Draw : 80ms 周期・スナップショット取得・USB0/USB1 差分描画・8桁LED出力
 * ------------------------------------------------------------- */
void task_draw(void)
{
    for (;;) {
        rnd_render_frame();
        hal_wait_ms(DRAW_PERIOD_MS);
    }
}
