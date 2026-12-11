/***************************************************************
 * test3_ch.c : モニタの ch の番号と，実機のポートの対応を調べる
 *   12/11 の実機で，PUTSTRING を ch = 1 で呼んだ文字がポート 0 側
 *   (m68k-termUSB0) に出た．ch の番号の付け方を確かめるための試験．
 *   カーネルは使わない．trap #0 をこのファイルの中から直接呼ぶ．
 *
 *   準備: 端末を 2 つ (m68k-termUSB0 と m68k-termUSB1)．
 *         USB0 のほうで xm test3_ch.abs．
 *   出るもの:
 *     1) ch = 0〜3 のそれぞれで PUTSTRING を 1 回だけ呼び，"<ch=N>" を送る．
 *        → "<ch=N>" がどちらのウィンドウに出たかで，送信の対応が分かる．
 *        USB0 には "put ch=N: R chars" (モニタが受け取った文字数) も出る．
 *     2) そのあと ch = 0〜3 を順に GETSTRING で見続ける．
 *        どちらかのウィンドウでキーを押すと，USB0 に
 *        "got 'x' from ch=N" と出る．→ 受信の対応が分かる．
 *     3) どちらかのウィンドウで p を押すと，1) をもう一度やる．
 *   make test3_ch
 ***************************************************************/
#include <stdio.h>

#define SYSCALL_GETSTRING 1
#define SYSCALL_PUTSTRING 2
#define NUM_CH            4     /* 調べる ch の数 (0〜3) */

/* プログラム終了処理 */
void exit(int status)
{
    for (;;) {
    }
}

/* モニタのシステムコール (trap #0)．test3_i1.c と同じ． */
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

/* ch = 0〜3 へ "<ch=N>" を 1 回ずつ送る (リトライしない)． */
static void put_all(void)
{
    char tag[] = "\r\n<ch=?>\r\n";
    int  ch, r;

    for (ch = 0; ch < NUM_CH; ch++) {
        tag[6] = '0' + ch;
        r = syscall_io(SYSCALL_PUTSTRING, ch, tag, sizeof(tag) - 1);
        printf("put ch=%d: %d chars\n", ch, r);
    }
}

int main(void)
{
    char c;
    int  ch;

    printf("\ntest3_ch: which window shows <ch=N> ?\n");
    put_all();

    while (1) {
        for (ch = 0; ch < NUM_CH; ch++) {
            if (syscall_io(SYSCALL_GETSTRING, ch, &c, 1) == 1) {
                printf("got '%c' (0x%02x) from ch=%d\n",
                       (c >= 0x20 && c < 0x7f) ? c : '?', (unsigned char)c, ch);
                if (c == 'p') {
                    put_all();
                }
            }
        }
    }
    return 0;
}
