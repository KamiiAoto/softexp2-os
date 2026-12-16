/***************************************************************
 * test2_d1.c : D1 タイマ割込み OFF で最初のタスクが動くか (テキスト p.42)
 *   見る所: タスク登録 (init_stack) と最初のタスク復帰 (first_task) で
 *           スタックの形が一致しているか．
 *
 *   カーネルの begin_sch は init_timer を呼ぶので，task1 の先頭で
 *   モニタの RESET_TIMER (trap #0 の 3 番) を呼んでタイマを止める．
 *   (デバッグ中の D1 は begin_sch の init_timer を外して試した)
 *
 *   期待: "task1: n" が 0, 1, 2, … と出続ける．タイマがないので
 *         task2 には切り替わらず，"task2" は 1 度も出ない．
 *   make test2_d1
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

/* モニタの RESET_TIMER でタイマ割込みを止める */
static void stop_timer(void)
{
    __asm__ volatile ("moveq #3, %%d0\n\ttrap #0" : : : "d0", "memory");
}

void task1(void)
{
    int n = 0;

    stop_timer();
    while (1) {
        printf("task1: %d\n", n++);
        delay();
    }
}

void task2(void)
{
    while (1) {
        printf("task2 (D1 では出ないはず)\n");
        delay();
    }
}

int main(void)
{
    init_kernel();
    set_task(task1);
    set_task(task2);
    begin_sch();
    return 0;
}
