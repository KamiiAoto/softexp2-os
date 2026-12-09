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
 * [C13 一時テスト] main へマージする前に revert する
 *   図 2.11（セマフォによるタスク同期，N = 3）を表 2.3 (p.46) と照合する．
 *   task0 は監視用．set_task の順で ID は task0 = 1, task1 = 2, … になるので，
 *   表示は「ID - 1」にして表 2.3 の番号にそろえる．
 *
 *   記録するのは表 2.3 に出る行だけ:
 *     P(1)・V(1)，task0 の if が成り立った時 (I)，
 *     hard_clock で実際に切り替わった時 (S: skipmt かタイマ)．
 *   P(0)・V(0) (nttask を守るだけ) と，task0 が 1 人で skipmt して
 *   自分に戻るだけの S は記録しない．
 *   TRACE_MAX 行たまったら task0 が表示する．
 *   タイマ周期は 65535 (約 6.5 秒) にしてある (mtk_asm.s の TEMP)．
 *
 *   期待: 表 2.3 の順．停止順 (P(1) の順) は表と違ってよい (p.46「順不同」)．
 *     表では task1 がタイマで後回しになっている．周期が長いと 1 → 2 → 3 の順になる．
 *     最後は if [task 0] → V(1)×3 で 3 つとも ready へ戻り，nttask = 0．
 ***************************************************************/
#define N 3

extern void skipmt(void);   /* mtk_c.h のコメントを外すまでの仮宣言 */

volatile int nttask;        /* 停止したタスクの数 (図 2.11 a) */

#define TRACE_MAX 16

typedef struct {
    char ev;                         /* 'B' = begin_sch, 'P', 'V', 'S' = skipmt/タイマ, 'I' = if 成立 */
    char sem;
    char caller;                     /* 呼んだタスク (S なら切り替えられたタスク) */
    char run;                        /* その後に実行中のタスク */
    char ready[NUMTASK + 1];
    char q1[NUMTASK + 1];            /* semaphore[1] のキュー */
    int  count1;
    int  nttask;
} TRACE;

static TRACE trace[TRACE_MAX];
static volatile int trace_n = 0;

/* キューを "230" のような文字列に写す (ID - 1 = 表の番号．空なら "-") */
static void copy_queue(char *dst, TASK_ID_TYPE head)
{
    int n = 0;
    while (head != NULLTASKID && n < NUMTASK) {
        dst[n++] = '0' + head - 1;
        head = task_tab[head].next;
    }
    if (n == 0)
        dst[n++] = '-';
    dst[n] = 0;
}

void trace_pv(char ev, int sem, TASK_ID_TYPE run)
{
    TRACE *t;

    if (trace_n >= TRACE_MAX)
        return;
    if ((ev == 'P' || ev == 'V') && sem != 1)
        return;                      /* P(0)・V(0) は表に出さない */
    if (ev == 'S' && run == curr_task)
        return;                      /* 切り替わらなかった skipmt */
    t = &trace[trace_n];
    t->ev = ev;
    t->sem = sem;
    t->caller = curr_task;
    t->run = run;
    copy_queue(t->ready, ready);
    copy_queue(t->q1, semaphore[1].task_list);
    t->count1 = semaphore[1].count;
    t->nttask = nttask;
    trace_n++;
}

/* 記録がたまったら 1 回だけ表示 (task0 から呼ぶ) */
static void dump_trace(void)
{
    static int done = 0;
    int k;

    if (done || trace_n < TRACE_MAX)
        return;
    done = 1;
    printf("\n%-24s %-4s %-5s %-12s %s\n", "Events", "task", "ready", "semp[1](cnt)", "nttask");
    for (k = 0; k < TRACE_MAX; k++) {
        TRACE *t = &trace[k];
        switch (t->ev) {
        case 'B': printf("%-24s", "begin_sch()"); break;
        case 'S': printf("skipmt/Timer [task %d]   ", t->caller - 1); break;
        case 'I': printf("if (nttask == %d) [task %d]", N, t->caller - 1); break;
        default:  printf("%c(%d) [task %d]           ", t->ev, t->sem, t->caller - 1); break;
        }
        printf(" %-4d %-5s %-5s(%2d)    %d\n", t->run - 1, t->ready, t->q1, t->count1, t->nttask);
    }
}

/* 監視用タスク (図 2.11 c．while(1) は自分で足す) */
void task0(void)
{
    int k;

    trace_pv('B', 0, curr_task);   /* begin_sch の直後の行 */
    while (1) {
        if (nttask == N) {
            trace_pv('I', 0, curr_task);
            nttask = 0;
            for (k = 0; k < N; k++)
                V(1);
        }
        dump_trace();
        skipmt();
    }
}

/* task k (図 2.11 b) */
static void task_k(char c)
{
    while (1) {
        outbyte(c);                /* some tasks here */
        delay();
        P(0); nttask++; V(0);
        P(1);
    }
}

void task1(void) { task_k('1'); }
void task2(void) { task_k('2'); }
void task3(void) { task_k('3'); }

/* メインプログラム */
int main(void)
{
    /* カーネルの初期化 */
    init_kernel();

    /* セマフォの初期値 */
    semaphore[0].count = 1;     /* nttask を守る (カウンティング) */
    semaphore[1].count = 0;     /* タスクを止める (バイナリ) */
    nttask = 0;

    /* ユーザタスクの登録 */
    set_task(task0);
    set_task(task1);
    set_task(task2);
    set_task(task3);

    {   /* Initialize の行 */
        char r[NUMTASK + 1];
        copy_queue(r, ready);
        printf("\nInitialize               -    %-5s -    (%2d)    %d\n", r, semaphore[1].count, nttask);
    }

    /* マルチタスク処理の開始 */
    begin_sch();

    return 0;
}
