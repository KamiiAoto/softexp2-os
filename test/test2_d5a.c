/***************************************************************
 * test2_d5a.c : D5 バイナリセマフォ主導のマルチタスク (図 2.9 Step 3，N = 3)
 *   テキスト 2.5.7 p.44．動作遷移表は表 2.1．
 *   task k は semaphore[k] (count = 0) で眠る．V(k) = task k を起こす．
 *   task3 だけ，最初に眠る前に V(1) で task1 を起こす (全員が眠らないように)．
 *   (k % N) + 1 と if (k == N) は書くときに展開した．
 *
 *   期待: A → B → C → A … の順に出続ける (タイマが入っても順は変わらない)．
 *         task1 が出す行では semaphore[2]・[3] に 2・3 が並んで待っている．
 *   make test2_d5a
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
    P(1);
    while (1) {
        outbyte(0, 'A');
        show_sem(2);
        show_sem(3);
        delay();
        V(2);
        P(1);
    }
}

void task2(void)
{
    P(2);
    while (1) {
        outbyte(0, 'B');
        delay();
        V(3);
        P(2);
    }
}

void task3(void)
{
    V(1);
    P(3);
    while (1) {
        outbyte(0, 'C');
        delay();
        V(1);
        P(3);
    }
}

int main(void)
{
    init_kernel();
    semaphore[1].count = 0;
    semaphore[2].count = 0;
    semaphore[3].count = 0;
    set_task(task1);
    set_task(task2);
    set_task(task3);
    begin_sch();
    return 0;
}
