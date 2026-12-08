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
 * [C8 一時テスト] main へマージする前に revert する
 *   タイマ (1 秒) で task1 → task2 (→ task3) → task1 … と交代するかを見る．
 *   LED0 = 走っているタスクの文字 ('A' / 'B' / 'C')
 *   LED7 = task1 が何巡目か ('0'〜'9' をくり返す．task1 に戻るたびに +1)
 *   期待: LED0 が約 1 秒ごとに A → B (→ C) → A … と変わり，LED7 が 1, 2, 3 … と進む
 *
 *   C8_NTASK      : 2 → 3 に変えると「タスク 3 つでも順番どおり」を見る
 *   C8_USE_OUTBYTE: ユーザタスクから LED に書けない (バスエラー等) ときだけ 1 にする
 *                   (C9 の前は表示の途中で切り替わりうる．ノート C8 の note)
 ***************************************************************/
#define C8_NTASK       2
#define C8_USE_OUTBYTE 0

#define LED0 (*(volatile unsigned char *)0x00d00039)
#define LED7 (*(volatile unsigned char *)0x00d0002f)

/* 最後に走ったタスクの文字 (LED は読めるとは限らないので変数で覚える) */
static volatile unsigned char last;

static void show(unsigned char c)
{
    last = c;
#if C8_USE_OUTBYTE
    outbyte(c);
    delay();
#else
    LED0 = c;
#endif
}

/* ユーザタスク1 */
void task1(void)
{
#if !C8_USE_OUTBYTE
    volatile int round = 0;
#endif

    while (1) {
#if !C8_USE_OUTBYTE
        if (last != 'A') {          /* ほかのタスクが走った → 1 巡して戻ってきた */
            round++;
            LED7 = '0' + round % 10;
        }
#endif
        show('A');
    }
}

/* ユーザタスク2 */
void task2(void)
{
    while (1) {
        show('B');
    }
}

/* ユーザタスク3 */
void task3(void)
{
    while (1) {
        show('C');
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
#if C8_NTASK >= 3
    set_task(task3);
#endif

    /* マルチタスク処理の開始 */
    begin_sch();

    return 0;
}
