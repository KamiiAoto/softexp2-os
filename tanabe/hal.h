/***************************************************************
 * tanabe/hal.h : ハードウェア抽象化層 (HAL) インタフェース
 *
 *   ボード固有レジスタ・論理仕様の正は HARDWARE.md に準拠する。
 *   物理 I/O レジスタ (PUSHSW, TOGGLESW, PD4435 LED, TCN1/TCMP1),
 *   UART0/UART1 出力 (outbyte), エスケープシーケンス生成,
 *   協調スケジューリング (skipmt) をここに隔離する。
 *   上位ロジック層・タスク層から直接レジスタやアセンブラ関数を叩かない。
 ***************************************************************/
#ifndef TANABE_HAL_H
#define TANABE_HAL_H

/* 協調ウェイト 1ms あたりの基準ループ回数 (フォールバック用)
 * および TCN1 ポーリング間の極小スピン回数 (約 0.12ms ≒ 50 回) */
#ifndef HAL_LOOPS_PER_MS
#define HAL_LOOPS_PER_MS    1000UL
#endif
#ifndef HAL_IDLE_SLICE_LOOPS
#define HAL_IDLE_SLICE_LOOPS 50UL
#endif

/* ANSI 色定数 (0 を渡すと色指定を省略) */
#define HAL_COLOR_NONE      0
#define HAL_FG_BLACK        30
#define HAL_FG_RED          31
#define HAL_FG_GREEN        32
#define HAL_FG_YELLOW       33
#define HAL_FG_BLUE         34
#define HAL_FG_MAGENTA      35
#define HAL_FG_CYAN         36
#define HAL_FG_WHITE        37

#define HAL_BG_BLACK        40
#define HAL_BG_RED          41
#define HAL_BG_GREEN        42
#define HAL_BG_YELLOW       43
#define HAL_BG_BLUE         44
#define HAL_BG_MAGENTA      45
#define HAL_BG_CYAN         46
#define HAL_BG_WHITE        47

/* -------------------------------------------------------------
 * HAL 初期化 (begin_sch 前のスーパバイザモードで 1 回呼ぶ)
 *   MC68VZ328 の SCR.SO=1 (内蔵 I/O のスーパバイザ限定保護) 下でも
 *   ユーザタスクから安全に物理 I/O (PUSHSW/TOGGLESW/TCN1/LED) へ
 *   アクセスできるよう、TRAP #2 (ベクタ 34: 0x088) を登録する。
 * ------------------------------------------------------------- */
void hal_init(void);

/* -------------------------------------------------------------
 * 物理 I/O 読取・ボード LED (HARDWARE.md 第 7 節準拠)
 * ------------------------------------------------------------- */
/* 押しボタンレジスタ (0xFFF419, .b, 負論理: 押下=0/解放=1) の生値を返す */
unsigned char hal_read_pushsw_raw(void);

/* 押しボタン PD0〜PD3 を正論理 (押下=1/解放=0, 下位 4bit) に正規化して返す */
unsigned char hal_read_pushsw(void);

/* トグルスイッチ (0xD00041, .b, 正論理: ON=1/OFF=0) の 8bit (B0〜B7) を返す */
unsigned char hal_read_togglesw(void);

/* ボード搭載 8 桁 LED (PD4435, idx = 0..7, .b) に ASCII 文字 (0x20..0x7E) を出力 */
void hal_led_putc(int idx, char c);

/* -------------------------------------------------------------
 * UART 排他・軽量文字/数値出力 (outbyte 1文字送信ラップ)
 * ------------------------------------------------------------- */
/* UART 送信ロック (ロック階層 5: 共有データロックを全解放してから呼ぶ) */
void hal_uart_lock(int port);
void hal_uart_unlock(int port);

/* 1文字・文字列・整数出力 (snprintf 不使用・スタック軽量) */
void hal_uart_putc(int port, char c);
void hal_uart_puts(int port, const char *s);
void hal_uart_put_uint(int port, unsigned long val);
void hal_uart_put_int(int port, long val);
void hal_uart_put_uint_pad(int port, unsigned long val, int width, char pad);
void hal_uart_put_hex8(int port, unsigned char val);
void hal_uart_put_hex16(int port, unsigned short val);
void hal_uart_put_bin(int port, unsigned char val, int bits);

/* -------------------------------------------------------------
 * 端末エスケープシーケンス (VT100 / ANSI)
 * ------------------------------------------------------------- */
/* 全画面クリア + ホーム移動 (\x1b[2J\x1b[H) ※初期化・画面遷移時のみ使用 */
void hal_term_clear(int port);

/* カーソル移動 (\x1b[row;colH : 1-based) */
void hal_term_move(int port, int row, int col);

/* 行末までクリア (\x1b[K) */
void hal_term_clear_eol(int port);

/* 表示属性リセット (\x1b[0m) */
void hal_term_reset_attr(int port);

/* 文字色・背景色・太字設定 (fg/bg は HAL_COLOR_NONE なら省略) */
void hal_term_color(int port, int fg, int bg, int bold);

/* カーソル表示切替 (\x1b[?25h / \x1b[?25l) */
void hal_term_cursor(int port, int visible);

/* -------------------------------------------------------------
 * タイマ読取・協調スケジューリング補助
 * ------------------------------------------------------------- */
/* skipmt() で自タスクの持ち時間を他タスクへ譲る */
void hal_yield(void);

/* ハードウェアタイマ 1 カウンタ (TCN1: 0xFFF608, 0.1ms 単位) を読む */
unsigned short hal_read_tcn1(void);

/* ハードウェアタイマ 1 コンペア値 (TCMP1: 0xFFF604) を読む */
unsigned short hal_read_tcmp1(void);

/* 周期内の TCN1 差分 (0.1ms 単位) を計算する */
unsigned long hal_tcn1_delta_01ms(unsigned short prev,
                                  unsigned short now,
                                  unsigned short period);

/* CPU を占有せず hal_yield() を挟みながらおおよそ ms ミリ秒待つ */
void hal_wait_ms(unsigned long ms);

#endif /* TANABE_HAL_H */
