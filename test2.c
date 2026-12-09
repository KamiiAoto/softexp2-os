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
 * [C12 一時テスト] main へマージする前に revert する
 *   図 2.10（カウンティングセマフォ主導，N = 3）を表 2.2 (p.45) と照合する．
 *   C12_STEP 2 = task1 だけ 1 周目の P(0)〜V(0) の間で skipmt() (図 2.10 b)
 *   C12_STEP 1 = skipmt なし (図 2.10 a)．比べる用
 *
 *   P・V・hard_clock (skipmt かタイマ) のたびに，表の 1 行分
 *   (実行中・ready・semaphore[0] のキューと count) を配列に記録する．
 *   trace_pv はカーネルの中 (走行レベル 7・hard_clock) から呼ばれるので，
 *   printf せず配列に写すだけ．TRACE_MAX 行たまったら task1 が表示する．
 *   タイマ周期は 65535 (約 6.5 秒) にしてある (mtk_asm.s の TEMP)．
 *
 *   期待 (STEP 2): 表 2.2 の行．count が -2 まで下がり，
 *     以降は V(0) [task k] → P(0) [task k] の 2 行ずつで 1 → 2 → 3 と回る．
 *   期待 (STEP 1): タイマ (S の行) が来るまで task1 が P(0)/V(0) をくり返す．
 ***************************************************************/
#define C12_STEP 2

extern void skipmt(void);   /* mtk_c.h のコメントを外すまでの仮宣言 */

#define TRACE_MAX 14
#define SEM_FIRST 0         /* 表示するセマフォの範囲 */
#define SEM_LAST  0
#define NSEM_SHOW (SEM_LAST - SEM_FIRST + 1)

typedef struct {
    char ev;                         /* 'B' = begin_sch, 'P', 'V', 'S' = skipmt/タイマ */
    char sem;
    char caller;                     /* P/V を呼んだタスク (S なら切り替えられたタスク) */
    char run;                        /* その後に実行中のタスク */
    char ready[NUMTASK + 1];
    char q[NSEM_SHOW][NUMTASK + 1];
    int  count[NSEM_SHOW];
} TRACE;

static TRACE trace[TRACE_MAX];
static volatile int trace_n = 0;

/* キューを "23" のような文字列に写す (空なら "-") */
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
        copy_queue(t->q[i], semaphore[SEM_FIRST + i].task_list);
        t->count[i] = semaphore[SEM_FIRST + i].count;
    }
    trace_n++;
}

/* 記録がたまったら 1 回だけ表示 (task1 から呼ぶ．P(0)〜V(0) の外で) */
static void dump_trace(void)
{
    static int done = 0;
    int k, i;

    if (done || trace_n < TRACE_MAX)
        return;
    done = 1;
    printf("\n%-22s %-4s %-5s", "Events", "task", "ready");
    for (i = SEM_FIRST; i <= SEM_LAST; i++)
        printf(" semp[%d](cnt)", i);
    printf("\n");
    for (k = 0; k < TRACE_MAX; k++) {
        TRACE *t = &trace[k];
        if (t->ev == 'B')
            printf("%-22s", "begin_sch()");
        else if (t->ev == 'S')
            printf("skipmt/Timer [task %d]  ", t->caller);
        else
            printf("%c(%d) [task %d]         ", t->ev, t->sem, t->caller);
        printf(" %-4d %-5s", t->run, t->ready);
        for (i = 0; i < NSEM_SHOW; i++)
            printf(" %-5s(%2d)    ", t->q[i], t->count[i]);
        printf("\n");
    }
}

/* ユーザタスク1 (図 2.10 b．k = 1 だけ f を使う) */
void task1(void)
{
    int f = 0;

    trace_pv('B', 0, curr_task);   /* begin_sch の直後の行 */
    while (1) {
        P(0);
#if C12_STEP == 2
        if (f == 0) { skipmt(); f = 1; }
#endif
        outbyte('A');
        delay();
        V(0);
        dump_trace();
    }
}

/* ユーザタスク2 */
void task2(void)
{
    while (1) {
        P(0);
        outbyte('B');
        delay();
        V(0);
    }
}

/* ユーザタスク3 */
void task3(void)
{
    while (1) {
        P(0);
        outbyte('C');
        delay();
        V(0);
    }
}

/* メインプログラム */
int main(void)
{
    /* カーネルの初期化 */
    init_kernel();

    /* セマフォの初期値 */
    semaphore[0].count = 1;     /* CPU を 1 つの共有資源とみなす */

    /* ユーザタスクの登録 */
    set_task(task1);
    set_task(task2);
    set_task(task3);

    {   /* Initialize の行 */
        char r[NUMTASK + 1];
        copy_queue(r, ready);
        printf("\nInitialize             -    %s     -    (%2d)\n", r, semaphore[0].count);
    }

    /* マルチタスク処理の開始 */
    begin_sch();

    return 0;
}
