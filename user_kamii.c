/***************************************************************
 * user_kamii.c : テーマ3 個人開発部のアプリ (神井)
 *   論理回路のクロック同期シミュレータ (3 ビットの同期カウンタ)
 *     ・FF (フリップフロップ) 1 個を 1 タスクにする．
 *     ・clock_task が 1 クロックごとに「計算せよ」(SEM_TICKn) を送り，
 *       全部の FF の「終わった」(SEM_DONE) を待ってから，値をまとめて更新する．
 *     ・ポート 1 に，時間を下に流す縦の波形を出す．
 *   make user_kamii → m68k-term で xm user_kamii.abs
 *   端末を 2 つ (m68k-termUSB0 と m68k-termUSB1)．
 *
 *   段階:
 *     S1 (いま) : clock_task と FF 1 個 (ff_task0)．
 *                 期待: ポート 1 で Q0 が 1 クロックごとに . と | を繰り返す．
 *                       Q1・Q2 は . のまま．値は 0 と 1 を繰り返す．
 *     S2 : FF を 3 個にしてカウンタにする．
 *     S3 : input_task (ポート 0 のキーで EN・RST・速さ・一時停止)．
 *     S4 : 同期なしの切り替え (試問用)．
 ***************************************************************/
#include <stdio.h>
#include "mtk_c.h"

extern int init_com_streams(void);   /* csys68k.c：com0in〜com1out を作る */
extern FILE *com0in, *com0out, *com1in, *com1out;

/* セマフォ (2〜7 番はアプリで自由に使える．I9) */
#define SEM_TICK0 2     /* ff_task0 への「計算せよ」．初期値 0 */
#define SEM_DONE  5     /* FF からの「終わった」．初期値 0 */

/* 信号．cur[] は今のクロックの値 (FF は読むだけ)，
 * nxt[] は次の値 (FF は自分の出力だけ書く)．
 * clock_task だけが nxt[] を cur[] に写す (クロックの立ち上がりに当たる)． */
enum { SIG_EN, SIG_RST, SIG_Q0, SIG_Q1, SIG_Q2, NSIG };
static int cur[NSIG];
static int nxt[NSIG];

#define NUM_FF 1        /* S1 は FF 1 個 */

static int period = 5;  /* 1 クロックの長さ (delay() の回数) */

/* プログラム終了処理 (main から戻らないので呼ばれないが，リンクに要る) */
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

/* 1 本の信号を波形の 1 文字にする */
static char wave(int v)
{
    return v ? '|' : '.';
}

/* 波形の 1 行: " t  EN RST | Q2 Q1 Q0 | 値" */
static void print_row(int t)
{
    int value = cur[SIG_Q2] * 4 + cur[SIG_Q1] * 2 + cur[SIG_Q0];

    fprintf(com1out, "%3d  %c   %c  |  %c  %c  %c | %d\n", t,
            wave(cur[SIG_EN]), wave(cur[SIG_RST]),
            wave(cur[SIG_Q2]), wave(cur[SIG_Q1]), wave(cur[SIG_Q0]), value);
    fflush(com1out);
}

/* FF0: クロックごとに反転する (カウンタの 1 の位) */
void ff_task0(void)
{
    while (1) {
        P(SEM_TICK0);                       /* 合図を待つ */
        nxt[SIG_Q0] = !cur[SIG_Q0];         /* cur を読んで，自分の分だけ nxt に書く */
        V(SEM_DONE);                        /* 終わったと知らせる */
    }
}

/* クロック: 合図 → 全員の完了を待つ → まとめて更新 → 波形を 1 行 */
void clock_task(void)
{
    int t = 0;
    int i;

    fprintf(com1out, "  t  EN RST | Q2 Q1 Q0 | value\n");
    print_row(t);

    while (1) {
        for (i = 0; i < period; i++)
            delay();

        V(SEM_TICK0);                       /* FF に「計算せよ」 */
        for (i = 0; i < NUM_FF; i++)
            P(SEM_DONE);                    /* 全部の FF が終わるまで待つ */

        cur[SIG_Q0] = nxt[SIG_Q0];          /* クロックの立ち上がり: まとめて更新 */

        t++;
        print_row(t);
    }
}

int main(void)
{
    init_com_streams();     /* fprintf(com1out, …) を使う前に */
    init_kernel();
    init_sem_count();       /* セマフォ 0・1 = 1，2〜7 = 0 (I9) */
    set_task(clock_task);
    set_task(ff_task0);

    printf("user_kamii S1: waveform on port 1\n");
    begin_sch();            /* ここからは戻らない */

    return 0;
}
