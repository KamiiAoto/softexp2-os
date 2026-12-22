/***************************************************************
 * user_kamii.c : テーマ3 個人開発部のアプリ (神井)
 *   論理回路のクロック同期シミュレータ (3 ビットの同期カウンタ)
 *     ・FF (フリップフロップ) 1 個を 1 タスクにする．
 *     ・clock_task が 1 クロックごとに「計算せよ」(SEM_TICKn) を送り，
 *       全部の FF の「終わった」(SEM_DONE) を待ってから，値をまとめて更新する．
 *     ・入力 (EN・RST) は，2 つのポートの人と，乱数でノイズを入れるタスクから
 *       いつでも入る．入力レジスタは共有資源なので SEM_INPUT で守る．
 *     ・ポート 1 に時間を下に流す縦の波形，ポート 0 に操作の記録を出す．
 *
 *   make user_kamii → m68k-term で xm user_kamii.abs
 *   端末を 2 つ (m68k-termUSB0 と m68k-termUSB1)．キーはどちらの端末でも効く．
 *
 *   タスク (7 個):
 *     clock_task        クロック．cur[] を更新し，波形を出す
 *     ff_task0〜2       FF．Q0・Q1・Q2 を 1 つずつ受け持つ
 *     in0_task，in1_task  ポート 0・1 のキー入力
 *     noise_task        ときどき EN・RST に 1 クロックだけのノイズを入れる
 *
 *   キー:
 *     e : EN (数える・止まる) の切り替え     r : RST (1 クロックだけ 0 に戻す)
 *     n : ノイズの入・切                     b : 同期あり・なしの切り替え
 *     + : 速く   - : 遅く                    p : 一時停止・再開
 *     d : キューとスタック使用量の表示       h : キーの一覧
 *
 *   期待:
 *     (1) 起動すると値が 0→1→…→7→0 と数える．Q0 は 1 行，Q1 は 2 行，
 *         Q2 は 4 行ごとに変わる．
 *         (最初の t = 0 の行は初期値．クロックはまだ来ていない)
 *     (2) e で止まる・動く，r で 0 に戻る．どちらの端末からでも効く．
 *     (3) n でノイズを入れると，2〜9 行に 1 回，次のどちらかが 1 行だけ出る．
 *           EN が反転: 数えている間は . になり 1 回数え損ねる．
 *                      e で止めている間は | になり 1 つ進んでしまう．
 *           RST が | : 0 に戻る．
 *     (4) 同期あり (sync) では order (FF を起こす順) が何でも NG は出ない．
 *         b で同期なし (ASYNC) にすると，order しだいで NG が出る．
 ***************************************************************/
#include <stdio.h>
#include "mtk_c.h"

extern int inkey(int ch);            /* 入力がなければ -1 をすぐ返す (I3) */
extern int init_com_streams(void);   /* csys68k.c：com0in〜com1out を作る */
extern FILE *com0in, *com0out, *com1in, *com1out;

/***************
 * セマフォ (2〜7 番はアプリで自由に使える．I9)
 ***************/
#define SEM_TICK0 2     /* 合図: ff_task0 へ「計算せよ」．初期値 0 */
#define SEM_TICK1 3     /* 合図: ff_task1 へ．初期値 0 */
#define SEM_TICK2 4     /* 合図: ff_task2 へ．初期値 0 */
#define SEM_DONE  5     /* 数える: FF からの「終わった」．初期値 0 */
#define SEM_INPUT 6     /* 排他: 入力レジスタ．初期値 1 (main で入れる) */

/***************
 * 信号
 *   cur[] は今のクロックの値 (FF は読むだけ)，
 *   nxt[] は次の値 (FF は自分の出力だけ書く)．
 *   clock_task だけが nxt[] を cur[] に写す (クロックの立ち上がりに当たる)．
 ***************/
#define NUM_FF 3
enum { SIG_EN, SIG_RST, SIG_Q0, SIG_Q1, SIG_Q2, NSIG };
static volatile int cur[NSIG];
static volatile int nxt[NSIG];
static volatile int async_now = 0;  /* 今のクロックは同期なしか (clock_task だけが書く) */

/***************
 * 入力レジスタ (in0・in1・noise・clock の 4 タスクで共有．SEM_INPUT で守る)
 *   人とノイズはいつでも書き，clock_task がクロックの頭で 1 回だけ取り込む．
 ***************/
static volatile int key_en    = 1;  /* EN のスイッチ */
static volatile int key_rst   = 0;  /* 1 = 次のクロックで RST．取り込んだら 0 に戻す */
static volatile int glitch_en  = 0; /* 1 = 次のクロックだけ EN を反転 */
static volatile int glitch_rst = 0; /* 1 = 次のクロックだけ RST を 1 にする */
static volatile int noise_on  = 0;
static volatile int async_on  = 0;  /* 1 = 同期なし */
static volatile unsigned long seed = 1;  /* 乱数の種．キーが押された間隔から作る */

/***************
 * 時間の変数
 *   書くときは SEM_INPUT の中で書く．読む側は，待つ間に何度も見て変化に
 *   すぐ気付きたいので，P せずに読む (1 回の読み出しは 1 命令で，途中の値は見えない)．
 ***************/
static volatile int paused    = 0;
static volatile int period    = 50; /* 1 クロックの長さ (delay() の回数) */
static volatile unsigned long clock_count = 0;  /* 入力を取り込んだ回数 (clock_task だけが書く) */

#define PERIOD_MIN 10
#define PERIOD_MAX 200

/* プログラム終了処理 (main から戻らないので呼ばれないが，リンクに要る) */
void exit(int status)
{
    for (;;) {
    }
}

/* 短い時間待ち．1 回ごとに skipmt() を挟めるように短くしてある */
#define DELAY_LOOPS 10000
static void delay(void)
{
    volatile unsigned long i;

    for (i = 0; i < DELAY_LOOPS; i++) {
    }
}

/* 乱数 (線形合同法)．*x が乱数の状態で，タスクごとに別の変数を渡す．
 * 下の方のビットは周期が短いので使わず，ビット 30〜16 の 15 個を返す (0〜32767) */
static int rnd(unsigned long *x)
{
    *x = *x * 1103515245UL + 12345UL;
    return (int)((*x >> 16) & 0x7fff);
}

/***************************************************************
 * FF: カウンタの 1 桁ずつ．「下の桁が全部 1 なら反転する」T フリップフロップ
 *   t (反転する条件) は，どの桁も EN = 0 なら 0 (止まる)．RST = 1 なら 0 に戻す．
 ***************************************************************/

/* FF sig の次の値を書く．同期なしのときは，わざと cur[] を直接書き換える
 * → 後から計算する FF が，書き換わった後の値を読んでしまう */
static void ff_output(int sig, int t)
{
    int q = cur[SIG_RST] ? 0 : (cur[sig] ^ t);

    if (async_now)
        cur[sig] = q;
    else
        nxt[sig] = q;
}

void ff_task0(void)
{
    while (1) {
        P(SEM_TICK0);                       /* 合図を待つ */
        ff_output(SIG_Q0, cur[SIG_EN]);
        V(SEM_DONE);                        /* 終わったと知らせる */
    }
}

void ff_task1(void)
{
    while (1) {
        P(SEM_TICK1);
        ff_output(SIG_Q1, cur[SIG_EN] & cur[SIG_Q0]);
        V(SEM_DONE);
    }
}

void ff_task2(void)
{
    while (1) {
        P(SEM_TICK2);
        ff_output(SIG_Q2, cur[SIG_EN] & cur[SIG_Q0] & cur[SIG_Q1]);
        V(SEM_DONE);
    }
}

/***************************************************************
 * クロック
 ***************************************************************/

/* FF を起こす順番．毎クロック乱数で選ぶ．
 * 同期ありなら，どの順でも結果は同じになる (cur / nxt に分けた効果) */
static const int order_tab[6][NUM_FF] = {
    {0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}
};

static int counter_value(void)
{
    return cur[SIG_Q2] * 4 + cur[SIG_Q1] * 2 + cur[SIG_Q0];
}

/* 1 本の信号を波形の 1 文字にする */
static char wave(int v)
{
    return v ? '|' : '.';
}

static void print_header(void)
{
    fprintf(com1out, "   t  EN RST | Q2 Q1 Q0 | value  mode  order\n");
}

/* 初期値の行 (t = 0)．クロックが来る前なので，mode と order はない */
static void print_first_row(void)
{
    fprintf(com1out, "%4d  %c   %c  |  %c  %c  %c |   %d    init   ---\n", 0,
            wave(cur[SIG_EN]), wave(cur[SIG_RST]),
            wave(cur[SIG_Q2]), wave(cur[SIG_Q1]), wave(cur[SIG_Q0]),
            counter_value());
    fflush(com1out);
}

/* 波形の 1 行．EN・RST はこのクロックで取り込んだ値，Q はその結果 */
static void print_row(int t, const int *order, int ok)
{
    fprintf(com1out, "%4d  %c   %c  |  %c  %c  %c |   %d    %s  %d%d%d%s\n", t,
            wave(cur[SIG_EN]), wave(cur[SIG_RST]),
            wave(cur[SIG_Q2]), wave(cur[SIG_Q1]), wave(cur[SIG_Q0]),
            counter_value(), async_now ? "ASYNC" : "sync ",
            order[0], order[1], order[2], ok ? "" : "  <-- NG");
    fflush(com1out);
}

/* クロック: 入力を取り込む → 合図 → 全員の完了を待つ → まとめて更新 → 波形 */
void clock_task(void)
{
    unsigned long x = 1;                    /* 起こす順番を決める乱数 */
    const int *order;
    int t = 0;
    int expect;                             /* 正しいカウンタならこうなる値 */
    int i;

    print_header();
    print_first_row();

    while (1) {
        for (i = 0; i < period || paused; i++) {
            delay();
            skipmt();                       /* 待つ間，ほかのタスクに番を譲る */
            if (paused)
                i = 0;
        }

        /* 入力レジスタはここで 1 回だけ取り込む (計算の途中で変わらないように) */
        P(SEM_INPUT);
        cur[SIG_EN]  = key_en ^ glitch_en;
        cur[SIG_RST] = key_rst | glitch_rst;
        key_rst = glitch_en = glitch_rst = 0;   /* 1 クロックだけ効かせる */
        async_now = async_on;
        clock_count++;
        V(SEM_INPUT);

        expect = cur[SIG_RST] ? 0 : (counter_value() + cur[SIG_EN]) % 8;

        order = order_tab[rnd(&x) % 6];
        for (i = 0; i < NUM_FF; i++)
            V(SEM_TICK0 + order[i]);        /* FF に「計算せよ」 */
        for (i = 0; i < NUM_FF; i++)
            P(SEM_DONE);                    /* 全部の FF が終わるまで待つ */

        if (!async_now) {                   /* クロックの立ち上がり: まとめて更新 */
            for (i = 0; i < NUM_FF; i++)
                cur[SIG_Q0 + i] = nxt[SIG_Q0 + i];
        }

        t++;
        if (t % 20 == 0)
            print_header();
        print_row(t, order, counter_value() == expect);
    }
}

/***************************************************************
 * キー入力 (ポート 0・1)
 ***************************************************************/
static void print_help(void)
{
    printf("e:EN r:RST n:noise b:sync/ASYNC +:fast -:slow p:pause d:debug h:help\n");
}

/* キー 1 つ分の処理．入力レジスタは SEM_INPUT，ポート 0 は SEM_COM0_OUT で守る．
 * 表示は遅いので，SEM_INPUT を返してから行う (2 つを同時に持たない) */
static void do_key(int port, int c)
{
    const char *name = 0;
    int v = 0;

    P(SEM_INPUT);
    switch (c) {
    case 'e': v = key_en = !key_en;       name = "EN";    break;
    case 'r': v = key_rst = 1;            name = "RST";   break;
    case 'n': v = noise_on = !noise_on;   name = "noise"; break;
    case 'b': v = async_on = !async_on;   name = "ASYNC"; break;
    case 'p': v = paused = !paused;       name = "pause"; break;
    case '+':
        if (period > PERIOD_MIN) period -= 10;
        v = period;
        name = "period";
        break;
    case '-':
        if (period < PERIOD_MAX) period += 10;
        v = period;
        name = "period";
        break;
    }
    V(SEM_INPUT);

    P(SEM_COM0_OUT);
    if (name) {
        printf("[port%d] %s = %d\n", port, name, v);
    } else if (c == 'd') {
        fshow_all_queues(stdout);
        fshow_stack_usage(stdout);
    } else if (c == 'h') {
        print_help();
    }
    fflush(stdout);
    V(SEM_COM0_OUT);
}

/* 入力タスクの本体．in0_task と in1_task が別々のスタックで同時に実行する */
static void input_loop(int port)
{
    unsigned long idle = 0;                 /* キーを待った回数 (乱数の種に使う) */
    int c;

    while (1) {
        c = inkey(port);
        if (c < 0) {
            idle++;
            skipmt();                       /* 何も来ていない → 番を譲る */
            continue;
        }
        P(SEM_INPUT);
        seed = seed * 31 + idle;            /* 人が押す間隔は毎回違う */
        V(SEM_INPUT);
        do_key(port, c);
    }
}

void in0_task(void)
{
    input_loop(0);
}

void in1_task(void)
{
    input_loop(1);
}

/***************************************************************
 * ノイズ: 乱数の間隔 (2〜9 クロック) で，EN (3/4) か RST (1/4) に
 *         1 クロックだけのパルスを入れる
 *   間隔を clock_count で数えるので，速さを変えても 2 クロック以上あく
 *   (パルスが重なったり，続いて 1 本に見えたりしない)．
 ***************************************************************/
void noise_task(void)
{
    unsigned long x = 0;
    unsigned long mixed = 0;                /* 最後に混ぜた種 */
    unsigned long start = 0;                /* 前のノイズを入れたときの clock_count */
    unsigned long wait;
    int hit;                                /* 0: なし，1: EN，2: RST */

    while (1) {
        wait = 2 + rnd(&x) % 8;
        while (clock_count - start < wait)
            skipmt();

        hit = 0;
        P(SEM_INPUT);
        start = clock_count;
        if (seed != mixed) {                /* 人のキーの間隔を混ぜる．毎回混ぜると */
            mixed = seed;                   /* 乱数が短い繰り返しになるので，変わったときだけ */
            x ^= mixed;
        }
        if (noise_on && !paused) {
            if (rnd(&x) % 4 == 0) {
                glitch_rst = 1;
                hit = 2;
            } else {
                glitch_en = 1;
                hit = 1;
            }
        }
        V(SEM_INPUT);

        if (hit) {
            P(SEM_COM0_OUT);
            printf("[noise] glitch on %s\n", hit == 1 ? "EN" : "RST");
            fflush(stdout);
            V(SEM_COM0_OUT);
        }
    }
}

int main(void)
{
    init_com_streams();     /* fprintf(com1out, …) を使う前に */
    init_kernel();
    init_sem_count();       /* セマフォ 0・1 = 1，2〜7 = 0 (I9) */
    semaphore[SEM_INPUT].count = 1;     /* 排他に使うので 1 にする */
    fill_stacks();          /* d キーの使用量の表示用．set_task の前 */

    set_task(clock_task);   /* タスク 1 */
    set_task(ff_task0);     /* 2 */
    set_task(ff_task1);     /* 3 */
    set_task(ff_task2);     /* 4 */
    set_task(in0_task);     /* 5 */
    set_task(in1_task);     /* 6 */
    set_task(noise_task);   /* 7 */

    printf("user_kamii: 3-bit synchronous counter (waveform on port 1)\n");
    print_help();
    fflush(stdout);
    fprintf(com1out, "user_kamii: waveform  (| = 1, . = 0)\n");
    fflush(com1out);

    begin_sch();            /* ここからは戻らない */

    return 0;
}
