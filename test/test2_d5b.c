/***************************************************************
 * test2_d5b.c : D5 カウンティングセマフォ主導のマルチタスク (図 2.10 Step 2，N = 3)
 *   テキスト 2.5.7 p.45．動作遷移表は表 2.2．
 *   CPU を 1 つの共有資源とみなし，semaphore[0] (count = 1) を P(0)〜V(0) で取る．
 *   task1 だけ 1 周目の P(0)〜V(0) の間で skipmt() し，task2・3 を先に
 *   semaphore[0] の待ちに入れる．以降はセマフォだけで順番が決まる．
 *
 *   期待: A → B → C → A … の順に出続ける．
 *         task1 が出す行で semaphore[0] は count = -2，queue = [ 2 3 ]．
 *   make test2_d5b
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
    int f = 0;

    while (1) {
        P(0);
        if (f == 0) {
            skipmt();
            f = 1;
        }
        outbyte(0, 'A');
        show_sem(0);
        delay();
        V(0);
    }
}

void task2(void)
{
    while (1) {
        P(0);
        outbyte(0, 'B');
        delay();
        V(0);
    }
}

void task3(void)
{
    while (1) {
        P(0);
        outbyte(0, 'C');
        delay();
        V(0);
    }
}

int main(void)
{
    init_kernel();
    semaphore[0].count = 1;
    set_task(task1);
    set_task(task2);
    set_task(task3);
    begin_sch();
    return 0;
}
