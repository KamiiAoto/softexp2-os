#include <stdio.h>
#include <errno.h>
#include <stdarg.h>
#include <fcntl.h>

extern char inbyte(int port);
extern void outbyte(int port, unsigned char c);


/* 各通信ポートの入出力ストリーム */
FILE *com0in;
FILE *com0out;
FILE *com1in;
FILE *com1out;


/* 入力用fdからポート番号への変換 */
static int read_port(int fd)
{
    switch (fd) {
    case 0:
    case 3:
        return 0;

    case 4:
        return 1;

    default:
        errno = EBADF;
        return -1;
    }
}


/* 出力用fdからポート番号への変換 */
static int write_port(int fd)
{
    switch (fd) {
    case 1:
    case 2:
    case 3:
        return 0;

    case 4:
        return 1;

    default:
        errno = EBADF;
        return -1;
    }
}


/* 指定したポートからの文字入力 */
int read(int fd, char *buf, int nbytes)
{
    int port;
    int i = 0;
    unsigned char c;

    port = read_port(fd);

    if (port < 0) {
        return -1;
    }

    while (i < nbytes) {

        c = (unsigned char)inbyte(port);

        /* 改行処理 */
        if (c == '\r' || c == '\n') {
            outbyte(port, '\r');
            outbyte(port, '\n');

            buf[i++] = '\n';
            return i;
        }

        /* バックスペース処理 */
        if (c == '\x7f') {

            if (i > 0) {
                outbyte(port, '\x08');
                outbyte(port, ' ');
                outbyte(port, '\x08');

                i--;
            }

            continue;
        }

        /* 通常の文字入力とエコーバック */
        outbyte(port, c);
        buf[i++] = c;
    }

    return i;
}


/* 指定したポートへの文字出力 */
int write(int fd, char *buf, int nbytes)
{
    int port;
    int i;

    port = write_port(fd);

    if (port < 0) {
        return -1;
    }

    for (i = 0; i < nbytes; i++) {

        /* LFをCRLFに変換 */
        if (buf[i] == '\n') {
            outbyte(port, '\r');
        }

        outbyte(port, (unsigned char)buf[i]);
    }

    return nbytes;
}


/* ファイルディスクリプタの属性取得 */
int fcntl(int fd, int cmd, ...)
{
    (void)fd;

    if (cmd == F_GETFL) {
        return O_RDWR;
    }

    return 0;
}


/* 各ポートへのストリームの割り当て */
int init_com_streams(void)
{
    com0in  = fdopen(3, "r");
    com0out = fdopen(3, "w");

    com1in  = fdopen(4, "r");
    com1out = fdopen(4, "w");

    if (com0in == NULL ||
        com0out == NULL ||
        com1in == NULL ||
        com1out == NULL) {

        return -1;
    }

    return 0;
}
