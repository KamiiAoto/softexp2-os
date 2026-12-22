/***************************************************************
 * tanabe/hal.c : ハードウェア抽象化層 (HAL) 実装
 *
 *   ハードウェア仕様出典: HARDWARE.md (MC68VZ328 / 68000)
 *     - PUSHSW   = 0x00FFF419 (.b, 下位 4bit, 負論理: 押下=0 / 解放=1)
 *     - TOGGLESW = 0x00D00041 (.b, 8bit, 正論理: ON=1 / OFF=0)
 *     - LED0..3  = 0x00D00039, 3B, 3D, 3F (.b, PD4435 ASCII 0x20..0x7E)
 *     - LED4..7  = 0x00D00029, 2B, 2D, 2F (.b, PD4435 ASCII 0x20..0x7E)
 *     - TCMP1    = 0x00FFF604 (.w, 偶数アドレス, 16bit)
 *     - TCN1     = 0x00FFF608 (.w, 偶数アドレス, 16bit Read-Only, 0.1ms/tick)
 *
 *   68000 制約遵守:
 *     - ワード (.w) アクセスは必ず偶数アドレスに対して行う。
 *     - ユーザタスクから特権命令を実行しない。
 *
 *   UART 出力:
 *     outchr.s の outbyte(int ch, unsigned char c) を 1 文字ずつ呼ぶ。
 *     (mon_r2_230k+sc5v2.o の ch=1 複数バイト送信不具合を回避)
 ***************************************************************/
#include "tanabe/app_config.h"
#include "tanabe/hal.h"

#ifdef __GNUC__
#define HAL_NOINLINE __attribute__((noinline))
#else
#define HAL_NOINLINE
#endif

/* outchr.s で定義されている 1 文字送信ルーチン (I2 案 A: ポートが先) */
extern void outbyte(int ch, unsigned char c);

/* 物理レジスタアドレス定数 (HARDWARE.md 準拠) */
#define HAL_ADDR_PUSHSW    0x00FFF419UL
#define HAL_ADDR_TOGGLESW  0x00D00041UL
#define HAL_ADDR_TCMP1     0x00FFF604UL
#define HAL_ADDR_TCN1      0x00FFF608UL

/* -------------------------------------------------------------
 * メモリマップド I/O レジスタ定義 (すべて volatile・規定サイズ厳守)
 *   HAL_VIRTUAL_TEST 定義時のみ仮想テスト用レジスタへ差し替える。
 *   実機ビルド時はそのまま物理アドレスへ直接アクセスする。
 * ------------------------------------------------------------- */
#ifdef HAL_VIRTUAL_TEST
extern volatile unsigned char  vhal_reg_pushsw;
extern volatile unsigned char  vhal_reg_togglesw;
extern volatile unsigned short vhal_reg_tcmp1;
extern volatile unsigned short vhal_reg_tcn1;
extern volatile unsigned char  vhal_reg_led[8];

#define HAL_REG_PUSHSW     (vhal_reg_pushsw)
#define HAL_REG_TOGGLESW   (vhal_reg_togglesw)
#define HAL_REG_TCMP1      (vhal_reg_tcmp1)
#define HAL_REG_TCN1       (vhal_reg_tcn1)
#else
#define HAL_REG_PUSHSW     (*(volatile unsigned char  *)HAL_ADDR_PUSHSW)
#define HAL_REG_TOGGLESW   (*(volatile unsigned char  *)HAL_ADDR_TOGGLESW)
#define HAL_REG_TCMP1      (*(volatile unsigned short *)HAL_ADDR_TCMP1)
#define HAL_REG_TCN1       (*(volatile unsigned short *)HAL_ADDR_TCN1)
#endif

static const unsigned long hal_led_addr[8] = {
    0x00D00039UL, /* LED0 (右端) */
    0x00D0003BUL, /* LED1 */
    0x00D0003DUL, /* LED2 */
    0x00D0003FUL, /* LED3 */
    0x00D00029UL, /* LED4 */
    0x00D0002BUL, /* LED5 */
    0x00D0002DUL, /* LED6 */
    0x00D0002FUL  /* LED7 (左端) */
};

static const char hal_hex_digits[16] = "0123456789ABCDEF";

/* -------------------------------------------------------------
 * 物理 I/O 読取・ボード LED
 * ------------------------------------------------------------- */
unsigned char hal_read_pushsw_raw(void)
{
    return HAL_REG_PUSHSW;
}

unsigned char hal_read_pushsw(void)
{
    unsigned char raw = HAL_REG_PUSHSW;
    /* 下位 4bit が PD0〜PD3。押下時に 0 なので反転して押下 = 1 に正規化 */
    return (unsigned char)((~raw) & 0x0FU);
}

unsigned char hal_read_togglesw(void)
{
    /* HARDWARE.md 第 7 節: 0xD00041 (.b) 正論理 (ON=1 / OFF=0) */
    return HAL_REG_TOGGLESW;
}

void hal_led_putc(int idx, char c)
{
    unsigned char ch;

    if (idx < 0 || idx >= 8) {
        return;
    }
    ch = (unsigned char)c;
    /* HARDWARE.md 第 7 節: PD4435 は ASCII 0x20..0x7E を表示。範囲外は空白へ丸める */
    if (ch < 0x20U || ch > 0x7EU) {
        ch = (unsigned char)' ';
    }
#ifdef HAL_VIRTUAL_TEST
    (void)hal_led_addr;
    vhal_reg_led[idx] = ch;
#else
    *(volatile unsigned char *)hal_led_addr[idx] = ch;
#endif
}

/* -------------------------------------------------------------
 * UART 排他・軽量文字/数値出力
 * ------------------------------------------------------------- */
void hal_uart_lock(int port)
{
    if (port == HAL_PORT_P1) {
        P(SEM_COM0_OUT);
    } else if (port == HAL_PORT_P2) {
        P(SEM_COM1_OUT);
    }
}

void hal_uart_unlock(int port)
{
    if (port == HAL_PORT_P1) {
        V(SEM_COM0_OUT);
    } else if (port == HAL_PORT_P2) {
        V(SEM_COM1_OUT);
    }
}

HAL_NOINLINE void hal_uart_putc(int port, char c)
{
    if (port != HAL_PORT_P1 && port != HAL_PORT_P2) {
        return;
    }
    outbyte(port, (unsigned char)c);
}

HAL_NOINLINE void hal_uart_puts(int port, const char *s)
{
    if (s == 0) {
        return;
    }
    while (*s != '\0') {
        hal_uart_putc(port, *s);
        s++;
    }
}

HAL_NOINLINE void hal_uart_put_uint(int port, unsigned long val)
{
    char buf[12]; /* 32bit 最大 10 桁 + 余裕 (スタック 12B のみ) */
    int n = 0;

    if (val == 0UL) {
        hal_uart_putc(port, '0');
        return;
    }
    while (val > 0UL && n < 12) {
        buf[n++] = (char)('0' + (val % 10UL));
        val /= 10UL;
    }
    while (n > 0) {
        hal_uart_putc(port, buf[--n]);
    }
}

void hal_uart_put_int(int port, long val)
{
    unsigned long mag;

    if (val < 0L) {
        hal_uart_putc(port, '-');
        /* LONG_MIN オーバーフロー回避のため unsigned 経由で絶対値化 */
        mag = (unsigned long)(-(val + 1L)) + 1UL;
    } else {
        mag = (unsigned long)val;
    }
    hal_uart_put_uint(port, mag);
}

HAL_NOINLINE void hal_uart_put_uint_pad(int port, unsigned long val, int width, char pad)
{
    char buf[12];
    int n = 0;
    int i;

    if (val == 0UL) {
        buf[n++] = '0';
    } else {
        while (val > 0UL && n < 12) {
            buf[n++] = (char)('0' + (val % 10UL));
            val /= 10UL;
        }
    }
    for (i = n; i < width; i++) {
        hal_uart_putc(port, pad);
    }
    while (n > 0) {
        hal_uart_putc(port, buf[--n]);
    }
}

void hal_uart_put_hex8(int port, unsigned char val)
{
    hal_uart_putc(port, hal_hex_digits[(val >> 4) & 0x0FU]);
    hal_uart_putc(port, hal_hex_digits[val & 0x0FU]);
}

void hal_uart_put_hex16(int port, unsigned short val)
{
    hal_uart_put_hex8(port, (unsigned char)((val >> 8) & 0xFFU));
    hal_uart_put_hex8(port, (unsigned char)(val & 0xFFU));
}

void hal_uart_put_bin(int port, unsigned char val, int bits)
{
    int i;

    if (bits < 1) {
        return;
    }
    if (bits > 8) {
        bits = 8;
    }
    for (i = bits - 1; i >= 0; i--) {
        hal_uart_putc(port, ((val >> i) & 1U) ? '1' : '0');
    }
}

/* -------------------------------------------------------------
 * 端末エスケープシーケンス (VT100 / ANSI)
 * ------------------------------------------------------------- */
void hal_term_clear(int port)
{
    hal_uart_puts(port, "\x1b[2J\x1b[H");
}

HAL_NOINLINE void hal_term_move(int port, int row, int col)
{
    if (row < 1) {
        row = 1;
    }
    if (col < 1) {
        col = 1;
    }
    hal_uart_puts(port, "\x1b[");
    hal_uart_put_uint(port, (unsigned long)row);
    hal_uart_putc(port, ';');
    hal_uart_put_uint(port, (unsigned long)col);
    hal_uart_putc(port, 'H');
}

void hal_term_clear_eol(int port)
{
    hal_uart_puts(port, "\x1b[K");
}

HAL_NOINLINE void hal_term_reset_attr(int port)
{
    hal_uart_puts(port, "\x1b[0m");
}

HAL_NOINLINE void hal_term_color(int port, int fg, int bg, int bold)
{
    int first = 1;

    hal_uart_puts(port, "\x1b[");
    if (bold) {
        hal_uart_putc(port, '1');
        first = 0;
    }
    if (fg != HAL_COLOR_NONE) {
        if (!first) {
            hal_uart_putc(port, ';');
        }
        hal_uart_put_uint(port, (unsigned long)fg);
        first = 0;
    }
    if (bg != HAL_COLOR_NONE) {
        if (!first) {
            hal_uart_putc(port, ';');
        }
        hal_uart_put_uint(port, (unsigned long)bg);
        first = 0;
    }
    if (first) {
        hal_uart_putc(port, '0');
    }
    hal_uart_putc(port, 'm');
}

void hal_term_cursor(int port, int visible)
{
    if (visible) {
        hal_uart_puts(port, "\x1b[?25h");
    } else {
        hal_uart_puts(port, "\x1b[?25l");
    }
}

/* -------------------------------------------------------------
 * タイマ読取・協調スケジューリング補助
 * ------------------------------------------------------------- */
void hal_yield(void)
{
    skipmt();
}

unsigned short hal_read_tcn1(void)
{
    return HAL_REG_TCN1;
}

unsigned short hal_read_tcmp1(void)
{
    return HAL_REG_TCMP1;
}

unsigned long hal_tcn1_delta_01ms(unsigned short prev,
                                  unsigned short now,
                                  unsigned short period)
{
    if (now >= prev) {
        return (unsigned long)(now - prev);
    }
    if (period > prev) {
        return (unsigned long)(period - prev) + (unsigned long)now;
    }
    return (unsigned long)now;
}

static void hal_spin_slice(unsigned long loops)
{
    volatile unsigned long i;

    for (i = 0UL; i < loops; i++) {
    }
}

HAL_NOINLINE void hal_wait_ms(unsigned long ms)
{
    unsigned long remaining = ms;

    if (remaining == 0UL) {
        hal_yield();
        return;
    }

    /* 5ms ごとに hal_yield() を挟み、他タスクの応答性を保つ */
    while (remaining > 0UL) {
        unsigned long chunk = (remaining > 5UL) ? 5UL : remaining;
        hal_spin_slice(chunk * HAL_LOOPS_PER_MS);
        hal_yield();
        remaining -= chunk;
    }
}
