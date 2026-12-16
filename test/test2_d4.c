/***************************************************************
 * test2_d4.c : D4 セマフォ表示タスクを動かしながら P/V を確かめる (テキスト p.42)
 *   見る所: P, V, trap #1 (pv_handler)，セマフォのキューの操作．
 *
 *   semaphore[0] (count = 1) で画面への出力を排他制御する．
 *   task1・task2 は P(0) → "in" → 少し待つ → "out" → V(0) をくり返す．
 *   task3 (表示タスク) も P(0) を取ってから ready と semaphore[0] を表示する．
 *   表示タスクが P(0) を持っている間に来たタスクは，semaphore[0] で待つ．
 *   タイマ (約 1 秒) でも切り替わる．
 *
 *   期待: "in" と "out" が必ず同じタスクで対になる (間に別のタスクの in がない)．
 *         表示で count が 0 / -1 / -2，queue に待っているタスクが並ぶことがある．
 *   make test2_d4
 ***************************************************************/
#include <stdio.h>
#include "mtk_c.h"

extern void outbyte(int ch, unsigned char c);  /* I2 案 A：ポートが先 */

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

static void worker(int id)
{
    while (1) {
        P(0);
        printf("task%d: in\n", id);
        delay();
        printf("task%d: out\n", id);
        V(0);
        delay();
    }
}

void task1(void) { worker(1); }
void task2(void) { worker(2); }

/* セマフォ表示タスク */
void task3(void)
{
    while (1) {
        P(0);
        printf("-- task3: ");
        show_ready();
        printf("-- task3: ");
        show_sem(0);
        V(0);
        delay();
        delay();
    }
}

int main(void)
{
    init_kernel();
    semaphore[0].count = 1;
    set_task(task1);
    set_task(task2);
    set_task(task3);
    begin_sch();
    return 0;
}
