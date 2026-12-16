/***************************************************************
 * test2_d3.c : D3 タイマで 2 巡目のタスクが動くか (テキスト p.42)
 *   見る所: swtch，curr_task の保存，ready キューの操作 (hard_clock)．
 *
 *   3 つのタスクが文字を出し続ける．約 1 秒ごとのタイマで切り替わる．
 *   task1 は，ほかのタスクが走った後に戻ってきたとき ready を表示する．
 *
 *   期待: AAA… → BBB… → CCC… → AAA… と約 1 秒ごとに替わり続ける (2 巡目以降も)．
 *         task1 に戻るたびに "curr=1 ready=[ 2 3 ]" (タスクの取りこぼしなし)．
 *   make test2_d3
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

static volatile char last;

void task1(void)
{
    while (1) {
        if (last != 'A') {          /* ほかのタスクの後に戻ってきた */
            printf("\n");
            show_ready();
        }
        last = 'A';
        outbyte(0, 'A');
        delay();
    }
}

void task2(void)
{
    while (1) {
        last = 'B';
        outbyte(0, 'B');
        delay();
    }
}

void task3(void)
{
    while (1) {
        last = 'C';
        outbyte(0, 'C');
        delay();
    }
}

int main(void)
{
    init_kernel();
    set_task(task1);
    set_task(task2);
    set_task(task3);
    begin_sch();
    return 0;
}
