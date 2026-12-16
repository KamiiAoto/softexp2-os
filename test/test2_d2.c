/***************************************************************
 * test2_d2.c : D2 タイマ割込み ON で最初のタスクが動き続けるか (テキスト p.42)
 *   見る所: タイマ割込み (モニタ → CALL_RP → hard_clock → RTE) が
 *           タスクを壊さないか．
 *
 *   タスクは 1 つだけ．hard_clock は 1 秒ごとに task1 を ready に戻すが，
 *   ほかにタスクがないので sched がまた task1 を選び，task1 が続く．
 *   (デバッグ中の D2 は hard_clock を RTS だけにして試した)
 *
 *   期待: "task1: n" が 10 秒以上止まらずに出続ける．
 *         ときどき出る "curr=1 ready=[ ]" は ready が空のまま (取りこぼしなし)．
 *   make test2_d2
 ***************************************************************/
#include <stdio.h>
#include "mtk_c.h"

extern void outbyte(int ch, unsigned char c);  /* I2 案 A：ポートが先 */

/* プログラム終了処理 */
void exit(int status)
{
    for (;;) {
    }
}

/* 出力間隔の調整（1 秒より短い） */
static void delay(void)
{
    volatile unsigned long i;

    for (i = 0; i < 100000; i++) {
    }
}

void task1(void)
{
    int n = 0;

    while (1) {
        printf("task1: %d\n", n);
        if (n % 10 == 0)
            show_ready();
        n++;
        delay();
    }
}

int main(void)
{
    init_kernel();
    set_task(task1);
    begin_sch();
    return 0;
}
