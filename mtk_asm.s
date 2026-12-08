***************************************************************
** mtk_asm.s : カーネル本体（アセンブラ側）(テキスト 2.5.3 節 p.38-41)
**   担当: タスク切替え（安森）・タイマ（          ）・セマフォ（          ）
**
**   C の大域変数・関数は .extern で参照する（mtk_c.h と名前を合わせる）．
**   TCB のオフセットは mtk_c.h の TCB_TYPE と必ず合わせる．
***************************************************************

.global first_task
.global pv_handler
.global P
.global V
.global swtch
.global hard_clock
.global init_timer

.extern curr_task
.extern next_task
.extern task_tab
.extern ready
.extern addq
.extern sched
.extern p_body
.extern v_body

***************
** 定数
***************
	.equ TCB_SIZE,       20     | TODO: sizeof(TCB_TYPE)．mtk_c.glis で確認
	.equ TCB_STACK_PTR,  4      | TODO: TCB の中の stack_ptr のオフセット

	.equ SYSCALL_NUM_P,  0      | trap #1 のシステムコール番号 (p.39)
	.equ SYSCALL_NUM_V,  1

	.equ SYSCALL_NUM_RESET_TIMER, 3   | モニタ (trap #0) のシステムコール番号
	.equ SYSCALL_NUM_SET_TIMER,   4

.section .text
.even

***************************************************************
** first_task : 最初のタスクを起動する (p.38-39)
**   begin_sch から 1 回だけ呼ぶ．スーパバイザモードで呼ぶこと．戻ってこない．
**   【処理内容】(1) curr_task の TCB の番地を計算
**               (2) TCB の SSP を回復し，SS に積んである USP を回復
**               (3) 残り 15 本のレジスタを回復   (4) RTE
**   init_stack の積み方と順番を合わせる（注意事項 2 p.43）．
***************************************************************
first_task:
	lea.l	task_tab, %a0           | task_tab の先頭番地
	move.l	curr_task, %d0          | curr_task (int = 4バイト) を取得
	mulu.w	#TCB_SIZE, %d0          | オフセット = curr_task * 20
	adda.l	%d0, %a0                | %a0 = &task_tab[curr_task]
	move.l	TCB_STACK_PTR(%a0), %sp | SSP を回復
	move.l	(%sp)+, %a0             | スタックから USP を取り出す
	move.l	%a0, %usp               | USP を回復
	movem.l	(%sp)+, %d0-%d7/%a0-%a6 | 汎用レジスタ 15 本を回復
	rte

***************************************************************
** P(id) / V(id) : セマフォの P・V システムコール (p.39)
**   【入力】スタック上の引数 = セマフォ ID   【戻り値】なし
**   【処理内容】%D0 = システムコール番号 (P = 0, V = 1),
**               %D1 = 引数 (セマフォ ID) にして trap #1．壊すレジスタは退避．
***************************************************************
P:
	movem.l	%d0-%d1, -(%sp)		| 使用するレジスタを退避 (4 × 2 = 8バイト)
	move.l	#0, %d0			| PシステムコールID (0)
	** TASK_ID_TYPEはint型　本実験Cコンパイラにおけるint型は4B
	move.l	12(%sp), %d1		| 引数(セマフォID)を %D1 にセット (戻り番地4B + 退避8B)
	trap	#1			| pv_handler 呼び出し
	movem.l	(%sp)+, %d0-%d1		| レジスタ復元
	rts

V:
	movem.l	%d0-%d1, -(%sp)		| 使用するレジスタを退避 (4 × 2 = 8バイト)
	move.l	#1, %d0			| PシステムコールID (1)
	move.l	12(%sp), %d1		| 引数(セマフォID)を %D1 にセット (戻り番地4B + 退避8B)
	trap	#1			| pv_handler 呼び出し
	movem.l	(%sp)+, %d0-%d1		| レジスタ復元
	rts

***************************************************************
** pv_handler : trap #1 の割込み処理ルーチン (p.39-40)
**   JSR や C の関数呼出しで呼んではいけない．
**   【処理内容】(1) 使うレジスタを退避
**               (2) SR を退避し，SR = 0x2700 (走行レベル 7)
**               (3) %D1 をスタックに積み，%D0 が 0 なら p_body，1 なら v_body
**               (4) SR を回復   (5) レジスタを回復   (6) RTE
***************************************************************
pv_handler:
	movem.l	%d0-%d7/%a0-%a6, -(%sp)	| (1) 実行中タスクの全レジスタを退避 (C関数呼び出しで壊れるため　安全のため)
	move.w	%sr, -(%sp)		| (2) 現在の SR をスタックに退避
	move.w	#0x2700, %sr		|     割り込み禁止 (スーパーバイザモード, 走行レベル 7)

	move.l	%d1, -(%sp)		| (3) C関数への引数 (セマフォID) をスタックに積む

	cmpi.l	#0, %d0			|     %D0 == 0 なら p_body へ
	beq	call_p_body
	cmpi.l	#1, %d0			|     %D0 == 1 なら v_body へ
	beq	call_v_body
	bra	pv_cleanup		|     それ以外の番号なら何もせず後処理へ

call_p_body:
	jsr	p_body			|     p_body(sem_id) 実行 (内部で sleep -> swtch が起こり得る)
	bra	pv_cleanup

call_v_body:
	jsr	v_body			|     v_body(sem_id) 実行

pv_cleanup:
	addq.l	#4, %sp			|     スタックに積んだ引数 sem_id: 4バイト分 を破棄

	move.w	(%sp)+, %sr		| (4) 割り込み禁止の解除 (退避した SR を復元)
	movem.l	(%sp)+, %d0-%d7/%a0-%a6	| (5) 退避したレジスタを復元
	rte				| (6) 割り込み処理を終了してタスクへ復帰

***************************************************************
** swtch : タスクを切り替える (p.40-41)
**   sleep または hard_clock から JSR で呼ばれ，RTE で終わる．
**   【処理内容】(1) SR を積む (RTE で戻れる形にする)
**               (2) %D0-%D7/%A0-%A6, USP を積む
**               (3) SSP を curr_task の TCB に保存
**               (4) curr_task = next_task
**               (5) 新しい curr_task の TCB から SSP を回復
**               (6) USP, %D0-%D7/%A0-%A6 を回復   (7) RTE
***************************************************************
swtch:
	move.w	%sr, -(%sp)             | (1) SR を積む (戻り番地 PC の直下)
	movem.l	%d0-%d7/%a0-%a6, -(%sp) | (2) 汎用レジスタ 15 本を退避
	move.l	%usp, %a0               |     USP を取得 (%a0 は退避済み)
	move.l	%a0, -(%sp)             |     USP を退避

	lea.l	task_tab, %a0           | (3) 現在の SSP を curr_task の TCB に保存
	move.l	curr_task, %d0
	mulu.w	#TCB_SIZE, %d0
	adda.l	%d0, %a0
	move.l	%sp, TCB_STACK_PTR(%a0)

	move.l	next_task, curr_task    | (4) curr_task = next_task

	lea.l	task_tab, %a0           | (5) 新しい curr_task の TCB から SSP を回復
	move.l	curr_task, %d0
	mulu.w	#TCB_SIZE, %d0
	adda.l	%d0, %a0
	move.l	TCB_STACK_PTR(%a0), %sp

	move.l	(%sp)+, %a0             | (6) USP を回復
	move.l	%a0, %usp
	movem.l	(%sp)+, %d0-%d7/%a0-%a6 |     汎用レジスタ15本を回復
	rte                            | (7)SRとPCを回復して新タスクへ

***************************************************************
** hard_clock : タイマ割込みで呼ばれる (p.41)
**   モニタのタイマ割込みインタフェースから呼ばれるので RTS で戻る．
**   【処理内容】(1) 使うレジスタを退避
**               (2) addq(&ready, curr_task) で ready の末尾へ
**               (3) sched   (4) swtch   (5) レジスタを回復
**   D2 の段階では RTS だけにしてタイマを確認する (p.42)．
***************************************************************
hard_clock:
	btst 	#5, 68(%sp) 	| SR (割込まれる直前) の S ビット (bit13 = 上位バイトの bit5)．SR までの距離 = 4 (hard_clock の戻り番地) + 60 (CALL_RP が退避した 15 本) + 4 (CALL_RP の戻り番地) = 68
	bne 	hard_clock_skip
	movem.l %d0-%d1/%a0-%a1, -(%sp)
	move.l 	curr_task, -(%sp)
	pea.l 	ready
	jsr 	addq
	addq.l 	#8, %sp
	jsr 	sched
	jsr 	swtch
	movem.l (%sp)+, %d0-%d1/%a0-%a1
	rts				| [TEMP: C9 テスト] 切り替えた側はここで戻る
hard_clock_skip:
	addq.l	#1, hc_skip_count	| [TEMP: C9 テスト] 受け流した回数を数える
	rts

***************************************************************
** init_timer : タイマ割込みを設定する (p.32, p.41)
**   【入力】なし   【戻り値】なし
**   【処理内容】モニタの trap #0 で RESET_TIMER → SET_TIMER．
**               SET_TIMER: %D1.W = 周期 (0.1 msec 単位), %D2 = hard_clock の番地．
**               動作確認は 1 秒程度の周期で (p.41)．
***************************************************************
init_timer:
	movem.l %d2, -(%sp)
	move.l	#SYSCALL_NUM_RESET_TIMER, %d0
	trap #0
	move.l	#SYSCALL_NUM_SET_TIMER, %d0
	move.l	#10000, %d1
	move.l	#hard_clock, %d2
	trap #0
	movem.l (%sp)+, %d2
	rts

***************************************************************
** skipmt : 自分の持ち時間を切り上げる（オプション 2.5.6 p.43）
**   init_timer と同じ形で trap #0 のシステムコール 5 番を実行する．
***************************************************************
| skipmt:
|	| TODO
|	rts


***************************************************************
** [TEMP: C9 テスト] 受け流した回数（main へマージする前に revert する）
***************************************************************
.global hc_skip_count
.section .bss
.even
hc_skip_count:
	.ds.l	1		| hard_clock が受け流した回数 (crt0 が 0 にする)
