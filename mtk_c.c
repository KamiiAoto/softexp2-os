/***************************************************************
 * mtk_c.c : カーネル本体（C 側）(テキスト 2.5.2 節 p.32-38)
 *   担当: キュー・デバッグ表示（松岡）・登録と開始（副田）・セマフォ（田邉）
 *         関数ごとの担当は各関数の上に書いた．
 *
 *   大域変数の実体はここに置く（mtk_c.h の EXTERN が空になる）．
 *   キュー操作は addq/removeq だけを使う（注意事項 3 p.43）．
 *   実行中のタスクはどのキューにも入っていない（注意事項 4 p.43）．
 ***************************************************************/
#include <stdio.h>     /*show_readyなどのprintf用*/
#define MTK_C_BODY
#include "mtk_c.h"

/***************************************************************
 * init_kernel() : カーネルの初期化 (p.35)
 *   担当: 副田
 *   【入力】なし   【戻り値】なし
 *   【処理内容】(1) TCB をすべて空にする
 *               (2) ready キューを空 (NULLTASKID) にする
 *               (3) pv_handler を TRAP #1 の割込みベクタに登録する
 *                   (ベクタ番地 = (32+1)*4．関数ポインタへの型変換: 注意事項 6)
 *               (4) セマフォの値を初期化する
 ***************************************************************/
void init_kernel(void)
{
    int i;

    /* TCBの初期化 */
    for (i = 0; i <= NUMTASK; i++) {
        task_tab[i].task_addr = 0;
        task_tab[i].stack_ptr = 0;
        task_tab[i].priority = 0;
        task_tab[i].status = UNDEFINED;
        task_tab[i].next = NULLTASKID;
    }

    /* タスク管理変数の初期化 */
    curr_task = NULLTASKID;
    new_task = NULLTASKID;
    next_task = NULLTASKID;

    /* readyキューの初期化 */
    ready = NULLTASKID;

    /* TRAP #1の割り込みベクタの設定 */
    *(void (* volatile *)(void))0x84 = pv_handler;

    /* セマフォの初期化 */
    for (i = 0; i < NUMSEMAPHORE; i++) {
        semaphore[i].count = 0;
        semaphore[i].nst = 0;
        semaphore[i].task_list = NULLTASKID;
    }
}

/***************************************************************
 * set_task(func) : ユーザタスクを登録する (p.36)
 *   担当: 副田
 *   【入力】func = タスク関数の先頭番地   【戻り値】なし
 *   【処理内容】(1) 空いている TCB (0 番以外) を探し，その ID を new_task に
 *               (2) task_addr, status を登録
 *               (3) init_stack(new_task) の戻り値を stack_ptr に
 *               (4) addq で ready キューにつなぐ
 ***************************************************************/
void set_task(void (*func)())
{
    TASK_ID_TYPE id;

    new_task = NULLTASKID;

    /* 空いているTCBを探す */
    for (id = 1; id <= NUMTASK; id++) {
        if (task_tab[id].status == UNDEFINED) {
            new_task = id;
            break;
        }
    }

    /* 空きがなければ登録しない */
    if (new_task == NULLTASKID || func == 0) {
        return;
    }

    /* タスク情報の登録 */
    task_tab[new_task].task_addr = func;
    task_tab[new_task].priority = 0;
    task_tab[new_task].next = NULLTASKID;

    /* スタックの初期化 */
    task_tab[new_task].stack_ptr = init_stack(new_task);

    if (task_tab[new_task].stack_ptr == 0) {
        task_tab[new_task].task_addr = 0;
        new_task = NULLTASKID;
        return;
    }

    /* 使用中の状態に変更 */
    task_tab[new_task].status = USED;

    /* readyキューに追加 */
    addq(&ready, new_task);
}

/***************************************************************
 * init_stack(id) : タスク id のスタックを最初に動き出せる形にする (p.36, 図 2.8 p.37)
 *   担当: 副田
 *   【入力】id = タスク ID   【戻り値】積み終えた SSP (id が範囲外なら 0)
 *   【処理内容】スーパバイザスタックの底から PC (タスク関数の番地) 4B・SR 2B・
 *               レジスタ 15 本分 60B・USP 4B を積む．first_task・swtch が
 *               この逆の順で戻す (注意事項 2 p.43)．
 ***************************************************************/
void *init_stack(TASK_ID_TYPE id)
{
    unsigned char *sp;
    unsigned long pc;
    unsigned long usp;
    int i;

    if (id < 1 || id > NUMTASK) {
        return 0;
    }

    sp = (unsigned char *)stacks[id - 1].sstack
         + STKSIZE;

    usp = (unsigned long)
          (stacks[id - 1].ustack + STKSIZE);

    pc = (unsigned long)task_tab[id].task_addr;

    if (((unsigned long)sp & 1UL) ||
        (usp & 1UL)) {
        return 0;
    }

    for (i = 0; i < 4; i++) {
        *(--sp) = (unsigned char)(pc >> (8 * i));
    }

    *(--sp) = 0;
    *(--sp) = 0;

    for (i = 0; i < 60; i++) {
        *(--sp) = 0;
    }

    for (i = 0; i < 4; i++) {
        *(--sp) = (unsigned char)(usp >> (8 * i));
    }

    return (void *)sp;
}

/***************************************************************
 * begin_sch() : 最初のタスクを起動する (p.36)
 *   担当: 副田
 *   【入力】なし   【戻り値】なし (戻ってこない)
 *   【処理内容】(1) removeq(&ready) で最初のタスクを curr_task に
 *               (2) init_timer() でタイマを設定
 *               (3) first_task() で起動
 ***************************************************************/
void begin_sch(void)
{
    /* readyキューから最初のタスクを取り出す */
    curr_task = removeq(&ready);

    /* 実行可能なタスクが存在しない場合 */
    if (curr_task == NULLTASKID) {
        return;
    }

    /* タイマの初期化 */
    init_timer();

    /* 最初のタスクを起動 */
    first_task();
}

/***************************************************************
 * addq(q, id) : キュー q の末尾にタスク id をつなぐ (p.37, 例 p.33-34)
 *   担当: 松岡
 *   【入力】q = キューへのポインタ (&ready, &semaphore[i].task_list)
 *           id = タスク ID
 *   【戻り値】なし
 *   【処理内容】空のキューのときと，末尾を探すときを分ける．
 *               最後に task_tab[id].next = NULLTASKID．
 ***************************************************************/
void addq(TASK_ID_TYPE *q, TASK_ID_TYPE id)
{
  TASK_ID_TYPE t;
  
  if (id == NULLTASKID)
    return;

  task_tab[id].next = NULLTASKID;  /*新しい末尾*/

  if (*q == NULLTASKID) {           /*空キューを先頭に*/
    *q = id;
    return;
  }

  t = *q;
  while (task_tab[t].next != NULLTASKID)  /*末尾を探す*/
    t = task_tab[t].next;
  task_tab[t].next = id;
}

/***************************************************************
 * removeq(q) : キュー q の先頭のタスクを取り出す (p.37)
 *   担当: 松岡
 *   【入力】q = キューへのポインタ
 *   【戻り値】取り出したタスクの ID (空なら NULLTASKID)
 ***************************************************************/
TASK_ID_TYPE removeq(TASK_ID_TYPE *q)
{
  TASK_ID_TYPE id = *q;

  if (id != NULLTASKID) {
    *q = task_tab[id].next;          /*２番目を新しい先頭に*/
    task_tab[id].next = NULLTASKID;  /*取り出したTCBを切り離す*/
  }
  return id;
}

/***************************************************************
 * sched() : 次に実行するタスクを決める (p.38)
 *   担当: 松岡
 *   【入力】なし   【戻り値】なし
 *   【処理内容】ready の先頭を removeq で取り出して next_task に．
 *               NULLTASKID なら無限ループ (全タスクが休眠している)．
 ***************************************************************/
void sched(void)
{
  next_task = removeq(&ready);
  if (next_task == NULLTASKID)
    while (1) {}
}

/***************************************************************
 * sleep(ch) : 実行中のタスクをセマフォ ch のキューで休眠させる (p.38)
 *   担当: 松岡
 *   【入力】ch = セマフォ ID   【戻り値】なし
 *   【処理内容】(1) semaphore[ch] のキューに curr_task をつなぐ
 *               (2) sched()   (3) swtch()
 ***************************************************************/
void sleep(int ch)
{
  addq(&semaphore[ch].task_list, curr_task);
  sched();
  swtch();
}

/***************************************************************
 * wakeup(ch) : セマフォ ch で休眠中のタスクを 1 つ起こす (p.38)
 *   担当: 松岡
 *   【入力】ch = セマフォ ID   【戻り値】なし
 *   【処理内容】semaphore[ch] のキューの先頭を ready キューにつなぎ直す．
 *               タスクスイッチはしない．
 ***************************************************************/
void wakeup(int ch)
{
  TASK_ID_TYPE id = removeq(&semaphore[ch].task_list);

  if (id != NULLTASKID)
    addq(&ready, id);
}

/***************************************************************
 * p_body(id) : P 命令の本体 (p.37, p.21-22)
 *   担当: 田邉
 *   【入力】id = セマフォ ID   【戻り値】なし
 *   【処理内容】(1) count を 1 減らす   (2) 取れなければ (負なら) sleep(id)
 *   pv_handler から走行レベル 7 で呼ばれる (アトミック)．
 ***************************************************************/
void p_body(int id)
{
    semaphore[id].count--; /* (1)カウント-1 */
    if (semaphore[id].count < 0){ /*(2)0未満（獲得できない）ならsleep*/
        sleep(id);
    } 
}

/***************************************************************
 * v_body(id) : V 命令の本体 (p.38, p.22)
 *   担当: 田邉
 *   【入力】id = セマフォ ID   【戻り値】なし
 *   【処理内容】(1) count を 1 増やす   (2) 待ちがあれば (0 以下なら) wakeup(id)
 ***************************************************************/
void v_body(int id)
{
    semaphore[id].count++; /* (1)カウント+1 */
    if (semaphore[id].count <= 0){ /*(2)0以下（起こすスペースあり）ならwakeup*/
        wakeup(id);
    } 
}

/***************************************************************
 * キュー表示関数 (D3: ready キュー，D4: セマフォのキューの確認用)
 *   担当: 松岡
 *   print_queue(t) : キューの先頭 t から next をたどって "[ 2 3 ]" の形で出す．
 *                    NUMTASK 個を超えたらループしているとみなして止める．
 *   ユーザタスクから呼ぶ (printf を使うので，走行レベル 7 の中では呼ばない)．
 ***************************************************************/
static void print_queue(TASK_ID_TYPE t)
{
  int n = 0;                       /*たどった個数*/
  
  printf("[");
  while (t != NULLTASKID) {
    if (n >= NUMTASK) {          /*多すぎる→ループしている*/
      printf (" !LOOP");
      break;
    }
    printf(" %d", t);
    t = task_tab[t].next;
    n++;
  }
  printf(" ]");
}


/*例: curr=1 ready=[ 2 3 ]*/
void show_ready(void)
{
  printf("curr=%d ready=", curr_task);
  print_queue(ready);
  printf("\n");
}

/* 例: sem[1] count=-1 queue=[ 2 ] */
void show_sem(SEMAPHORE_ID_TYPE sem_id)
{
  printf("sem[%d] count=%d queue=", sem_id, semaphore[sem_id].count);
  print_queue(semaphore[sem_id].task_list);
  printf("\n");
}

/*ready と全セマフォをまとめて表示*/
void show_all_queues(void)
{
  int i;

  show_ready();
  for (i = 0; i < NUMSEMAPHORE; i++)
    show_sem(i);
}
