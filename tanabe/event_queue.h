/***************************************************************
 * tanabe/event_queue.h : プレイヤー別イベントキュー (ev_queue_p1 / p2)
 *
 *   mtk_c.h の NUMSEMAPHORE = 8 を変更せずに収容するため、
 *   単一生産者 (Task_IO)・単一消費者 (Task_P1 / Task_P2) の
 *   SPSC ロックフリーリングバッファ + カウントセマフォ (SEM_EV_P1 / P2)
 *   で構成する。
 *
 *   - enqueue : 満杯時にブロックせず即座に破棄し drop_count を加算
 *   - dequeue : カウントセマフォ P() でイベント駆動待機
 *   - リセット時: 世代番号 (gen) を進めることで、セマフォ計数を壊さずに
 *                 残留イベントを安全に無効化・廃棄できる
 ***************************************************************/
#ifndef TANABE_EVENT_QUEUE_H
#define TANABE_EVENT_QUEUE_H

#include "tanabe/app_config.h"

/* 68000 偶数アドレス整列 (4 バイト固定) */
typedef struct {
    unsigned char type;     /* EVT_MOVE / EVT_SKILL */
    unsigned char arg;      /* 方向コード (DIR_*) 等 */
    unsigned char gen;      /* 投入時のリセット世代番号 */
    unsigned char seq;      /* 投入連番下位 8bit (デバッグ用) */
} GAME_EVENT;

typedef struct {
    GAME_EVENT             buf[EV_QUEUE_CAP];
    volatile unsigned int  head;        /* 生産者 (Task_IO) のみ更新 */
    volatile unsigned int  tail;        /* 消費者 (Task_P1/P2) のみ更新 */
    volatile unsigned long drop_count;  /* 満杯破棄カウンタ (Task_IO のみ更新) */
    int                    sem_items;   /* カウントセマフォ ID */
    unsigned char          next_seq;    /* 投入連番カウンタ */
    unsigned char          pad_align[3];
} EVENT_QUEUE;

/* 全キューの初期化 (begin_sch 前に呼ぶ) */
void ev_queue_init_all(void);

/* リセット時に世代番号を進め、残留イベントを無効化する (セマフォ整合維持) */
void ev_queue_invalidate_pending(void);

/* 現在の世代番号を取得 */
unsigned char ev_queue_current_gen(void);

/* P1 / P2 キュー実体へのポインタ取得 (実体は BSS の static 領域) */
EVENT_QUEUE *ev_queue_p1_ptr(void);
EVENT_QUEUE *ev_queue_p2_ptr(void);

/* 非ブロッキング投入: 成功=1, 満杯破棄=0 (drop_count 加算) */
int ev_queue_enqueue(EVENT_QUEUE *q, unsigned char type, unsigned char arg);

/* イベント駆動取り出し: カウントセマフォで待機し 1 件取得
 *   現在世代の有効イベントなら 1、リセット前の残留イベントなら 0 を返す */
int ev_queue_dequeue(EVENT_QUEUE *q, GAME_EVENT *out_ev);

/* 統計取得 (HUD 描画・デバッグ用) */
unsigned long ev_queue_get_drops(const EVENT_QUEUE *q);
unsigned int  ev_queue_get_depth(const EVENT_QUEUE *q);

#endif /* TANABE_EVENT_QUEUE_H */
