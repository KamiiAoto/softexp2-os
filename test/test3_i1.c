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
 *   make test3_i1
 ***************************************************************/
#include <stdio.h>

#define SYSCALL_GETSTRING 1
#define SYSCALL_PUTSTRING 2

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

/* ポート ch へ文字列を全部出す (送信キューが空くまでリトライ) */
static void put_port(int ch, char *s)
{
    int n = 0;

    while (s[n] != '\0') {
        n++;
    }
    while (n > 0) {
        int done = syscall_io(SYSCALL_PUTSTRING, ch, s, n);
        s += done;
        n -= done;
    }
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
        if (c >= 0) {
            msg[3] = (c >= 0x20 && c < 0x7f) ? (char)c : '?';
            put_port(1, msg);
        }
    }
    return 0;
}
