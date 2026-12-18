/***************************************************************
 * user_template.c : 個人開発部のアプリのひな形 (テーマ3)
 *   使い方: cp user_template.c user_<名前>.c → make user_<名前>
 *           → m68k-term で xm user_<名前>.abs
 *   このままでも make user_template で作れる (ビルドの確かめ用)．
 *
 *   部品 (カーネル・csys68k.c・inbyte/outbyte) は test3 と同じで，
 *   このファイルの main から始まる．main・exit・タスクはこのファイルに書く．
 *
 *   期待: ポート 0 に 1 と 2 が交互に (タイマで切り替わって) 出る．
 ***************************************************************/
#include <stdio.h>
#include "mtk_c.h"

extern int write(int fd, char *buf, int nbytes);
extern int init_com_streams(void);   /* csys68k.c：com0in〜com1out を作る */
extern FILE *com0in, *com0out, *com1in, *com1out;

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

void task1(void)
{
    while (1) {
        write(1, "1", 1);       /* fd 1 → ポート 0 */
        delay();
    }
}

void task2(void)
{
    while (1) {
        write(1, "2", 1);
        delay();
    }
}

int main(void)
{
    init_com_streams();     /* fprintf(com1out, …) などを使う前に */
    init_kernel();
    init_sem_count();       /* セマフォ 0・1 (ポートの出力) = 1，2〜7 = 0 (I9) */
    set_task(task1);
    set_task(task2);
    begin_sch();            /* ここからは戻らない */

    return 0;
}
