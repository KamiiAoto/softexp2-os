/***************************************************************
 * test3_i1.c : I1 2 ポート目 (UART2) に出入りできるか
 *   README の I1．GETSTRING/PUTSTRING に D1 = 1 を渡して，ポート 1 に
 *   出入りできるかを確かめる．
 *   inbyte/outbyte・csys68k.c の 2 ポート対応 (#1・#2) を待たずに
 *   試せるよう，trap #0 をこのファイルの中から直接呼ぶ．カーネルは使わない．
 *
 *   準備: 端末を 2 つ開き，片方で m68k-termUSB0，もう片方で m68k-termUSB1．
 *         どちらがポート 0 (COM1) かは，xm したときに分かる．
 *   期待:
 *     ポート 0 に "I1: port 0 ..." が出る (printf．今までどおり)．
 *     ポート 1 に "I1: hello from port 1" が出る         … 出力 OK
 *     ポート 1 の端末でキーを押すと，
 *       ポート 1 にその文字がエコーされ，
 *       ポート 0 に "port1 key: 'x' (0x78)" が出る       … 入力 OK
 *     ポート 0 の端末でキーを押すと，ポート 1 に "[0:x]" が出る．
 *
 *   切り分け用 (12/11 の実機で，ポート 1 の出力が遅れて出て，入力が来なかったため):
 *     起動時にポート 0 へ IMR (割込みマスクレジスタ) を表示する．
 *       bit 12 (UART2) が 1 なら，UART2 の割込みがマスクされている．
 *     ポート 1 へ送るたびに，モニタが受け取った文字数と，PUTSTRING を
 *       呼んだ回数をポート 0 へ表示する (受け取らなければ "stuck")．
 *     ポート 0 の端末で u を押すと，IMR の bit 12 を 0 にしてから，
 *       もう一度 hello を送る．
 *     起動時に UART1・UART2 の USTCNT (状態と設定) と UBAUD (通信速度) を表示する．
 *       SW1 テキスト付録 C: UBAUD 0x0038 = 230400 bps，0x0126 = 38400 bps．
 *     ポート 0 の端末で d を押すと，モニタを通さずに UTX2 へ直接 '!' を書く．
 *       USB1 に '!' が出れば，COM2 の配線と通信速度は合っている．
 *   make test3_i1
 ***************************************************************/
#include <stdio.h>

#define SYSCALL_GETSTRING 1
#define SYSCALL_PUTSTRING 2

/* 割込みマスクレジスタ (ソフトウェア実験Ⅰの os_defs.s と同じ番地)．
 * ビットが 1 の割込みはマスクされる．bit 2 = UART1，bit 12 = UART2 (テキスト p.50)． */
#define IMR        (*(volatile unsigned long *)0x00fff304)
#define IMR_UART2  (1UL << 12)

/* UART のレジスタ (SW1 テキスト付録 B.3.3・C.2.3.2)．UART2 は UART1 の 0x10 後ろ． */
#define USTCNT1    (*(volatile unsigned short *)0x00fff900)
#define UBAUD1     (*(volatile unsigned short *)0x00fff902)
#define USTCNT2    (*(volatile unsigned short *)0x00fff910)
#define UBAUD2     (*(volatile unsigned short *)0x00fff912)
#define UTX2       (*(volatile unsigned short *)0x00fff916)
#define UTX_EMPTY  0x8000      /* UTX の bit 15: 送信 FIFO が空 */
#define UTX_NOCTS  0x0800      /* UTX の bit 11: CTS を無視して送る */

#define PUT_GIVE_UP 1000000L   /* これだけ呼んでも受け取られなければあきらめる */

/* プログラム終了処理 */
void exit(int status)
{
    for (;;) {
    }
}

/* モニタのシステムコール (trap #0) を呼ぶ．
 *   D0 = 番号，D1 = ポート，D2 = バッファの番地，D3 = 文字数．
 *   戻り値 (D0) は，実際に読み書きできた文字数．待たずにすぐ返る． */
static int syscall_io(int no, int ch, char *p, int size)
{
    register int d0 __asm__("d0") = no;
    register int d1 __asm__("d1") = ch;
    register int d2 __asm__("d2") = (int)p;
    register int d3 __asm__("d3") = size;

    __asm__ volatile ("trap #0"
                      : "+d"(d0), "+d"(d1), "+d"(d2), "+d"(d3)
                      :
                      : "a0", "a1", "memory", "cc");
    return d0;
}

/* ポート ch へ文字列を全部出す (送信キューが空くまでリトライ)．
 * モニタが受け取った文字数と，PUTSTRING を呼んだ回数をポート 0 に表示する． */
static void put_port(int ch, char *s)
{
    int  n = 0, sent = 0;
    long tries = 0;

    while (s[n] != '\0') {
        n++;
    }
    while (sent < n && tries < PUT_GIVE_UP) {
        sent += syscall_io(SYSCALL_PUTSTRING, ch, s + sent, n - sent);
        tries++;
    }
    if (sent < n) {
        printf("  put to port %d: stuck (%d of %d chars)\n", ch, sent, n);
    } else {
        printf("  put to port %d: queued %d chars, %ld calls\n", ch, sent, tries);
    }
}

static void show_imr(void)
{
    unsigned long imr = IMR;

    printf("  IMR = 0x%08lx, UART2 (bit 12) = %s\n",
           imr, (imr & IMR_UART2) ? "1 (masked)" : "0 (enabled)");
}

/* UTX・URX は読むと中身が変わるので読まない．USTCNT・UBAUD だけ表示する． */
static void show_uart(void)
{
    printf("  UART1: USTCNT1 = 0x%04x, UBAUD1 = 0x%04x\n", USTCNT1, UBAUD1);
    printf("  UART2: USTCNT2 = 0x%04x, UBAUD2 = 0x%04x\n", USTCNT2, UBAUD2);
}

/* モニタを通さずに UTX2 へ 1 文字書く (送信 FIFO が空くまで待つ) */
static void put_utx2_direct(char c)
{
    while ((UTX2 & UTX_EMPTY) == 0) {
    }
    UTX2 = UTX_NOCTS | (unsigned char)c;
}

/* ポート ch から 1 文字．なければ -1 */
static int get_port(int ch)
{
    char c;

    if (syscall_io(SYSCALL_GETSTRING, ch, &c, 1) == 1) {
        return (unsigned char)c;
    }
    return -1;
}

int main(void)
{
    char msg[] = "[0:?]";
    int c;

    printf("I1: port 0 (printf). type keys on the port 1 terminal.\n");
    show_imr();
    show_uart();
    put_port(1, "\r\nI1: hello from port 1\r\n");

    while (1) {
        c = get_port(1);
        if (c >= 0) {
            char echo[2];
            echo[0] = (char)c;
            echo[1] = '\0';
            put_port(1, echo);
            printf("port1 key: '%c' (0x%02x)\n", (c >= 0x20 && c < 0x7f) ? c : '?', c);
        }

        c = get_port(0);
        if (c == 'u') {             /* UART2 の割込みのマスクを外して，送り直す */
            IMR &= ~IMR_UART2;
            printf("u: unmask UART2\n");
            show_imr();
            put_port(1, "\r\nI1: hello again from port 1\r\n");
        } else if (c == 'd') {      /* UTX2 へ直接書く */
            put_utx2_direct('!');
            printf("d: wrote '!' to UTX2 directly\n");
        } else if (c >= 0) {
            msg[3] = (c >= 0x20 && c < 0x7f) ? (char)c : '?';
            put_port(1, msg);
        }
    }
    return 0;
}
