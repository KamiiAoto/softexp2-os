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
#define HAL_ADDR_TRAP2_VEC 0x00000088UL  /* ベクタ 34 (TRAP #2: 34 * 4 = 0x88) */
#define HAL_ADDR_PUSHSW    0x00FFF419UL
#define HAL_ADDR_TOGGLESW  0x00D00041UL
#define HAL_ADDR_TCMP1     0x00FFF604UL
#define HAL_ADDR_TCN1      0x00FFF608UL

/* TRAP #2 スーパバイザ MMIO サービス番号 */
#define HAL_MMIO_OP_READ_B  0UL
#define HAL_MMIO_OP_READ_W  1UL
#define HAL_MMIO_OP_WRITE_B 2UL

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

/* -------------------------------------------------------------
 * スーパバイザモード MMIO ブリッジ (MC68VZ328 SCR.SO=1 対策)
 *
 *   MC68VZ328 では SCR.SO=1 のとき、ユーザモード (FC=0x01) から
 *   内蔵 I/O 空間 (0xFFF000..0xFFFFFF: PUSHSW=0xFFF419, TCN1=0xFFF608 等)
 *   へ直接アクセスするとバスエラー (BUSerror, fc:0x01) が発生する。
 *   すべての物理 MMIO 読書きを TRAP #2 (0x088) 経由でスーパバイザモード
 *   (S=1, FC=101) で実行することで、ユーザタスクからの安全な I/O を保証する。
 * ------------------------------------------------------------- */
#ifdef HAL_VIRTUAL_TEST
extern volatile unsigned char  vhal_reg_pushsw;
extern volatile unsigned char  vhal_reg_togglesw;
extern volatile unsigned short vhal_reg_tcmp1;
extern volatile unsigned short vhal_reg_tcn1;
extern volatile unsigned char  vhal_reg_led[8];

static int g_hal_trap2_installed = 0;

void hal_init(void)
{
    g_hal_trap2_installed = 1;
}

int hal_is_trap2_installed(void)
{
    return g_hal_trap2_installed;
}

static HAL_NOINLINE unsigned long hal_mmio_call(unsigned long op,
                                                unsigned long addr,
                                                unsigned long val)
{
    int i;
    if (!g_hal_trap2_installed) {
        /* 仮想環境でも hal_init() 未呼出しを即座に検知可能にする */
        return 0UL;
    }
    if (op == HAL_MMIO_OP_READ_B) {
        if (addr == HAL_ADDR_PUSHSW) {
            return (unsigned long)vhal_reg_pushsw;
        }
        if (addr == HAL_ADDR_TOGGLESW) {
            return (unsigned long)vhal_reg_togglesw;
        }
        return 0UL;
    }
    if (op == HAL_MMIO_OP_READ_W) {
        if (addr == HAL_ADDR_TCMP1) {
            return (unsigned long)vhal_reg_tcmp1;
        }
        if (addr == HAL_ADDR_TCN1) {
            return (unsigned long)vhal_reg_tcn1;
        }
        return 0UL;
    }
    if (op == HAL_MMIO_OP_WRITE_B) {
        for (i = 0; i < 8; i++) {
            if (addr == hal_led_addr[i]) {
                vhal_reg_led[i] = (unsigned char)(val & 0xFFUL);
#ifdef HAL_VIRTUAL_ON_LED_WRITE
                HAL_VIRTUAL_ON_LED_WRITE(i, (unsigned char)(val & 0xFFUL));
#endif
                break;
            }
        }
        return 0UL;
    }
    return 0UL;
}
#elif defined(__m68k__)
/* 実機 68000 用 TRAP #2 ハンドラ + 呼出しスタブ
 *   - 呼び出し規約 (m68k C ABI):
 *       4(%sp)=op, 8(%sp)=addr, 12(%sp)=val -> 戻り値 %d0
 *   - ハンドラは %a0 のみ SSP 上に退避・復元し、rte で元のモードへ復帰。
 *   - TRAP #2 実行中は S=1 となるため、hard_clock() の btst #5,68(%sp) とも完全整合。 */
extern void          hal_mmio_trap2_handler(void);
extern unsigned long hal_mmio_call_asm(unsigned long op,
                                       unsigned long addr,
                                       unsigned long val);

__asm__(
    ".text\n\t"
    ".even\n\t"
    "hal_mmio_trap2_handler:\n\t"
    "    move.l  %a0, -(%sp)\n\t"
    "    movea.l %d1, %a0\n\t"
    "    tst.l   %d0\n\t"
    "    bne.s   1f\n\t"
    "    moveq   #0, %d0\n\t"
    "    move.b  (%a0), %d0\n\t"
    "    bra.s   3f\n\t"
    "1:\n\t"
    "    cmpi.l  #1, %d0\n\t"
    "    bne.s   2f\n\t"
    "    moveq   #0, %d0\n\t"
    "    move.w  (%a0), %d0\n\t"
    "    bra.s   3f\n\t"
    "2:\n\t"
    "    cmpi.l  #2, %d0\n\t"
    "    bne.s   3f\n\t"
    "    move.b  %d2, (%a0)\n\t"
    "    moveq   #0, %d0\n\t"
    "3:\n\t"
    "    movea.l (%sp)+, %a0\n\t"
    "    rte\n\t"
    ".even\n\t"
    "hal_mmio_call_asm:\n\t"
    "    movem.l %d1-%d2, -(%sp)\n\t"
    "    move.l  12(%sp), %d0\n\t"
    "    move.l  16(%sp), %d1\n\t"
    "    move.l  20(%sp), %d2\n\t"
    "    trap    #2\n\t"
    "    movem.l (%sp)+, %d1-%d2\n\t"
    "    rts\n\t"
);

void hal_init(void)
{
    volatile unsigned long vec_addr = HAL_ADDR_TRAP2_VEC;
    *(void (* volatile *)(void))vec_addr = hal_mmio_trap2_handler;
}

static HAL_NOINLINE unsigned long hal_mmio_call(unsigned long op,
                                                unsigned long addr,
                                                unsigned long val)
{
    return hal_mmio_call_asm(op, addr, val);
}
#else
/* 非 m68k ホスト構文チェック専用フォールバック */
void hal_init(void)
{
}

static HAL_NOINLINE unsigned long hal_mmio_call(unsigned long op,
                                                unsigned long addr,
                                                unsigned long val)
{
    if (op == HAL_MMIO_OP_READ_B) {
        return (unsigned long)(*(volatile unsigned char *)addr);
    }
    if (op == HAL_MMIO_OP_READ_W) {
        return (unsigned long)(*(volatile unsigned short *)addr);
    }
    if (op == HAL_MMIO_OP_WRITE_B) {
        *(volatile unsigned char *)addr = (unsigned char)(val & 0xFFUL);
    }
    return 0UL;
}
#endif

static const char hal_hex_digits[16] = "0123456789ABCDEF";

/* -------------------------------------------------------------
 * 物理 I/O 読取・ボード LED (すべて TRAP #2 スーパバイザ経由)
 * ------------------------------------------------------------- */
unsigned char hal_read_pushsw_raw(void)
{
    return (unsigned char)(hal_mmio_call(HAL_MMIO_OP_READ_B, HAL_ADDR_PUSHSW, 0UL) & 0xFFUL);
}

unsigned char hal_read_pushsw(void)
{
    unsigned char raw = hal_read_pushsw_raw();
    /* 下位 4bit が PD0〜PD3。押下時に 0 なので反転して押下 = 1 に正規化 */
    return (unsigned char)((~raw) & 0x0FU);
}

unsigned char hal_read_togglesw(void)
{
    /* HARDWARE.md 第 7 節: 0xD00041 (.b) 正論理 (ON=1 / OFF=0) */
    return (unsigned char)(hal_mmio_call(HAL_MMIO_OP_READ_B, HAL_ADDR_TOGGLESW, 0UL) & 0xFFUL);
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
    (void)hal_mmio_call(HAL_MMIO_OP_WRITE_B, hal_led_addr[idx], (unsigned long)ch);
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

/* 32bit 除算 (__udivsi3 / __umodsi3) を回避する 10 進変換ヘルパ */
static int hal_u32_to_dec(unsigned long val, char *out_buf)
{
    static const unsigned long pow10[9] = {
        1000000000UL, 100000000UL, 10000000UL, 1000000UL,
        100000UL,     10000UL,     1000UL,     100UL,     10UL
    };
    int n = 0;
    int started = 0;
    int i;

    for (i = 0; i < 9; i++) {
        unsigned long p = pow10[i];
        int digit = 0;
        while (val >= p) {
            val -= p;
            digit++;
        }
        if (digit > 0 || started) {
            out_buf[n++] = (char)('0' + digit);
            started = 1;
        }
    }
    out_buf[n++] = (char)('0' + (int)val);
    return n;
}

HAL_NOINLINE void hal_uart_put_uint(int port, unsigned long val)
{
    char buf[12]; /* 32bit 最大 10 桁 + 余裕 (スタック 12B のみ) */
    int n;
    int i;

    n = hal_u32_to_dec(val, buf);
    for (i = 0; i < n; i++) {
        hal_uart_putc(port, buf[i]);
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
    int n;
    int i;

    n = hal_u32_to_dec(val, buf);
    for (i = n; i < width; i++) {
        hal_uart_putc(port, pad);
    }
    for (i = 0; i < n; i++) {
        hal_uart_putc(port, buf[i]);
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

/* 0..99 の 2 桁整数を 32bit 除算 (__udivsi3/__umodsi3) なしで高速出力 */
static void hal_uart_put_u2_fast(int port, int val)
{
    int tens = 0;

    if (val < 0) {
        val = 0;
    }
    if (val >= 100) {
        hal_uart_put_uint(port, (unsigned long)val);
        return;
    }
    while (val >= 10) {
        val -= 10;
        tens++;
    }
    if (tens > 0) {
        hal_uart_putc(port, (char)('0' + tens));
    }
    hal_uart_putc(port, (char)('0' + val));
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
    hal_uart_put_u2_fast(port, row);
    hal_uart_putc(port, ';');
    hal_uart_put_u2_fast(port, col);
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
        hal_uart_put_u2_fast(port, fg);
        first = 0;
    }
    if (bg != HAL_COLOR_NONE) {
        if (!first) {
            hal_uart_putc(port, ';');
        }
        hal_uart_put_u2_fast(port, bg);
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
    return (unsigned short)(hal_mmio_call(HAL_MMIO_OP_READ_W, HAL_ADDR_TCN1, 0UL) & 0xFFFFUL);
}

unsigned short hal_read_tcmp1(void)
{
    return (unsigned short)(hal_mmio_call(HAL_MMIO_OP_READ_W, HAL_ADDR_TCMP1, 0UL) & 0xFFFFUL);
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
    unsigned long target_01ms;
    unsigned long elapsed_01ms = 0UL;
    unsigned short period;
    unsigned short prev;
    unsigned long guard = 0UL;
    unsigned long max_guard;

    if (ms == 0UL) {
        hal_yield();
        return;
    }

    /* HARDWARE.md 第 5 節: TCN1 は 0.1ms/tick (TCMP1=10000 で 1.0s 周期)。
     * ビジースピンで CPU を占有せず、極小ポーズ + skipmt() で実時間待機する。 */
    target_01ms = ms * 10UL;
    period      = hal_read_tcmp1();
    if (period == 0U) {
        period = 10000U;
    }
    prev      = hal_read_tcn1();
#ifdef HAL_VIRTUAL_TEST
    /* 仮想テスト時はタイマ未進行でも決まった切替回数で戻るように上限を抑える */
    max_guard = (ms + 4UL) / 5UL;
    if (max_guard < 1UL) {
        max_guard = 1UL;
    }
#else
    max_guard = ms * 40UL + 32UL;
#endif

    while (elapsed_01ms < target_01ms && guard < max_guard) {
        unsigned short now;
        hal_spin_slice(HAL_IDLE_SLICE_LOOPS);
        hal_yield();
        now = hal_read_tcn1();
        elapsed_01ms += hal_tcn1_delta_01ms(prev, now, period);
        prev = now;
        guard++;
    }
}
