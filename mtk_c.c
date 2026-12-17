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

  q_change++;                      /*キューが変わったことを表示関数に知らせる*/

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
    q_change++;                      /*キューが変わったことを表示関数に知らせる*/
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
 * init_sem_count() : セマフォの初期 count を割り振り表 (mtk_c.h) のとおりに入れる
 *   【入力】なし   【戻り値】なし
 *   main() で init_kernel() の後，begin_sch() の前に呼ぶ．
 *   表を変えたら mtk_c.h の表とこの配列の両方を直す．
 ***************************************************************/
static const int sem_init[NUMSEMAPHORE] = {
  1,  /* 0 SEM_COM0_OUT */
  1,  /* 1 SEM_COM1_OUT */
  0,  /* 2 SEM_USER1_0  */
  0,  /* 3 SEM_USER1_1  */
  0,  /* 4 SEM_USER2_0  */
  0,  /* 5 SEM_USER2_1  */
  0,  /* 6 SEM_USER3_0  */
  0   /* 7 SEM_USER3_1  */
};

void init_sem_count(void)
{
  int i;

  for (i = 0; i < NUMSEMAPHORE; i++)
    semaphore[i].count = sem_init[i];
}



/***************************************************************
 * キュー表示関数 (D3: ready キュー，D4: セマフォのキューの確認用)
 *   担当: 松岡
 *   [T3] 出力先 fp を選べるようにした (fp = 0 なら dbg_out，それも 0 なら stdout)．
 *        set_dbg_out(com1out) とすればポート1 をデバッグ表示専用にできる．
 *   ユーザタスクから呼ぶ (printf を使うので，走行レベル 7 の中では呼ばない)．
 *
 *   [T3] 表示はシリアル出力なので時間がかかり，表示の途中でタスク切替えが
 *        起きるとキューが変わってしまう．そこで先にキューを丸ごとコピー
 *        (スナップショット) してから，コピーの方を表示する．
 *        コピーの前後で q_change が変わっていたら途中で切替えが起きたので
 *        コピーし直す (タスク切替えは必ず addq を通るので検出できる)．
 *        ユーザタスクは割込み禁止にできない (SR は特権) ので，この方法にした．
 ***************************************************************/
#define BARRIER() __asm__ __volatile__("" ::: "memory")  /*コンパイラに読む順番を入れ替えさせない*/

typedef struct {
  TASK_ID_TYPE curr;
  TASK_ID_TYPE ready;
  int          count[NUMSEMAPHORE];
  TASK_ID_TYPE head[NUMSEMAPHORE];
  TASK_ID_TYPE next[NUMTASK + 1];
  int          used[NUMTASK + 1];
} SNAPSHOT;

/* 戻り値: 0 ならきれいにコピーできた，-1 なら何度やっても途中で変わった */
static int take_snapshot(SNAPSHOT *s)
{
  int k, i;
  unsigned int before;

  for (k = 0; k < 8; k++) {
    before = q_change;
    BARRIER();
    s->curr  = curr_task;
    s->ready = ready;
    for (i = 0; i < NUMSEMAPHORE; i++) {
      s->count[i] = semaphore[i].count;
      s->head[i]  = semaphore[i].task_list;
    }
    for (i = 0; i <= NUMTASK; i++) {
      s->next[i] = task_tab[i].next;
      s->used[i] = (i != 0 && task_tab[i].status == USED);
    }
    BARRIER();
    if (before == q_change)
      return 0;
  }
  return -1;
}

void set_dbg_out(FILE *fp)
{
  dbg_out = fp;
}

static FILE *out(FILE *fp)
{
  if (fp != 0)      return fp;
  if (dbg_out != 0) return dbg_out;
  return stdout;
}

/* キューの先頭 t から next をたどって "[ 2 3 ]" の形で出す．
 * appear が 0 でなければ，出てきたタスクの回数を数える．
 * 戻り値: たどった個数 (壊れていたら -1) */
static int print_queue(FILE *fp, TASK_ID_TYPE t, const SNAPSHOT *s, int *appear)
{
  int n = 0;                       /*たどった個数*/

  if (fp) fprintf(fp, "[");
  while (t != NULLTASKID) {
    if (t < 1 || t > NUMTASK) {    /*[T3]範囲外の ID → task_tab の外を読む前に止める*/
      if (fp) fprintf(fp, " ?%d ]", t);
      return -1;
    }
    if (n >= NUMTASK) {            /*多すぎる→ループしている*/
      if (fp) fprintf(fp, " !LOOP ]");
      return -1;
    }
    if (fp) fprintf(fp, " %d", t);
    if (appear) appear[t]++;
    t = s->next[t];
    n++;
  }
  if (fp) fprintf(fp, " ]");
  return n;
}

/*例: curr=1 ready=[ 2 3 ]*/
void fshow_ready(FILE *fp)
{
  SNAPSHOT s;

  fp = out(fp);
  take_snapshot(&s);
  fprintf(fp, "curr=%d ready=", s.curr);
  print_queue(fp, s.ready, &s, 0);
  fprintf(fp, "\n");
  fflush(fp);
}

/* 例: sem[1] count=-1 queue=[ 2 ] */
static void print_sem(FILE *fp, SEMAPHORE_ID_TYPE i, const SNAPSHOT *s)
{
  fprintf(fp, "sem[%d] count=%d queue=", i, s->count[i]);
  print_queue(fp, s->head[i], s, 0);
  fprintf(fp, "\n");
}

void fshow_sem(FILE *fp, SEMAPHORE_ID_TYPE sem_id)
{
  SNAPSHOT s;

  fp = out(fp);
  if (sem_id < 0 || sem_id >= NUMSEMAPHORE) {   /*[T3]範囲チェック*/
    fprintf(fp, "sem[%d] : no such semaphore\n", sem_id);
    fflush(fp);
    return;
  }
  take_snapshot(&s);
  print_sem(fp, sem_id, &s);
  fflush(fp);
}

/* ready と全セマフォをまとめて表示し，最後にキューが正しいか調べる．
 * [T3] 調べること (注意事項 4 p.43, p.20-21)
 *   ・登録済みのタスクは「実行中」か「どれか 1 つのキュー」にちょうど 1 回いる
 *   ・count >= 0 なら待ちタスクはいない，count < 0 なら待ちタスク数 = -count */
void fshow_all_queues(FILE *fp)
{
  SNAPSHOT s;
  int appear[NUMTASK + 1];
  int i, n;

  fp = out(fp);
  if (take_snapshot(&s) < 0)
    fprintf(fp, "(copy unstable)\n");

  for (i = 0; i <= NUMTASK; i++)
    appear[i] = 0;
  if (s.curr >= 1 && s.curr <= NUMTASK)
    appear[s.curr]++;

  fprintf(fp, "curr=%d ready=", s.curr);
  print_queue(fp, s.ready, &s, appear);
  fprintf(fp, "\n");

  for (i = 0; i < NUMSEMAPHORE; i++) {
    print_sem(fp, i, &s);
    n = print_queue(0, s.head[i], &s, appear);
    if (n >= 0 && ((s.count[i] >= 0 && n != 0) ||
                   (s.count[i] <  0 && n != -s.count[i])))
      fprintf(fp, "  !! sem[%d] count=%d but %d waiting\n", i, s.count[i], n);
  }

  for (i = 1; i <= NUMTASK; i++) {
    if (s.used[i] && appear[i] != 1)
      fprintf(fp, "  !! task %d appears %d times (must be 1)\n", i, appear[i]);
    if (!s.used[i] && appear[i] != 0)
      fprintf(fp, "  !! unregistered task %d is in a queue\n", i);
  }
  fflush(fp);
}

/* テーマ2 と同じ呼び方 (dbg_out に出す) */
void show_ready(void)                    { fshow_ready(0); }
void show_sem(SEMAPHORE_ID_TYPE sem_id)  { fshow_sem(0, sem_id); }
void show_all_queues(void)               { fshow_all_queues(0); }

/***************************************************************
 * スタック使用量の確認 [T3]
 *   担当: 松岡
 *   fill_stacks()       : 全スタックを 0xA5 で塗る．
 *                         init_kernel() の後，set_task() の前に呼ぶ
 *                         (set_task の中の init_stack が積んだ値を消さないため)．
 *   fshow_stack_usage() : 各スタックの 0xA5 が消えている深さ = 使った最大量を出す．
 *                         スタックは番地の大きい方から小さい方へ伸びるので，
 *                         先頭 (番地の小さい方) から 0xA5 が続く長さを数える．
 ***************************************************************/
#define STACK_MARK 0xA5

void fill_stacks(void)
{
  int i, k;

  for (i = 0; i < NUMTASK; i++) {
    for (k = 0; k < STKSIZE; k++) {
      stacks[i].ustack[k] = (char)STACK_MARK;
      stacks[i].sstack[k] = (char)STACK_MARK;
    }
  }
}

static int stack_used(const char *st)
{
  int k = 0;

  while (k < STKSIZE && (unsigned char)st[k] == STACK_MARK)
    k++;
  return STKSIZE - k;
}

/* 例: task1 ustack  812/4096  sstack  196/4096 */
void fshow_stack_usage(FILE *fp)
{
  int id, u, s;

  fp = out(fp);
  for (id = 1; id <= NUMTASK; id++) {
    if (task_tab[id].status != USED)
      continue;
    u = stack_used(stacks[id - 1].ustack);
    s = stack_used(stacks[id - 1].sstack);
    fprintf(fp, "task%d ustack %4d/%d  sstack %4d/%d%s\n",
            id, u, STKSIZE, s, STKSIZE,
            (u >= STKSIZE || s >= STKSIZE) ? "  <-- OVERFLOW?" : "");
  }
  fflush(fp);
}
