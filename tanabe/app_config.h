/***************************************************************
 * tanabe/app_config.h : アプリ共通定数・セマフォ割当・ロック階層定義
 *                       (Phase C 完全版)
 *
 *   共有ファイル (mtk_c.h 等) は変更せず、既存の定義
 *     NUMTASK      = 8  (6 タスク登録)
 *     NUMSEMAPHORE = 8  (UART 2 + ミューテックス 4 + イベント通知 2)
 *     STKSIZE      = 4096
 *   の範囲に収まる設計とする。
 ***************************************************************/
#ifndef TANABE_APP_CONFIG_H
#define TANABE_APP_CONFIG_H

#include "mtk_c.h"

/* =============================================================
 * UART ポート番号（outbyte の ch 引数に対応）
 * ============================================================= */
#define HAL_PORT_P1        0    /* USB0 / COM1 : P1 視点端末 */
#define HAL_PORT_P2        1    /* USB1 / COM2 : P2 視点端末 */
#define HAL_NUM_PORTS      2

/* =============================================================
 * セマフォ番号割当（mtk_c.h の NUMSEMAPHORE = 8 に完全収容）
 *
 * 【ロック階層ルール（厳守）】
 *   複数ロックを同時に保持する場合は必ず以下の昇順で取得し、
 *   逆順で解放する。UART 送信中は階層 1〜4 のロックを保持しない。
 *
 *   階層 1 : SEM_MTX_META    (初期値 1) - ゲーム状態・時間・ルールSW・ログ
 *   階層 2 : SEM_MTX_ACTORS  (初期値 1) - P1/P2/CPU1/CPU2 の状態
 *   階層 3 : SEM_MTX_BOMBS   (初期値 1) - ボム配列
 *   階層 4 : SEM_MTX_MAP     (初期値 1) - 13x9 マップ配列
 *   階層 5 : SEM_COM0_OUT    (初期値 1) - USB0 送信調停 (mtk_c.h 定義済)
 *            SEM_COM1_OUT    (初期値 1) - USB1 送信調停 (mtk_c.h 定義済)
 *
 *   イベント通知用 (SPSC リングバッファ・カウントセマフォ):
 *            SEM_EV_P1       (初期値 0) - P1 イベント到着数
 *            SEM_EV_P2       (初期値 0) - P2 イベント到着数
 * ============================================================= */
#define SEM_MTX_META       SEM_USER1_0   /* 2 */
#define SEM_MTX_ACTORS     SEM_USER1_1   /* 3 */
#define SEM_MTX_BOMBS      SEM_USER2_0   /* 4 */
#define SEM_MTX_MAP        SEM_USER2_1   /* 5 */
#define SEM_EV_P1          SEM_USER3_0   /* 6 */
#define SEM_EV_P2          SEM_USER3_1   /* 7 */

/* =============================================================
 * 物理入力ビット定義 (SPEC.md / HARDWARE.md 準拠)
 * ============================================================= */
/* 押しボタン PD0〜PD3 (HAL で正規化済み: 1 = 押下, 0 = 非押下) */
#define BTN_P1_MOVE        (1U << 0)     /* PD0 : P1 1歩前進エッジ */
#define BTN_P1_SKILL       (1U << 1)     /* PD1 : P1 スキルエッジ */
#define BTN_P2_MOVE        (1U << 2)     /* PD2 : P2 1歩前進エッジ */
#define BTN_P2_SKILL       (1U << 3)     /* PD3 : P2 スキルエッジ */

/* トグルスイッチ B0〜B7 (HARDWARE.md: 0xD00041 正論理 ON=1 / OFF=0) */
#define SW_P1_DIR_SHIFT    0
#define SW_P1_DIR_MASK     0x03U         /* B0, B1 : P1 方向ラッチ */
#define SW_P2_DIR_SHIFT    2
#define SW_P2_DIR_MASK     0x0CU         /* B2, B3 : P2 方向ラッチ */
#define SW_SKILL_MODE      (1U << 4)     /* B4 : 0=ボム / 1=シールド */
#define SW_CPU_ENABLE      (1U << 5)     /* B5 : 1=CPU 有効 / 0=無効 */
#define SW_MAP_PRESET      (1U << 6)     /* B6 : 障害物プリセット (0/1) */
#define SW_RESET_PAUSE     (1U << 7)     /* B7 : 1=ポーズ (PD0+PD2でリセット) */

/* 方向コード (B0:B1 / B2:B3 の 2bit 値) */
#define DIR_UP             0U            /* 00 = 上 */
#define DIR_DOWN           1U            /* 01 = 下 */
#define DIR_LEFT           2U            /* 10 = 左 */
#define DIR_RIGHT          3U            /* 11 = 右 */

/* =============================================================
 * ゲーム基本定数 (SPEC.md 準拠・実機軽量化版 13x9 フィールド)
 * ============================================================= */
#define MAP_W              13
#define MAP_H              9
#define MAX_ACTORS         4
#define MAX_BOMBS          8
#define EV_QUEUE_CAP       16U           /* 2 のべき乗 (リングバッファ深度 16) */

/* ゲーム状態 */
#define STATE_INIT         0U
#define STATE_PLAY         1U
#define STATE_PAUSE        2U
#define STATE_RESULT       3U

/* 勝敗コード */
#define WINNER_NONE        0U
#define WINNER_P1          1U
#define WINNER_P2          2U
#define WINNER_DRAW        3U

/* 終了理由コード */
#define END_REASON_NONE    0U
#define END_REASON_TIMEUP  1U
#define END_REASON_P1_KO   2U
#define END_REASON_P2_KO   3U
#define END_REASON_BOTH_KO 4U

/* アクター添字 */
#define ACTOR_P1           0
#define ACTOR_P2           1
#define ACTOR_CPU1         2
#define ACTOR_CPU2         3

/* 地形種別 */
#define TILE_FLOOR         0U
#define TILE_WALL_HARD     1U            /* 外周壁・固定柱 (破壊不可) */
#define TILE_WALL_SOFT     2U            /* 破壊可能壁 */

/* 陣地オーナー */
#define OWNER_NONE         0U
#define OWNER_P1           1U
#define OWNER_P2           2U
#define OWNER_CPU1         3U
#define OWNER_CPU2         4U

/* アイテム種別 */
#define ITEM_NONE          0U
#define ITEM_SCORE         1U            /* '$' : スコア +50 */
#define ITEM_HEAL          2U            /* 'H' : HP +1 (上限 5) */
#define ITEM_SHIELD        3U            /* 'S' : シールド付与 */

/* イベント種別 */
#define EVT_NONE           0U
#define EVT_MOVE           1U            /* arg = DIR_UP .. DIR_RIGHT */
#define EVT_SKILL          2U            /* arg = 0:ボム / 1:シールド */

/* ゲームバランス・ルール定数 (整数のみ) */
#define MATCH_DURATION_SEC    60U        /* 制限時間 60 秒 */
#define RNG_TICKS_PER_SEC     4U         /* 250ms 周期 = 4 tick/秒 */
#define MATCH_DURATION_TICKS  (MATCH_DURATION_SEC * RNG_TICKS_PER_SEC) /* 240 */
#define INITIAL_HP            3U
#define MAX_HP                5U
#define BOMB_FUSE_TICKS       8U         /* 8 tick * 250ms = 2.0 秒 */
#define BOMB_BLAST_RANGE      2          /* 十字 2 マス */
#define BOMB_CD_TICKS         4U         /* ボム CD = 1.0 秒 */
#define SHIELD_CD_TICKS       8U         /* シールド CD = 2.0 秒 */
#define CPU_BOMB_CD_TICKS     12U        /* CPU ボム CD = 3.0 秒 */
#define BLAST_FLASH_TICKS     2U         /* 爆発エフェクト表示 0.5 秒 */
#define MAX_ITEMS_ON_MAP      3U         /* マップ上アイテム上限 (13x9 用バランス) */
#define LOG_TEXT_LEN          24         /* 簡易戦況ログ最大長 (NULL含む) */

/* タスク周期・デバウンス定数 */
#define IO_POLL_MS         10UL          /* Task_IO ポーリング周期 (10ms) */
#define IO_DEBOUNCE_TICKS  2U            /* 連続一致 2 回 (20ms) で確定 */
#define CPU_PERIOD_MS      200UL         /* Task_CPU 周期 (200ms) */
#define RNG_PERIOD_MS      250UL         /* Task_RNG 周期 (250ms) */
#define DRAW_PERIOD_MS     80UL          /* Task_Draw 描画周期 (80ms ≒ 12.5fps) */

#endif /* TANABE_APP_CONFIG_H */
