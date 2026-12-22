/***************************************************************
 * tanabe/tasks.c : Phase C 全 6 ユーザタスク群実装
 ***************************************************************/
#include "tanabe/app_config.h"
#include "tanabe/hal.h"
#include "tanabe/event_queue.h"
#include "tanabe/game_state.h"
#include "tanabe/renderer.h"
#include "tanabe/tasks.h"

/* Task_IO デバウンス状態 (すべて static / BSS に配置) */
static unsigned char g_io_stable_btn;
static unsigned char g_io_prev_btn;
static unsigned char g_io_cnt[4];
static unsigned char g_io_reset_latched;

void tsk_init(void)
{
    int i;
    /* 起動時点で押されているボタンによる誤エッジ発火を防止 */
    g_io_stable_btn    = hal_read_pushsw();
    g_io_prev_btn      = g_io_stable_btn;
    g_io_reset_latched = 0U;
    for (i = 0; i < 4; i++) {
        g_io_cnt[i] = 0U;
    }
}

/* -------------------------------------------------------------
 * Task_IO : 10ms 周期ポーリング + デバウンス + ポーズ/リセット + イベント投入
 * ------------------------------------------------------------- */
void task_io(void)
{
    int b;

    for (;;) {
        unsigned char raw_btn = hal_read_pushsw();
        unsigned char sw_now  = hal_read_togglesw();
        unsigned char rising;
        unsigned char cur_state;
        int reset_combo;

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

        /* B7 ポーズ状態・B5 CPU 有効・最新入力スナップショットを反映 */
        cur_state = gs_sync_io_state(sw_now, g_io_stable_btn);

        /* リセット判定: B7=1 (STATE_PAUSE) または STATE_RESULT 中に PD0+PD2 同時押し */
        reset_combo = ((g_io_stable_btn & (BTN_P1_MOVE | BTN_P2_MOVE)) ==
                       (BTN_P1_MOVE | BTN_P2_MOVE));

        if ((cur_state == STATE_PAUSE || cur_state == STATE_RESULT) && reset_combo) {
            if (!g_io_reset_latched) {
                unsigned char preset = (sw_now & SW_MAP_PRESET) ? 1U : 0U;
                unsigned char cpu_en = (sw_now & SW_CPU_ENABLE) ? 1U : 0U;
                gs_reset_world(preset, cpu_en);
                g_io_reset_latched = 1U;
            }
        } else {
            if (!reset_combo) {
                g_io_reset_latched = 0U;
            }

            /* STATE_PLAY 中のみ P1 / P2 の移動・スキルイベントを投入 */
            if (cur_state == STATE_PLAY) {
                if (rising & BTN_P1_MOVE) {
                    unsigned char p1_dir =
                        (unsigned char)((sw_now & SW_P1_DIR_MASK) >> SW_P1_DIR_SHIFT);
                    ev_queue_enqueue(ev_queue_p1_ptr(), EVT_MOVE, p1_dir);
                }
                if (rising & BTN_P1_SKILL) {
                    unsigned char skill_mode = (sw_now & SW_SKILL_MODE) ? 1U : 0U;
                    ev_queue_enqueue(ev_queue_p1_ptr(), EVT_SKILL, skill_mode);
                }
                if (rising & BTN_P2_MOVE) {
                    unsigned char p2_dir =
                        (unsigned char)((sw_now & SW_P2_DIR_MASK) >> SW_P2_DIR_SHIFT);
                    ev_queue_enqueue(ev_queue_p2_ptr(), EVT_MOVE, p2_dir);
                }
                if (rising & BTN_P2_SKILL) {
                    unsigned char skill_mode = (sw_now & SW_SKILL_MODE) ? 1U : 0U;
                    ev_queue_enqueue(ev_queue_p2_ptr(), EVT_SKILL, skill_mode);
                }
            }
        }

        /* 10ms 周期ウェイト (内部で skipmt() 協調切替) */
        hal_wait_ms(IO_POLL_MS);
    }
}

/* -------------------------------------------------------------
 * Task_P1 : ev_queue_p1 消費・P1 移動とスキル発動 (イベント駆動)
 * ------------------------------------------------------------- */
void task_p1(void)
{
    GAME_EVENT ev;

    for (;;) {
        if (ev_queue_dequeue(ev_queue_p1_ptr(), &ev)) {
            if (ev.type == EVT_MOVE) {
                gs_try_move_actor_gen(ACTOR_P1, ev.arg, ev.gen);
            } else if (ev.type == EVT_SKILL) {
                gs_use_skill_gen(ACTOR_P1, ev.gen);
            }
        }
        hal_yield();
    }
}

/* -------------------------------------------------------------
 * Task_P2 : ev_queue_p2 消費・P2 移動とスキル発動 (イベント駆動)
 * ------------------------------------------------------------- */
void task_p2(void)
{
    GAME_EVENT ev;

    for (;;) {
        if (ev_queue_dequeue(ev_queue_p2_ptr(), &ev)) {
            if (ev.type == EVT_MOVE) {
                gs_try_move_actor_gen(ACTOR_P2, ev.arg, ev.gen);
            } else if (ev.type == EVT_SKILL) {
                gs_use_skill_gen(ACTOR_P2, ev.gen);
            }
        }
        hal_yield();
    }
}

/* -------------------------------------------------------------
 * Task_CPU : 200ms 周期・CPU1/CPU2 自律移動/回避/ボム設置
 * ------------------------------------------------------------- */
void task_cpu(void)
{
    for (;;) {
        gs_cpu_tick();
        hal_wait_ms(CPU_PERIOD_MS);
    }
}

/* -------------------------------------------------------------
 * Task_RNG : 250ms 周期・乱数アイテム湧き・ボム爆発・制限時間/勝敗判定
 * ------------------------------------------------------------- */
void task_rng(void)
{
    for (;;) {
        gs_rng_tick();
        hal_wait_ms(RNG_PERIOD_MS);
    }
}

/* -------------------------------------------------------------
 * Task_Draw : 66ms 周期・2 端末独立差分描画
 * ------------------------------------------------------------- */
void task_draw(void)
{
    for (;;) {
        rnd_render_frame();
        hal_wait_ms(DRAW_PERIOD_MS);
    }
}
