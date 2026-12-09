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
 * [C11 一時テスト] main へマージする前に revert する
 *   P・V のたびに，表 2.1 の 1 行分（実行中・ready・各セマフォのキュー）を
 *   配列に記録する．trace_pv は mtk_c.c の p_body/v_body/sleep から
 *   走行レベル 7 で呼ばれるので，ここでは printf せず配列に写すだけ．
 *   TRACE_MAX 行たまったら，task1 がまとめて表示する．
 *   タイマ周期は 65535（約 6.5 秒）にしてある (mtk_asm.s の TEMP)．
 ***************************************************************/
#define TRACE_MAX 14
#define NSEM_SHOW 4        /* semaphore[0..3] を表示 */

typedef struct {
    char ev;                         /* 'B' = begin_sch, 'P', 'V' */
    char sem;
    char caller;                     /* P/V を呼んだタスク */
    char run;                        /* その後に実行中のタスク */
    char ready[NUMTASK + 1];
    char q[NSEM_SHOW][NUMTASK + 1];
    int  count[NSEM_SHOW];
} TRACE;

static TRACE trace[TRACE_MAX];
static volatile int trace_n = 0;

/* キューを "23" のような文字列に写す（空なら "-"） */
static void copy_queue(char *dst, TASK_ID_TYPE head)
{
    int n = 0;
    while (head != NULLTASKID && n < NUMTASK) {
        dst[n++] = '0' + head;
        head = task_tab[head].next;
    }
    if (n == 0)
        dst[n++] = '-';
    dst[n] = 0;
}

void trace_pv(char ev, int sem, TASK_ID_TYPE run)
{
    TRACE *t;
    int i;

    if (trace_n >= TRACE_MAX)
        return;
    t = &trace[trace_n];
    t->ev = ev;
    t->sem = sem;
    t->caller = curr_task;
    t->run = run;
    copy_queue(t->ready, ready);
    for (i = 0; i < NSEM_SHOW; i++) {
        copy_queue(t->q[i], semaphore[i].task_list);
        t->count[i] = semaphore[i].count;
    }
    trace_n++;
}

/* 記録がたまったら 1 回だけ表示（task1 から呼ぶ） */
static void dump_trace(void)
{
    static int done = 0;
    int k, i;

    if (done || trace_n < TRACE_MAX)
        return;
    done = 1;
    printf("\n%-14s %-4s %-5s", "Events", "task", "ready");
    for (i = 1; i < NSEM_SHOW; i++)
        printf(" semp[%d](cnt)", i);
    printf("\n");
    for (k = 0; k < TRACE_MAX; k++) {
        TRACE *t = &trace[k];
        if (t->ev == 'B')
            printf("%-14s", "begin_sch()");
        else
            printf("%c(%d) [task %d]  ", t->ev, t->sem, t->caller);
        printf(" %-4d %-5s", t->run, t->ready);
        for (i = 1; i < NSEM_SHOW; i++)
            printf(" %-5s(%2d)    ", t->q[i], t->count[i]);
        printf("\n");
    }
}

/* ユーザタスク1 */
void task1(void)
{
    trace_pv('B', 0, curr_task);   /* TEMP C11: begin_sch の直後の行 */
    P(1);
    while (1) {
        outbyte('A');
        delay();
        dump_trace();              /* TEMP C11 */
        V(2);
        P(1);
    }
}

/* ユーザタスク2 */
void task2(void)
{
    P(2);
    while (1) {
        outbyte('B');
        delay();
        V(3);
        P(2);
    }
}

/* ユーザタスク3 */
void task3(void)
{
    V(1);
    P(3);
    while (1) {
        outbyte('C');
        delay();
        V(1);
        P(3);
    }
}

/* メインプログラム */
int main(void)
{
    /* カーネルの初期化 */
    init_kernel();

    /* セマフォの初期値 */
    semaphore[0].count = 1;
    semaphore[1].count = 0;
    semaphore[2].count = 0;
    semaphore[3].count = 0;

    /* ユーザタスクの登録 */
    set_task(task1);
    set_task(task2);
    set_task(task3);

    {   /* TEMP C11: Initialize の行 */
        char r[NUMTASK + 1];
        copy_queue(r, ready);
        printf("\nInitialize     -    %s\n", r);
    }

    /* マルチタスク処理の開始 */
    begin_sch();

    return 0;
}
