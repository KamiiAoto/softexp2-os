/***************************************************************
 * test2.c : マルチタスクのテスト (テキスト 2.5.4 節 p.41-42, 図 2.5 p.29)
 *   担当: 登録と開始（副田）
 *
 *   main で初期化してから begin_sch を呼ぶ．ユーザタスクは無限ループにする
 *   (1 回で止まるテストは評価されない)．
 *   D1〜D5 (p.42) の段階ごとの試験は test/test2_d1.c〜test2_d5c.c
 *   (make test2_d1 など．README の「make の使い方」)．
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
    while (1) {
        outbyte(0, 'A');
        delay();
    }
}

/* ユーザタスク2 */
void task2(void)
{
    while (1) {
        outbyte(0, 'B');
        delay();
    }
}

/* メインプログラム */
int main(void)
{
    /* カーネルの初期化 */
    init_kernel();

    /* セマフォの初期値 */
    semaphore[0].count = 1;
    semaphore[1].count = 1;

    /* ユーザタスクの登録 */
    set_task(task1);
    set_task(task2);

    /* マルチタスク処理の開始 */
    begin_sch();

    return 0;
}
