/***************************************************************
 * test3_fd.c : fd → ポートの対応 (#2 csys68k.c) を実機で短時間に確かめる
 *   inbyte/outbyte (#1) と csys68k.c (#2) を統合した版の確認用．
 *   カーネルは使わない (init_kernel を呼ばない)．
 *
 *   確かめること (docs/テーマ3_インタフェース.md「統合版の実機確認」):
 *     w: write(1)・write(2)・write(3)・write(4)・fprintf(com0out/com1out)
 *        で，ラベルつきの文字列を出す．ラベルに「どのポートに出るはずか」
 *        を書いてあるので，どの端末に出たかを見れば対応が分かる．
 *     r: read(0) で 1 行読む (エコーはポート 0)．
 *     k: read(4) で 1 行読む (エコーはポート 1)．ポート 0 の q で中止．
 *     e: fd 5 で read/write → -1，errno = EBADF (9) になるか．
 *     f: fcntl(fd, F_GETFL) の値．
 *     s: scanf で数と語を読む (stdin = fd 0 → ポート 0．テキスト 3.1.4)．
 *     t: fscanf(com1in, …) で数と語を読む (fd 4 → ポート 1)．読んだ値を
 *        fprintf(com1out, …) でポート 1 にも返す．ポート 1 で打つまで返らない．
 *
 *   今のボードでは，ポート 1 (UART2) の出力が COM1 側の端末に先頭 1 文字
 *   欠けて出ることがある (12/16)．そのため，
 *     - 各ラベルの前にダミーの "\n" を置く (欠けても本体は残る)．
 *     - ラベルに出口 (port0/port1) を書く．"[...->port1]" が COM1 の端末に
 *       出たら，fd の対応は正しく，ボード側で COM1 に回っている．
 *   準備: 端末を 2 つ (m68k-termUSB0 と m68k-termUSB1)．
 *   make test3_fd
 ***************************************************************/
#include <stdio.h>
#include <errno.h>
#include <fcntl.h>

extern int read(int fd, char *buf, int nbytes);
extern int write(int fd, char *buf, int nbytes);
extern int fcntl(int fd, int cmd, ...);
extern int inkey(int ch);               /* I3：入力なしなら -1 */
extern int init_com_streams(void);
extern FILE *com0in, *com0out, *com1in, *com1out;

#define LINE_MAX 32

/* プログラム終了処理 */
void exit(int status)
{
    for (;;) {
    }
}

static int slen(const char *s)
{
    int n = 0;

    while (s[n] != '\0') {
        n++;
    }
    return n;
}

/* fd へ文字列 s を write し，戻り値をポート 0 へ表示する */
static void write_label(int fd, char *s, const char *expect)
{
    int r;

    printf("  write(%d) -> expect %s : ", fd, expect);
    fflush(stdout);
    r = write(fd, s, slen(s));
    printf("  (ret %d)\n", r);
    fflush(stdout);
}

static void test_write(void)
{
    printf("\n== w: labels. check which terminal shows each one ==\n");
    fflush(stdout);

    write_label(1, "\n[W1 fd1->port0]\n", "port0");
    write_label(2, "\n[W2 fd2->port0]\n", "port0");
    write_label(3, "\n[W3 fd3->port0]\n", "port0");
    write_label(4, "\n[W4 fd4->port1]\n", "port1");

    if (com0out == NULL || com1out == NULL) {
        printf("  com0out/com1out is NULL: init_com_streams failed, skip fprintf\n");
        fflush(stdout);
        return;
    }

    printf("  fprintf(com0out) -> expect port0 : ");
    fflush(stdout);
    fprintf(com0out, "\n[F0 com0out(fd3)->port0]\n");
    fflush(com0out);
    printf("\n");

    printf("  fprintf(com1out) -> expect port1 : ");
    fflush(stdout);
    fprintf(com1out, "\n[F1 com1out(fd4)->port1]\n");
    fflush(com1out);
    printf("\n");

    printf("  port0 should show: W1 W2 W3 F0\n");
    printf("  port1 should show: W4 F1  (now may appear on COM1, 1st char lost)\n");
    fflush(stdout);
}

static void show_line(int fd, char *buf, int n)
{
    int i;

    printf("  read(%d) returned %d:", fd, n);
    for (i = 0; i < n; i++) {
        printf(" %02x", (unsigned char)buf[i]);
    }
    printf("  \"");
    for (i = 0; i < n; i++) {
        if (buf[i] >= 0x20 && buf[i] < 0x7f) {
            printf("%c", buf[i]);
        }
    }
    printf("\"\n");
    fflush(stdout);
}

static void test_read0(void)
{
    char buf[LINE_MAX];
    int n;

    printf("\n== r: read(0). type a line on the port0 terminal + Enter ==\n");
    fflush(stdout);
    n = read(0, buf, LINE_MAX);
    show_line(0, buf, n);
}

/* read(4) はポート 1 に入力が来るまで返らない．ポート 1 の入力が
 * 来ないボードでも止まらないよう，最初の 1 文字だけ inkey で待ち，
 * ポート 0 の q で中止できるようにする．最初の 1 文字のエコーはここで出し，
 * 残りは read(4) が読む (エコーも read(4) がポート 1 へ出す)． */
static void test_read4(void)
{
    char buf[LINE_MAX];
    int c, n;

    printf("\n== k: read(4). type a line on the port1 terminal + Enter (q on port0 = cancel) ==\n");
    fflush(stdout);

    while (1) {
        c = inkey(1);
        if (c >= 0) {
            break;
        }
        if (inkey(0) == 'q') {
            printf("  canceled: no input from port1\n");
            fflush(stdout);
            return;
        }
    }

    if (c == '\r' || c == '\n') {
        write(4, "\n", 1);
        buf[0] = '\n';
        n = 1;
    } else {
        buf[0] = (char)c;
        write(4, buf, 1);
        n = 1 + read(4, buf + 1, LINE_MAX - 1);
    }
    printf("  first char 0x%02x came by inkey(1), rest by read(4)\n", c);
    show_line(4, buf, n);
}

static void test_ebadf(void)
{
    char c = 'X';
    int r;

    printf("\n== e: bad fd 5 ==\n");
    errno = 0;
    r = write(5, &c, 1);
    printf("  write(5) = %d, errno = %d (%s)\n", r, errno, errno == EBADF ? "EBADF ok" : "NG");
    errno = 0;
    r = read(5, &c, 1);
    printf("  read(5)  = %d, errno = %d (%s)\n", r, errno, errno == EBADF ? "EBADF ok" : "NG");
    errno = 0;
    r = write(0, &c, 1);
    printf("  write(0) = %d, errno = %d (fd 0 is read only)\n", r, errno);
    fflush(stdout);
}

static void test_fcntl(void)
{
    int fd;

    printf("\n== f: fcntl(fd, F_GETFL) (O_RDWR = %d) ==\n", O_RDWR);
    for (fd = 0; fd <= 4; fd++) {
        printf("  fd %d: %d\n", fd, fcntl(fd, F_GETFL));
    }
    fflush(stdout);
}

/* 行の残り (改行まで) を捨てる．数でない入力で scanf が止まったとき，
 * 残った文字が次の s・t に持ち越されないようにする． */
static void drop_line(FILE *fp)
{
    int c;

    do {
        c = fgetc(fp);
    } while (c != '\n' && c != EOF);
}

/* s: scanf (stdin → read(0) → ポート 0) */
static void test_scanf(void)
{
    int num = 0, r;
    char word[LINE_MAX] = "";

    printf("\n== s: scanf(\"%%d %%s\"). type e.g. \"12 abc\" on the port0 terminal + Enter ==\n");
    fflush(stdout);
    r = scanf("%d %31s", &num, word);
    drop_line(stdin);
    printf("  scanf returned %d: num=%d word=\"%s\"  (expect 2, 12, abc)\n", r, num, word);
    fflush(stdout);
}

/* t: fscanf(com1in) (fd 4 → read(4) → ポート 1)．結果はポート 0 と 1 の両方に出す． */
static void test_fscanf1(void)
{
    int num = 0, r;
    char word[LINE_MAX] = "";

    printf("\n== t: fscanf(com1in, \"%%d %%s\"). type e.g. \"34 xyz\" on the port1 terminal + Enter ==\n");
    printf("  (waits until port1 gets a line; no cancel)\n");
    fflush(stdout);
    fprintf(com1out, "\ntype \"34 xyz\" + Enter here (port1): ");
    fflush(com1out);
    r = fscanf(com1in, "%d %31s", &num, word);
    drop_line(com1in);
    printf("  fscanf(com1in) returned %d: num=%d word=\"%s\"  (expect 2, 34, xyz)\n", r, num, word);
    fflush(stdout);
    fprintf(com1out, "[S1 got %d \"%s\" ->port1]\n", num, word);
    fflush(com1out);
}

static void menu(void)
{
    printf("\ntest3_fd: w=write labels  r=read(0)  k=read(4)  e=EBADF  f=fcntl  s=scanf  t=fscanf(com1in)\n");
    fflush(stdout);
}

int main(void)
{
    int r, c;

    r = init_com_streams();
    printf("\ntest3_fd: init_com_streams() = %d (0 = ok)\n", r);
    printf("  com0in=%p com0out=%p com1in=%p com1out=%p\n",
           (void *)com0in, (void *)com0out, (void *)com1in, (void *)com1out);
    fflush(stdout);
    test_write();
    menu();

    while (1) {
        c = inkey(0);
        if (c < 0) {
            continue;
        }
        switch (c) {
        case 'w': test_write(); break;
        case 'r': test_read0(); break;
        case 'k': test_read4(); break;
        case 'e': test_ebadf(); break;
        case 'f': test_fcntl(); break;
        case 's': test_scanf(); break;
        case 't': test_fscanf1(); break;
        default: break;
        }
        menu();
    }
    return 0;
}
