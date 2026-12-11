.equ SYSCALL_NUM_GETSTRING, 1

.global inbyte
.global inkey

.text
.even

***************************************************************
** char inbyte(int ch)
**   ch (0 or 1) のシリアルポートから 1 文字読み込むまで待つ
**   スタック (link.w %a6, #-4 実行後):
**     -4(%a6)..-1(%a6) : 作業領域 (-1(%a6) に 1 文字格納)
**      0(%a6).. 3(%a6) : 旧 %a6
**      4(%a6).. 7(%a6) : 戻り番地 PC
**      8(%a6)..11(%a6) : 第 1 引数 ch (32bit)
***************************************************************
inbyte:
	link.w	%a6, #-4
	movem.l	%d1-%d3/%a0, -(%sp)

inbyte_loop:
	move.l	#SYSCALL_NUM_GETSTRING, %d0
	move.l	8(%a6), %d1             | ch = 第 1 引数 (0 or 1)
	lea.l	-1(%a6), %a0            | 1 文字格納用のスタック領域アドレス
	move.l	%a0, %d2                | p = 書き込み先アドレス
	move.l	#1, %d3                 | size = 1 (1 文字読み込み)
	trap	#0                      | GETSTRING 呼び出し
	cmpi.l	#1, %d0                 | 1 文字取得できたか確認
	bne	inbyte_loop             | 取得できなかった (0) ならリトライ

	clr.l	%d0                     | 上位バイトのゴミを消去 (0 拡張)
	move.b	-1(%a6), %d0            | 取得した 1 文字を戻り値 (%d0) にセット

	movem.l	(%sp)+, %d1-%d3/%a0
	unlk	%a6
	rts

***************************************************************
** int inkey(int ch)
**   ch (0 or 1) のシリアルポートから 1 文字取得を試みる (待たない)
**   戻り値: 入力ありなら 0x00〜0xff (0 拡張), なしなら -1
***************************************************************
inkey:
	link.w	%a6, #-4
	movem.l	%d1-%d3/%a0, -(%sp)

	move.l	#SYSCALL_NUM_GETSTRING, %d0
	move.l	8(%a6), %d1             | ch = 第 1 引数 (0 or 1)
	lea.l	-1(%a6), %a0            | 1 文字格納用のスタック領域アドレス
	move.l	%a0, %d2                | p = 書き込み先アドレス
	move.l	#1, %d3                 | size = 1 (1 文字読み込み)
	trap	#0                      | GETSTRING を 1 回だけ呼び出し
	cmpi.l	#1, %d0                 | 1 文字取得できたか確認
	bne	inkey_none              | 0 なら入力なし

	clr.l	%d0                     | 上位バイトを 0 拡張
	move.b	-1(%a6), %d0            | 0x00〜0xff を戻り値 (%d0) にセット
	bra	inkey_end

inkey_none:
	move.l	#-1, %d0                | 入力なし = -1

inkey_end:
	movem.l	(%sp)+, %d1-%d3/%a0
	unlk	%a6
	rts
