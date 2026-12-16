/***************************************************************
 * test3_ex3.c : テーマ3 第3章 例3 の確認方法
 *   [手順]
 *     1. 実機の COM1 (ポート0) と COM2 (ポート1) を接続する
 *        (USB-シリアルアダプタ使用時は /dev/ttyUSB# を確認)
 *     2. 端末を 2 つ開き、それぞれで m68k-termUSB0 / m68k-termUSB1
 *        を起動する
 *
 *   [ビルド・起動]
 *     make PROGRAM=test3_ex3
 *     生成された test3_ex3.abs をロードして実行する
 *
 *   [操作と期待される出力]
 *     1. ポート0側の端末から文字を入力する
 *     2. ポート1側の端末に [T1:x] や [T2:x] の形式で出力される
 *        (x は入力した文字)
 *
 *   [確認方法]
 *     - ポート0からの入力が取りこぼされずタスクへ渡るか
 *     - ポート1への出力が複数タスクから行われても、セマフォによる
 *       排他制御で [T1:...][T2:...] の行が混ざらずに出るか
 *     - 既存の make test3 (test3.c: 例1・2) に影響が出ていないか
 ***************************************************************/
#include <stdio.h>
#include "mtk_c.h"

extern int init_com_streams(void);
extern FILE *com0in;
extern FILE *com0out;
extern FILE *com1in;
extern FILE *com1out;

/* I9確定後にセマフォ番号を設定する */
#define SEM_PORT1_OUT 0
#define SEM_RX_READY  1

static volatile char shared_ch = 0;

void exit(int status)
{
    for (;;) {
    }
}

/* ポート0から1文字読み取り、出力タスクへ通知する入力タスク */
void rx_task(void)
{
    int ch;

    for (;;) {
        ch = fgetc(com0in);
        if (ch != EOF) {
            shared_ch = (char)ch;
            V(SEM_RX_READY);
        }
    }
}

/* 受信文字をポート1へ出力するタスク1 */
void tx_task1(void)
{
    char c;

    for (;;) {
        P(SEM_RX_READY);
        c = shared_ch;

        P(SEM_PORT1_OUT);
        fprintf(com1out, "[T1:%c]\r\n", c);
        fflush(com1out);
        V(SEM_PORT1_OUT);
    }
}

/* 受信文字（大文字/加工表示）をポート1へ出力するタスク2 */
void tx_task2(void)
{
    char c;

    for (;;) {
        P(SEM_RX_READY);
        c = shared_ch;

        P(SEM_PORT1_OUT);
        fprintf(com1out, "[T2:%c]\r\n", c);
        fflush(com1out);
        V(SEM_PORT1_OUT);
    }
}

int main(void)
{
    if (init_com_streams() != 0) {
        for (;;) {
        }
    }

    init_kernel();

    /* カウンティング/バイナリセマフォの初期値設定 (2.5.7節) */
    semaphore[SEM_PORT1_OUT].count = 1; /* 出力ポート排他用 (空き=1) */
    semaphore[SEM_RX_READY].count  = 0; /* 受信通知用 (初期0) */

    set_task(rx_task);
    set_task(tx_task1);
    set_task(tx_task2);

    begin_sch();

    return 0;
}