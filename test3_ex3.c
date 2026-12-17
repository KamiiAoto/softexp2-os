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
#define SEM_RX_ITEMS  1   /* バッファ内の文字数（旧 SEM_RX_READY） */
#define SEM_RX_SPACE  2   /* バッファの空き数 */

/* リングバッファじゃないと動かん */ 
#define BUF_SIZE 16
static volatile char rx_buf[BUF_SIZE];
static volatile int  rx_head = 0;
static volatile int  rx_tail = 0;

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
            P(SEM_RX_SPACE);

            rx_buf[rx_head] = (char)ch;
            rx_head = (rx_head + 1) % BUF_SIZE;
            
            V(SEM_RX_ITEMS);
        }
    }
}

static void tx_common(int id)
{
    char c;
    for (;;) {
        P(SEM_RX_ITEMS);                    /* 文字が入るまで待つ */
        P(SEM_PORT1_OUT);                   /* 取り出しと出力をまとめて排他 */
        c = rx_buf[rx_tail];
        rx_tail = (rx_tail + 1) % BUF_SIZE;
        V(SEM_RX_SPACE);                    /* 空きを1増やす */

        fprintf(com1out, "[T%d:%c]\r\n", id, c);
        fflush(com1out);
        V(SEM_PORT1_OUT);
    }
}

void tx_task1(void) { tx_common(1); }
void tx_task2(void) { tx_common(2); }

int main(void)
{
    if (init_com_streams() != 0) {
        for (;;) {
        }
    }

    init_kernel();

    /* カウンティング/バイナリセマフォの初期値設定 (2.5.7節) */
    semaphore[SEM_PORT1_OUT].count = 1; /* 出力ポート排他用 (空き=1) */
    semaphore[SEM_RX_ITEMS].count  = 0;
    semaphore[SEM_RX_SPACE].count  = BUF_SIZE;

    set_task(rx_task);
    set_task(tx_task1);
    set_task(tx_task2);

    begin_sch();

    return 0;
}
