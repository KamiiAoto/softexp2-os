/***************************************************************
 * tanabe/game_state.h : 共有ゲーム状態・排他操作インタフェース (Phase C 完全版)
 *
 *   すべての共有構造体 (game_meta, actors[4], bombs[MAX_BOMBS],
 *   map_grid[15][21]) は game_state.c 内の static (BSS) に配置する。
 *
 *   ロック階層厳守 (昇順取得・逆順解放):
 *     1: SEM_MTX_META
 *     2: SEM_MTX_ACTORS
 *     3: SEM_MTX_BOMBS
 *     4: SEM_MTX_MAP
 *     5: SEM_COM0_OUT / SEM_COM1_OUT (Task_Draw が 1..4 全解放後に使用)
 ***************************************************************/
#ifndef TANABE_GAME_STATE_H
#define TANABE_GAME_STATE_H

#include "tanabe/app_config.h"

/* 1 マスの状態 (4 バイト、68000 偶数整列) */
typedef struct {
    unsigned char terrain;  /* TILE_FLOOR / TILE_WALL_HARD / TILE_WALL_SOFT */
    unsigned char owner;    /* OWNER_NONE / OWNER_P1 / OWNER_P2 / OWNER_CPU1..2 */
    unsigned char item;     /* ITEM_NONE / ITEM_SCORE / ITEM_HEAL / ITEM_SHIELD */
    unsigned char blast;    /* 爆発エフェクト残り tick (0=なし) */
} MAP_CELL;

/* アクター状態 (12 バイト、68000 偶数整列) */
typedef struct {
    unsigned char  active;     /* 1=有効 / 0=無効 */
    unsigned char  x;          /* 0 .. MAP_W - 1 */
    unsigned char  y;          /* 0 .. MAP_H - 1 */
    unsigned char  facing;     /* DIR_UP .. DIR_RIGHT */
    unsigned char  hp;         /* 体力 (初期 3, 最大 5) */
    unsigned char  shield;     /* 1=シールド展開中 (爆発ダメージ 1 回無効) */
    unsigned short cooldown;   /* スキルクールダウン残り tick (250ms/tick) */
    unsigned short territory;  /* 保有陣地セル数 */
    unsigned short score;      /* スコア */
} ACTOR_STATE;

/* ボム状態 (8 バイト、68000 偶数整列) */
typedef struct {
    unsigned char  active;     /* 1=設置中 / 0=空き */
    unsigned char  x;          /* 設置 X 座標 */
    unsigned char  y;          /* 設置 Y 座標 */
    unsigned char  owner;      /* 設置者アクター添字 (ACTOR_P1 .. ACTOR_CPU2) */
    unsigned short ticks_left; /* 爆発まで残り tick (初期 8 = 2.0 秒) */
    unsigned short pad_align;
} BOMB_STATE;

/* メタ状態 (68000 偶数整列) */
typedef struct {
    unsigned char  state;        /* STATE_INIT / PLAY / PAUSE / RESULT */
    unsigned char  map_preset;   /* B6 の初期プリセット (0 or 1) */
    unsigned char  sw_snapshot;  /* 最新トグルSW B0..B7 */
    unsigned char  btn_snapshot; /* デバウンス後ボタン PD0..PD3 */
    unsigned char  cpu_enabled;  /* B5 の最新反映状態 (0 or 1) */
    unsigned char  winner;       /* WINNER_NONE / P1 / P2 / DRAW */
    unsigned char  end_reason;   /* END_REASON_* */
    unsigned char  reset_gen;    /* リセット世代番号 (Task_Draw 画面遷移検知用) */
    unsigned short time_ticks;   /* 残り時間 (250ms 単位, 初期 240 = 60 秒) */
    unsigned short log_seq;      /* 戦況ログ更新カウンタ */
    unsigned long  io_ticks;     /* Task_IO 実行回数 */
    unsigned long  draw_frames;  /* Task_Draw 実行回数 */
    char           log[LOG_TEXT_LEN]; /* 最新戦況ログ (24B, 偶数長) */
} GAME_META;

/* Task_Draw 用スナップショット (必ず static/BSS に確保して渡すこと) */
typedef struct {
    GAME_META     meta;
    ACTOR_STATE   actors[MAX_ACTORS];
    BOMB_STATE    bombs[MAX_BOMBS];
    MAP_CELL      map[MAP_H][MAP_W];
    unsigned long p1_drops;
    unsigned long p2_drops;
} DRAW_SNAPSHOT;

/* 起動時初期化 (begin_sch 前に呼ぶ、ロック不要) */
void gs_init_world(unsigned char map_preset, unsigned char cpu_enable);

/* 試合リセット (STATE_INIT -> STATE_PLAY, 残留イベント無効化)
 *   ロック順: META(1) -> ACTORS(2) -> BOMBS(3) -> MAP(4) -> 逆順解放 */
void gs_reset_world(unsigned char map_preset, unsigned char cpu_enable);

/* Task_IO からのルールSW (B7 ポーズ / B5 CPU 有効) と入力状態同期
 *   戻り値: 同期後の現在ゲーム状態 (STATE_*) */
unsigned char gs_sync_io_state(unsigned char sw, unsigned char btn);

/* プレイヤーの 1 歩移動・アイテム取得・陣地塗替えを不可分に実行
 *   ロック順: META(1) -> ACTORS(2) -> MAP(4) -> 逆順解放 */
int gs_try_move_actor(int actor_id, unsigned char dir);
int gs_try_move_actor_gen(int actor_id, unsigned char dir, unsigned char ev_gen);

/* プレイヤーのスキル発動 (現在 B4 を参照: 0=ボム設置 / 1=シールド展開)
 *   B4=0 ロック順: META(1) -> ACTORS(2) -> BOMBS(3) -> MAP(4) -> 逆順解放
 *   B4=1 ロック順: META(1) -> ACTORS(2) -> 逆順解放 */
int gs_use_skill(int actor_id);
int gs_use_skill_gen(int actor_id, unsigned char ev_gen);

/* Task_RNG の 250ms 周期処理 (PRNG アイテム湧き・ボム爆発・制限時間・勝敗判定)
 *   爆発/アイテム: ACTORS(2) -> BOMBS(3) -> MAP(4) -> 逆順解放
 *   時間/終了判定: META(1) -> ACTORS(2) -> 逆順解放 */
void gs_rng_tick(void);

/* Task_CPU の 200ms 周期自律行動 (回避・ボム設置・アイテム/敵接近)
 *   ロック順: ACTORS(2) -> BOMBS(3) -> MAP(4) -> 逆順解放 */
void gs_cpu_tick(void);

/* Task_Draw 用スナップショット取得
 *   ロック順: META(1) -> ACTORS(2) -> BOMBS(3) -> MAP(4) -> 逆順解放 */
void gs_take_draw_snapshot(DRAW_SNAPSHOT *out_snap);

#endif /* TANABE_GAME_STATE_H */
