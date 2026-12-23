/***************************************************************
 * tanabe/tasks.h : 全 6 ユーザタスク群 (SPEC.md 準拠)
 *
 *   1. task_io   : 10ms 周期ポーリング・デバウンス・エッジ検出・ポーズ/リセット
 *   2. task_p1   : ev_queue_p1 消費・P1 移動/ボム設置
 *   3. task_p2   : ev_queue_p2 消費・P2 移動/ボム設置
 *   4. task_cpu  : 500ms 周期・CPU1/CPU2 自律移動/回避/ボム設置 (B5=1時)
 *   5. task_rng  : 250ms 周期・カウントダウン・アイテム湧き・爆発・リスポーン・制限時間
 *   6. task_draw : 80ms 周期・スナップショット取得・USB0/USB1 差分描画・8桁LED出力
 ***************************************************************/
#ifndef TANABE_TASKS_H
#define TANABE_TASKS_H

/* タスク内部状態の初期化 (begin_sch 前に呼ぶ) */
void tsk_init(void);

/* 全 6 タスクエントリ */
void task_io(void);
void task_p1(void);
void task_p2(void);
void task_cpu(void);
void task_rng(void);
void task_draw(void);

#endif /* TANABE_TASKS_H */
