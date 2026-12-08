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
 * [C7 一時テスト] main へマージする前に revert する
 *   hard_clock を main から 1 回だけ直接呼び，addq → sched の結果を見る．
 *   init_timer は呼ばない．hard_clock にはまだ swtch がない前提．
 *   期待: (a) "a: next=2 ready=3 1"   (b) "b: next=1 ready=(empty)"
 ***************************************************************/
#define C7_TEST 1

#if C7_TEST
/* キューを先頭からたどって表示する（輪になっていても 8 個で打ち切る） */
static void print_queue(TASK_ID_TYPE q)
{
    int n = 0;

    if (q == NULLTASKID) {
        printf("(empty)");
    }
    while (q != NULLTASKID && n < 8) {
        printf("%d ", q);
        q = task_tab[q].next;
        n++;
    }
    if (n == 8) {
        printf("...(loop?)");
    }
}

/* ready と next を空に戻す */
static void reset_queue(void)
{
    int i;

    for (i = 0; i <= NUMTASK; i++) {
        task_tab[i].next = NULLTASKID;
    }
    ready = NULLTASKID;
    next_task = NULLTASKID;
}

int main(void)
{
    while (1) {
        /* (a) ready = 2, 3 / curr_task = 1 */
        reset_queue();
        addq(&ready, 2);
        addq(&ready, 3);
        curr_task = 1;
        hard_clock();
        printf("a: next=%d ready=", next_task);
        print_queue(ready);
        printf("\n");

        /* (b) ready = 空 / curr_task = 1 */
        reset_queue();
        curr_task = 1;
        hard_clock();
        printf("b: next=%d ready=", next_task);
        print_queue(ready);
        printf("\n");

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
#endif /* C7_TEST */
