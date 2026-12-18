/***************************************************************
 * mtk_c.h : カーネルの定数・型・大域変数・関数宣言
 *           (テキスト 2.5.2 節 p.32-35, 図 2.7 p.34)
 *   担当: データ構造（松岡）
 *
 *   mtk_c.c と test2.c の両方から #include する．
 *   大域変数は mtk_c.c でだけ実体を置き，ほかのファイルでは extern にする
 *   (p.31: #ifdef〜#else〜#endif で切り替える)．
 *     mtk_c.c :  #define MTK_C_BODY  してから  #include "mtk_c.h"
 *     test2.c :  そのまま #include "mtk_c.h"
 *
 *   【注意】ここを変えるときは班に一声かける（全員のコードに効く）．
 *           TCB_TYPE のフィールドの順番・型は mtk_asm.s の
 *           オフセット (TCB_SIZE, TCB_STACK_PTR) と必ず合わせる．
 ***************************************************************/
#ifndef MTK_C_H
#define MTK_C_H

#include <stdio.h>

#ifdef MTK_C_BODY
#define EXTERN                  /* mtk_c.c: 実体を置く */
#else
#define EXTERN extern           /* ほかのファイル: extern 宣言 */
#endif

/***************
 * 定数 (p.35)
 ***************/
#define NULLTASKID   0          /* キューの終端．タスク ID には使わない */
#define NUMTASK      8          /* 最大タスク数 (p.35 は 5 くらい．個人アプリで 7 タスク使うので 8 にした．12/18) */
#define NUMSEMAPHORE 8          /* セマフォの数．下の割り振り表の行数*/
#define STKSIZE      4096       /* NUMTASK × 2 × STKSIZE = 8 × 2 × 4096 */


/*セマフォ番号の割り振り表*/
#define SEM_COM0_OUT 0
#define SEM_COM1_OUT 1
#define SEM_USER1_0  2
#define SEM_USER1_1  3
#define SEM_USER2_0  4
#define SEM_USER2_1  5
#define SEM_USER3_0  6
#define SEM_USER3_1  7


/* TCB の使用状態 (status) の記号定数 (p.35) */
#define UNDEFINED    0          /* 未使用 */
#define USED         1          /* 登録済み (set_task で設定) */

/***************
 * 型 (p.33-35)
 ***************/
typedef int TASK_ID_TYPE;
typedef int SEMAPHORE_ID_TYPE;  /* セマフォ ID (show_sem の引数) */

/* TCB (Task Control Block)．添字 = タスク ID (0 番は使わない) */
typedef struct {
    void (*task_addr)();        /* タスク関数の先頭番地 */
    void *stack_ptr;            /* 中断時の SSP (asm から +4 で参照) */
    int priority;               /* 優先度 (テーマ2 では使わない) */
    int status;                 /* 使用状態 (UNDEFINED など) */
    TASK_ID_TYPE next;          /* 同じキューで次に並ぶタスクの ID */
} TCB_TYPE;

/* セマフォ (p.33, 2.5.7 p.43) */
typedef struct {
    int count;                  /* 1 以上: 空き / 0: 使用中 / 負: 待ちあり */
    int nst;                    /* 予約 (2.5.8 の waitP で使う) */
    TASK_ID_TYPE task_list;     /* このセマフォを待つタスクのキュー (先頭 ID) */
} SEMAPHORE_TYPE;

/* タスクスタック．ID が id のタスクは stacks[id-1] を使う (p.32) */
typedef struct {
    char ustack[STKSIZE];       /* ユーザスタック */
    char sstack[STKSIZE];       /* スーパバイザスタック */
} STACK_TYPE;

/***************
 * 大域変数 (p.32)．curr_task, next_task, task_tab は asm からも見る
 ***************/
EXTERN TASK_ID_TYPE   curr_task;                /* 実行中のタスク */
EXTERN TASK_ID_TYPE   new_task;                 /* 登録作業中のタスク */
EXTERN TASK_ID_TYPE   next_task;                /* 次に実行するタスク */
EXTERN TASK_ID_TYPE   ready;                    /* ready キュー (先頭 ID) */
EXTERN SEMAPHORE_TYPE semaphore[NUMSEMAPHORE];
EXTERN TCB_TYPE       task_tab[NUMTASK + 1];
EXTERN STACK_TYPE     stacks[NUMTASK];


/*デバック表示用*/
EXTERN FILE *dbg_out;                           /* show_xxx() の出力先 (0 なら stdout) */
EXTERN volatile unsigned int q_change;          /* addq/removeq のたびに +1 */


/***************
 * mtk_c.c の関数 (2.5.2 節)
 ***************/
void init_kernel(void);
void set_task(void (*func)());
void *init_stack(TASK_ID_TYPE id);
void begin_sch(void);
void addq(TASK_ID_TYPE *q, TASK_ID_TYPE id);
TASK_ID_TYPE removeq(TASK_ID_TYPE *q);
void sched(void);
void sleep(int ch);
void wakeup(int ch);
void p_body(int id);
void v_body(int id);


/*セマフォの初期 count を割り振り表のとおりに入れる main() で init_kernel() の後，begin_sch() の前に呼ぶ．*/
void init_sem_count(void);


/* デバッグ表示 (4日目txt: D3 で ready キュー，D4 でセマフォのキューを確認)
 *      fshow_xxx(fp) は出力先 fp を選べる (fp = 0 なら dbg_out)．
 *      show_xxx() はテーマ2 と同じ呼び方で，dbg_out に出す．
 *      set_dbg_out(com1out) とすればポート1 をデバッグ表示専用にできる．
 *      ユーザタスクか begin_sch() 前の main() からだけ呼ぶ*/
void set_dbg_out(FILE *fp);
void fshow_ready(FILE *fp);
void fshow_sem(FILE *fp, SEMAPHORE_ID_TYPE sem_id);
void fshow_all_queues(FILE *fp);
void show_ready(void);
void show_sem(SEMAPHORE_ID_TYPE sem_id);
void show_all_queues(void);


/*スタック使用量の確認*/
void fill_stacks(void);                 /*init_kernel() の後，set_task() の前に呼ぶ*/
void fshow_stack_usage(FILE *fp);       /*タスクを一通り動かした後に呼ぶ*/

/***************
 * mtk_asm.s のルーチン (2.5.3 節)
 ***************/
extern void first_task(void);
extern void pv_handler(void);
extern void P(int id);
extern void V(int id);
extern void swtch(void);
extern void hard_clock(void);
extern void init_timer(void);
extern void skipmt(void);       /* オプション 2.5.6 */

#endif /* MTK_C_H */
