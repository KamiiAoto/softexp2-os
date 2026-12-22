/***************************************************************
 * tanabe/event_queue.c : プレイヤー別イベントキュー実装
 ***************************************************************/
#include "tanabe/event_queue.h"

#define EVQ_MASK      (EV_QUEUE_CAP - 1U)
#define EVQ_BARRIER() __asm__ __volatile__("" ::: "memory")

/* すべて static (BSS 配置、スタック不使用) */
static EVENT_QUEUE            g_ev_queue_p1;
static EVENT_QUEUE            g_ev_queue_p2;
static volatile unsigned char g_ev_generation;

static void evq_reset_one(EVENT_QUEUE *q, int sem_id)
{
    unsigned int i;

    for (i = 0U; i < EV_QUEUE_CAP; i++) {
        q->buf[i].type = EVT_NONE;
        q->buf[i].arg  = 0U;
        q->buf[i].gen  = 0U;
        q->buf[i].seq  = 0U;
    }
    q->head         = 0U;
    q->tail         = 0U;
    q->drop_count   = 0UL;
    q->sem_items    = sem_id;
    q->next_seq     = 0U;
    q->pad_align[0] = 0U;
    q->pad_align[1] = 0U;
    q->pad_align[2] = 0U;
}

void ev_queue_init_all(void)
{
    g_ev_generation = 0U;
    evq_reset_one(&g_ev_queue_p1, SEM_EV_P1);
    evq_reset_one(&g_ev_queue_p2, SEM_EV_P2);
}

void ev_queue_invalidate_pending(void)
{
    /* 世代番号を進めることで、キュー内に残った旧試合イベントを
       タスク側が dequeue 時に安全に破棄できる (セマフォ整合性を破壊しない) */
    g_ev_generation = (unsigned char)(g_ev_generation + 1U);
    g_ev_queue_p1.drop_count = 0UL;
    g_ev_queue_p2.drop_count = 0UL;
    EVQ_BARRIER();
}

unsigned char ev_queue_current_gen(void)
{
    return g_ev_generation;
}

EVENT_QUEUE *ev_queue_p1_ptr(void)
{
    return &g_ev_queue_p1;
}

EVENT_QUEUE *ev_queue_p2_ptr(void)
{
    return &g_ev_queue_p2;
}

int ev_queue_enqueue(EVENT_QUEUE *q, unsigned char type, unsigned char arg)
{
    unsigned int h;
    unsigned int t;
    unsigned int idx;

    if (q == 0) {
        return 0;
    }

    h = q->head;
    t = q->tail;
    if ((unsigned int)(h - t) >= EV_QUEUE_CAP) {
        /* 満杯時は絶対にブロックせず破棄し、ドロップカウンタを加算して戻る */
        q->drop_count++;
        return 0;
    }

    idx = h & EVQ_MASK;
    q->buf[idx].type = type;
    q->buf[idx].arg  = arg;
    q->buf[idx].gen  = g_ev_generation;
    q->buf[idx].seq  = ++q->next_seq;
    EVQ_BARRIER();
    q->head = h + 1U;
    EVQ_BARRIER();

    V(q->sem_items);
    return 1;
}

int ev_queue_dequeue(EVENT_QUEUE *q, GAME_EVENT *out_ev)
{
    unsigned int t;
    unsigned int idx;
    unsigned char cur_gen;

    if (q == 0 || out_ev == 0) {
        return 0;
    }

    /* イベントが到着するまでカウントセマフォで待機 */
    P(q->sem_items);

    t = q->tail;
    idx = t & EVQ_MASK;
    EVQ_BARRIER();
    out_ev->type = q->buf[idx].type;
    out_ev->arg  = q->buf[idx].arg;
    out_ev->gen  = q->buf[idx].gen;
    out_ev->seq  = q->buf[idx].seq;
    EVQ_BARRIER();
    q->tail = t + 1U;

    /* リセット前の残留イベントなら破棄扱いで 0 を返す */
    cur_gen = g_ev_generation;
    if (out_ev->gen != cur_gen) {
        return 0;
    }
    return 1;
}

unsigned long ev_queue_get_drops(const EVENT_QUEUE *q)
{
    if (q == 0) {
        return 0UL;
    }
    return q->drop_count;
}

unsigned int ev_queue_get_depth(const EVENT_QUEUE *q)
{
    unsigned int h;
    unsigned int t;

    if (q == 0) {
        return 0U;
    }
    h = q->head;
    t = q->tail;
    return (unsigned int)(h - t);
}
