/***************************************************************
 * tanabe/renderer.h : 2 端末独立差分描画エンジン (Phase C 完全版)
 *
 *   - すべてのスナップショット・prev_frame[2] は static (BSS) に配置。
 *   - 毎フレーム、1->2->3->4 昇順ロック取得 -> memcpy -> 全ロック解放
 *     の後にのみ UART 送信を行う (共有ロック保持中の UART 送信は厳禁)。
 *   - \x1b[2J は初回起動時・リセット時・RESULT 画面遷移時のみ使用。
 *     通常フレームは \x1b[y;xH による差分更新のみ行う。
 ***************************************************************/
#ifndef TANABE_RENDERER_H
#define TANABE_RENDERER_H

/* 描画状態の初期化 (begin_sch 前に呼ぶ) */
void rnd_init(void);

/* 1 フレーム分のスナップショット取得・差分計算・USB0/USB1 出力を実行 */
void rnd_render_frame(void);

#endif /* TANABE_RENDERER_H */
