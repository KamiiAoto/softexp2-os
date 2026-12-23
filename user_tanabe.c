/***************************************************************
 * user_tanabe.c : リアルタイム陣取り／爆弾バトル・2 端末独立差分描画
 *                 (SPEC.md 準拠・13x9 軽量版・8 桁 LED 対応)
 *
 *   ビルド: make user_tanabe  (Makefile / Makefile.3 は変更しない)
 *   登録タスク (全 6 タスク <= NUMTASK=8):
 *     1. task_io   (10ms  : 物理 SW/ボタン読取・デバウンス・ポーズ/リセット)
 *     2. task_p1   (EVT   : P1 移動・ボム設置)
 *     3. task_p2   (EVT   : P2 移動・ボム設置)
 *     4. task_cpu  (500ms : CPU1 / CPU2 自律移動・回避・ボム)
 *     5. task_rng  (250ms : カウントダウン・アイテム湧き・爆発・リスポーン・勝敗)
 *     6. task_draw (80ms  : スナップショット取得・USB0/USB1 差分描画・LED出力)
 ***************************************************************/
#include "mtk_c.h"
#include "tanabe/app_config.h"
#include "tanabe/hal.h"
#include "tanabe/event_queue.h"
#include "tanabe/game_state.h"
#include "tanabe/renderer.h"
#include "tanabe/tasks.h"

/* Makefile を変更せずモジュール分離を維持するための単一翻訳単位統合 */
#include "tanabe/hal.c"
#include "tanabe/event_queue.c"
#include "tanabe/game_state.c"
#include "tanabe/renderer.c"
#include "tanabe/tasks.c"

/* プログラム終了処理 (main から戻らないがリンクに必要) */
void exit(int status)
{
    (void)status;
    for (;;) {
    }
}

/* ユーザセマフォ初期化 (begin_sch 前に呼ぶ) */
static void init_app_semaphores(void)
{
    /* SEM_COM0_OUT (0), SEM_COM1_OUT (1) は init_sem_count() で 1 に設定済み */
    semaphore[SEM_MTX_META].count   = 1;  /* ロック階層 1 */
    semaphore[SEM_MTX_ACTORS].count = 1;  /* ロック階層 2 */
    semaphore[SEM_MTX_BOMBS].count  = 1;  /* ロック階層 3 */
    semaphore[SEM_MTX_MAP].count    = 1;  /* ロック階層 4 */
    semaphore[SEM_EV_P1].count      = 0;  /* ev_queue_p1 カウントセマフォ */
    semaphore[SEM_EV_P2].count      = 0;  /* ev_queue_p2 カウントセマフォ */
}

int main(void)
{
    unsigned char sw0;
    unsigned char initial_preset;
    unsigned char initial_cpu;
    unsigned char initial_short_time;

    /* 本アプリは stdio (fdopen/malloc) を使わず outbyte() 直接出力のため
     * init_com_streams() は呼ばない (動的メモリ確保の完全排除) */
    init_kernel();
    hal_init(); /* TRAP #2 (0x088): ユーザモードからの MMIO バスエラー回避 */
    init_sem_count();
    init_app_semaphores();

    /* 起動時の B4 (試合時間) / B5 (CPU 有効) / B6 (マッププリセット) を反映 */
    sw0                = hal_read_togglesw();
    initial_short_time = (sw0 & SW_TIME_SHORT) ? 1U : 0U;
    initial_cpu        = (sw0 & SW_CPU_ENABLE) ? 1U : 0U;
    initial_preset     = (sw0 & SW_MAP_PRESET) ? 1U : 0U;

    ev_queue_init_all();
    gs_init_world(initial_preset, initial_cpu, initial_short_time);
    rnd_init();
    tsk_init();

    /* スタック使用量計測用マーク (init_kernel 後、set_task 前) */
    fill_stacks();

    set_task(task_io);
    set_task(task_p1);
    set_task(task_p2);
    set_task(task_cpu);
    set_task(task_rng);
    set_task(task_draw);

    begin_sch();

    return 0;
}
