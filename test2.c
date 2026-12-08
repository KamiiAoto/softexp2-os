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
    while (1) {
        outbyte('A');
        delay();
    }
}

/* ユーザタスク2 */
void task2(void)
{
    while (1) {
        outbyte('B');
        delay();
    }
}

/***************************************************************
 * [C6 一時テスト] main へマージする前に revert する
 *   hard_clock を main から 1 回だけ直接呼び，addq に渡った引数を見る．
 *   init_timer は呼ばない（切替えなしの addq を繰り返すとキューが壊れる）．
 *   期待: "q:OK id=3"
 ***************************************************************/
#define C6_TEST 1

#if C6_TEST
extern TASK_ID_TYPE *dbg_q;
extern TASK_ID_TYPE  dbg_id;

int main(void)
{
    curr_task = 3;              /* 0 以外にして取り違えに気づけるようにする */
    hard_clock();               /* 1 回だけ */

    while (1) {
        printf("q:%s id=%d  (dbg_q=%08lx, &ready=%08lx)\n",
               (dbg_q == &ready) ? "OK" : "NG", dbg_id,
               (unsigned long)dbg_q, (unsigned long)&ready);
        delay();
    }
    return 0;
}
#else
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
#endif /* C6_TEST */
