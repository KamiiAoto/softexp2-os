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

/***************************************************************
 * [C10 一時テスト] main へマージする前に revert する
 *   タイマ周期を 65535（約 6.5 秒）にしてある (mtk_asm.s の TEMP)．
 *   C10_MODE を 0 / 1 に変えて make test2 し直す．
 *
 *   0 = 対照：skipmt を呼ばない
 *       期待: LED0 が A のまま約 6.5 秒 → B のまま約 6.5 秒 → … (タイマだけで交代)
 *   1 = 各タスクが LED を書いて少し待ったら skipmt()
 *       期待: LED0 が A → B → A … と delay 1 回分ごと (1 秒未満) に交代．
 *             6.5 秒待たない．LED7 (task1 の巡回数の下 1 桁) が速く進む．
 *       止まる → D0 の番号，または C9 の判定 (skipmt も同じ形で hard_clock に入る)
 ***************************************************************/
#define C10_MODE 1

extern void skipmt(void);   /* mtk_c.h のコメントを外すまでの仮宣言 */

#define LED0 (*(volatile unsigned char *)0x00d00039)
#define LED7 (*(volatile unsigned char *)0x00d0002f)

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
        delay();
#if C10_MODE == 1
        skipmt();
#endif
    }
}

/* ユーザタスク2 */
void task2(void)
{
    while (1) {
        last = 'B';
        LED0 = 'B';
        delay();
#if C10_MODE == 1
        skipmt();
#endif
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
