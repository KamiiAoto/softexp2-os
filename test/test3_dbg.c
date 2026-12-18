/***************************************************************
 * test3_dbg.c : #3 (松岡) の T3 の追加分を確かめる結合試験
 *   確かめること:
 *     (1) init_sem_count() : 割り振り表のとおり sem[0]・[1] = 1，ほかは 0 になる
 *     (2) fshow_*(fp)・set_dbg_out() : 表示をポート 1 へ出せる
 *     (3) fshow_all_queues() : 動いている間もキューの整合チェック (!!) が出ない
 *     (4) fill_stacks()・fshow_stack_usage() : スタックの使用量が測れる
 *         (STKSIZE = 4096 で足りるか，fprintf がどれだけ使うか．I10 の材料)
 *     (5) fshow_sem() の範囲チェック
 *
 *   タスク:
 *     task1 : P(SEM_COM0_OUT) → write で '1' → V．ポート 0 へ
 *     task2 : 同じく '2'．ただし sprintf を使う (スタックを多めに使う)
 *     task3 : P(SEM_USER1_0) で眠り，task4 に起こされたら "[3 woke n]" を出す
 *     task4 : 一定時間ごとに，ポート 1 へ fshow_all_queues と
 *             fshow_stack_usage を出し，V(SEM_USER1_0) で task3 を起こす
 *     ポート 1 へ出すのは task4 だけなので，ポート 1 の排他は要らない．
 *
 *   準備: 端末を 2 つ (m68k-termUSB0 と m68k-termUSB1)．
 *   期待:
 *     起動時 (ポート 0，begin_sch の前):
 *       curr=0 ready=[ 1 2 3 4 ]
 *       sem[0] count=1 …，sem[1] count=1 …，sem[2]〜[7] count=0 queue=[ ]
 *       sem[8] : no such semaphore
 *       "!!" の行が 1 つもない
 *     動き出したら:
 *       ポート 0: 1 と 2 がタイマで替わりながら出て，ときどき [3 woke n]
 *       ポート 1: "--- round n ---" ごとに
 *         curr=4 ready=[ … ] (1・2 の並びは毎回変わってよい)
 *         sem[2] count=-1 queue=[ 3 ] (task3 が眠っている)
 *         sem[0] は count=1 queue=[ ]，0 と [ ]，-1 と [ 1 ] か [ 2 ] のどれでもよい
 *         (task1・2 が持っている途中で切り替わることがある．数が合っていればよい)
 *         "!!" の行が出ない ("(copy unstable)" はまれなら可)
 *         task1〜4 の ustack/sstack の使用量．どれも 4096 未満で，
 *         "<-- OVERFLOW?" が出ない．task2・task4 が task1 より多い
 *   make test3_dbg
 ***************************************************************/
#include <stdio.h>
#include "mtk_c.h"

extern int write(int fd, char *buf, int nbytes);
extern int init_com_streams(void);   /* csys68k.c：com0in〜com1out を fdopen(3/4) で作る */
extern FILE *com0in, *com0out, *com1in, *com1out;

#define FD_PORT0     1      /* write: fd 1 → ポート 0 */
#define LINE_LEN     40     /* ポート 0 でこの文字数ごとに改行する */
#define ROUND_DELAYS 30     /* task4 が表示する間隔 (delay() の回数) */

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

/* ポート 0 の 1 行の文字数．task1・task2・task3 で共有し，SEM_COM0_OUT で守る */
static int col = 0;

/* buf を SEM_COM0_OUT で排他してポート 0 へ出す */
static void put_port0(char *buf, int n)
{
    P(SEM_COM0_OUT);
    write(FD_PORT0, buf, n);
    col += n;
    if (col >= LINE_LEN) {
        write(FD_PORT0, "\n", 1);
        col = 0;
    }
    V(SEM_COM0_OUT);
}

void task1(void)
{
    while (1) {
        put_port0("1", 1);
        delay();
    }
}

void task2(void)
{
    char buf[16];
    int n;

    while (1) {
        n = sprintf(buf, "%d", 2);  /* sprintf の分だけスタックを多く使う */
        put_port0(buf, n);
        delay();
    }
}

void task3(void)
{
    char buf[24];
    int n, woke = 0;

    while (1) {
        P(SEM_USER1_0);             /* count = 0 なので，task4 が V するまで眠る */
        woke++;
        n = sprintf(buf, "[3 woke %d]", woke);
        put_port0(buf, n);
    }
}

void task4(void)
{
    int round = 0;
    int i;

    while (1) {
        for (i = 0; i < ROUND_DELAYS; i++)
            delay();

        round++;
        fprintf(com1out, "--- round %d ---\n", round);
        fshow_all_queues(0);        /* 0 → dbg_out (= com1out) へ */
        fshow_stack_usage(0);
        V(SEM_USER1_0);             /* task3 を起こす */
    }
}

int main(void)
{
    init_com_streams();     /* com1out を set_dbg_out に渡すので，最初に */
    init_kernel();
    init_sem_count();       /* init_kernel の後，begin_sch の前 */
    fill_stacks();          /* init_kernel の後，set_task の前 */
    set_dbg_out(com1out);

    set_task(task1);
    set_task(task2);
    set_task(task3);
    set_task(task4);

    printf("test3_dbg: before begin_sch\n");
    fshow_all_queues(stdout);
    fshow_sem(stdout, NUMSEMAPHORE);    /* 範囲外 → "no such semaphore" */
    fprintf(com1out, "test3_dbg: debug output goes here (port 1)\n");
    fflush(com1out);

    begin_sch();            /* ここからは戻らない */

    return 0;
}
