/***************************************************************
 * test3.c : テーマ3 共同開発部の結合試験 (第3章 p.50 の例 1・2)
 *   例 1: 3 つ以上のタスクを順に実行する．
 *         → task_a〜task_c がポート 0 へ A・B・C を出す．
 *   例 2: ポート 0 へ出力するタスクとポート 1 へ出力するタスクを，
 *         マルチタスクで実行する．
 *         → task_d がポート 1 へ D を出す (task_a〜c と同時に動く)．
 *   見る所: read/write の fd → ポートの対応 (#2)，outbyte のポート番号 (#1)，
 *           タスク 4 つが NUMTASK・STKSIZE に収まるか (#3)．
 *
 *   出力は write(fd, …) で直接出す (printf は使わない)．stdio を複数の
 *   タスクから同時に使うときの決まりは例 3 (#5) で決めるため．
 *
 *   準備: 端末を 2 つ (m68k-termUSB0 と m68k-termUSB1)．
 *   期待: ポート 0: AAA… → BBB… → CCC… → AAA… と約 1 秒ごとに替わる (例 1)．
 *         ポート 1: DDD… が止まらずに出続ける (例 2)．
 *         ポート 0 に D が混じらず，ポート 1 に A〜C が混じらない．
 *   make test3
 ***************************************************************/
#include <stdio.h>
#include "mtk_c.h"

extern int write(int fd, char *buf, int nbytes);
extern int init_com_streams(void);   /* csys68k.c：com0in〜com1out を fdopen(3/4) で作る */

#define FD_PORT0 1      /* write: fd 1, 2, 3 → ポート 0 (テキスト 3.1.3) */
#define FD_PORT1 4      /* write: fd 4 → ポート 1 */
#define LINE_LEN 40     /* この文字数ごとに改行する */

/* プログラム終了処理 */
void exit(int status)
{
    for (;;) {
    }
}

/* 出力間隔の調整（1 秒より短い） */
static void delay(void)
{
    volatile unsigned long i;

    for (i = 0; i < 100000; i++) {
    }
}

/* fd へ文字 c を出し続ける．LINE_LEN 文字ごとに改行する． */
static void repeat_char(int fd, char c)
{
    int n = 0;

    while (1) {
        write(fd, &c, 1);
        if (++n == LINE_LEN) {
            write(fd, "\n", 1);
            n = 0;
        }
        delay();
    }
}

void task_a(void) { repeat_char(FD_PORT0, 'A'); }
void task_b(void) { repeat_char(FD_PORT0, 'B'); }
void task_c(void) { repeat_char(FD_PORT0, 'C'); }
void task_d(void) { repeat_char(FD_PORT1, 'D'); }

int main(void)
{
    init_com_streams();     /* stdio のストリームを使う前に (例 3 以降で fprintf(com1out, …) を使う) */
    init_kernel();
    set_task(task_a);
    set_task(task_b);
    set_task(task_c);
    set_task(task_d);
    begin_sch();

    return 0;
}
