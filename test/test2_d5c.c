/***************************************************************
 * test2_d5c.c : D5 セマフォによるタスクの同期 (図 2.11，N = 3)
 *   テキスト 2.5.7 p.46．動作遷移表は表 2.3．
 *   task1〜3 は 1 回分の仕事 (数字を出す) を終えると nttask を 1 増やし，
 *   P(1) で止まる．nttask は semaphore[0] (count = 1) で守る．
 *   task0 (監視用) は nttask が N になったら V(1) を N 回して全員を同時に戻す．
 *   task0 は図にない while(1) を足した (タスクは無限ループ)．
 *   set_task の順で ID は task0 = 1, task1 = 2, … になる．
 *
 *   期待: 1・2・3 が 1 回ずつ出る (順は不同，p.46) → "| sync" → またそろう… をくり返す．
 *         sync の行では 3 つとも semaphore[1] で待っている (count = -3)．
 *   make test2_d5c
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

#define N 3

volatile int nttask;        /* 止まったタスクの数 */

void task0(void)
{
    int k;

    while (1) {
        if (nttask == N) {
            printf(" | sync: ");
            show_sem(1);
            nttask = 0;
            for (k = 0; k < N; k++)
                V(1);
        }
        skipmt();
    }
}

static void task_k(char c)
{
    while (1) {
        outbyte(0, c);                 /* some tasks here */
        delay();
        P(0);
        nttask++;
        V(0);
        P(1);
    }
}

void task1(void) { task_k('1'); }
void task2(void) { task_k('2'); }
void task3(void) { task_k('3'); }

int main(void)
{
    init_kernel();
    semaphore[0].count = 1;
    semaphore[1].count = 0;
    nttask = 0;
    set_task(task0);
    set_task(task1);
    set_task(task2);
    set_task(task3);
    begin_sch();
    return 0;
}
