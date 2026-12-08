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
static void __attribute__((unused)) delay(void)
{
    volatile unsigned long i;

    for (i = 0; i < 100000; i++) {
    }
}

/***************************************************************
 * [C9 一時テスト] main へマージする前に revert する
 *   hard_clock が「受け流した」回数 hc_skip_count (mtk_asm.s の TEMP) を見る．
 *   C9_MODE を 1 / 2 / 3 に変えて make test2 し直す．
 *
 *   1 = (a) main だけ＋タイマ ON (begin_sch なし)
 *       main は S = 1 なので毎回受け流す．
 *       期待: skip が約 1 秒ごとに 1 ずつ増え，curr_task=0 ready=0 のまま
 *       (C9 がないとこの試験は暴走する)
 *   2 = (b) C8 と同じ LED の交代 (タスク 2 つ)
 *       期待: LED0 が A → B → A … と約 1 秒ごとに交代し，LED7 (task1 の巡回数) が進む．
 *             LED6 (skip の下 1 桁) はほとんど増えない (タスクはほぼユーザモード)
 *   3 = (c) タスクが printf を連打 (タスク 2 つ)
 *       期待: [1] と [2] の行がまとまって交互に出続け，skip がときどき増える
 *             (trap #0 の途中に来た割込みを受け流した分)．
 *             printf は 1 文字ずつ trap #0 に入るので，文字と文字の間 (ユーザモード) で
 *             替わって行が途中で混ざるのは正常．文字が化ける・止まるのは異常．
 ***************************************************************/
#define C9_TEST 1
#define C9_MODE 1

#if C9_TEST
extern volatile unsigned long hc_skip_count;

#define LED0 (*(volatile unsigned char *)0x00d00039)
#define LED6 (*(volatile unsigned char *)0x00d0002d)
#define LED7 (*(volatile unsigned char *)0x00d0002f)

/* 受け流した回数の下 1 桁を LED6 に出す */
static void show_skip(void)
{
    LED6 = '0' + hc_skip_count % 10;
}

/* 最後に走ったタスクの文字 (LED は読めるとは限らないので変数で覚える) */
static volatile unsigned char last;

/* ユーザタスク1 */
void task1(void)
{
    volatile int round = 0;

    while (1) {
        if (last != 'A') {          /* ほかのタスクが走った → 1 巡して戻ってきた */
            round++;
            LED7 = '0' + round % 10;
        }
        last = 'A';
        LED0 = 'A';
        show_skip();
#if C9_MODE == 3
        printf("[1] skip=%lu\n", hc_skip_count);
#endif
    }
}

/* ユーザタスク2 */
void task2(void)
{
    while (1) {
        last = 'B';
        LED0 = 'B';
        show_skip();
#if C9_MODE == 3
        printf("[2] skip=%lu\n", hc_skip_count);
#endif
    }
}

int main(void)
{
    init_kernel();

#if C9_MODE == 1
    /* (a) main だけ．begin_sch は呼ばない */
    init_timer();
    while (1) {
        printf("a: skip=%lu curr_task=%d ready=%d\n",
               hc_skip_count, curr_task, ready);
        show_skip();
        delay();
        delay();
        delay();
    }
#else
    /* (b)(c) タスク 2 つ */
    set_task(task1);
    set_task(task2);
    begin_sch();
#endif

    return 0;
}
#else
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
#endif /* C9_TEST */
