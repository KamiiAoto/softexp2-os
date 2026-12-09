/***************************************************************
 * test2.c : マルチタスクのテスト (テキスト 2.5.4 節 p.41-42, 図 2.5 p.29)
 *   担当: 登録と開始（          ）
 *
 *   main で初期化してから begin_sch を呼ぶ．ユーザタスクは無限ループにする
 *   (1 回で止まるテストは評価されない)．
 *   D1〜D5 (p.42) の段階ごとに，各自手元で書き換えて試す．
 *   push する版は担当がまとめる．
 ***************************************************************/
#include <stdio.h>
#include "mtk_c.h"

extern void outbyte(unsigned char c);

/* プログラム終了処理 */
void exit(int status)
{
    for (;;) {
    }
}

/* 出力間隔の調整 */
static void delay(void)
{
    volatile unsigned long i;

    for (i = 0; i < 100000; i++) {
    }
}

/* ユーザタスク1 */
void task1(void)
{
    P(1);
    while (1) {
        outbyte('A');
        delay();
        V(2);
        P(1);
    }
}

/* ユーザタスク2 */
void task2(void)
{
    P(2);
    while (1) {
        outbyte('B');
        delay();
        V(3);
        P(2);
    }
}

/* ユーザタスク3 */
void task3(void)
{
    V(1);
    P(3);
    while (1) {
        outbyte('C');
        delay();
        V(1);
        P(3);
    }
}

/* メインプログラム */
int main(void)
{
    /* カーネルの初期化 */
    init_kernel();

    /* セマフォの初期値 */
    semaphore[0].count = 1;
    semaphore[1].count = 0;
    semaphore[2].count = 0;
    semaphore[3].count = 0;

    /* ユーザタスクの登録 */
    set_task(task1);
    set_task(task2);
    set_task(task3);

    /* マルチタスク処理の開始 */
    begin_sch();

    return 0;
}
