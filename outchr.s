.equ SYSCALL_NUM_PUTSTRING, 2

.global outbyte

.text
.even

***************************************************************
** void outbyte(int ch, unsigned char c)
**   ch (0 or 1) のシリアルポートへ 1 文字 c を送信する
**   スタック (link.w %a6, #0 実行後):
**      0(%a6).. 3(%a6) : 旧 %a6
**      4(%a6).. 7(%a6) : 戻り番地 PC
**      8(%a6)..11(%a6) : 第 1 引数 ch (32bit)
**     12(%a6)..15(%a6) : 第 2 引数 c (32bit 拡張済, 下位 1B が 15(%a6))
***************************************************************
outbyte:
	link.w	%a6, #0
	movem.l	%d1-%d3/%a0, -(%sp)

outbyte_loop:
	move.l	#SYSCALL_NUM_PUTSTRING, %d0
	move.l	8(%a6), %d1             | ch = 第 1 引数 (0 or 1)
	lea.l	15(%a6), %a0            | 引数 c (32bit 拡張済) の下位 1 バイトアドレス
	move.l	%a0, %d2                | p = 出力文字のアドレス
	move.l	#1, %d3                 | size = 1
	trap	#0                      | PUTSTRING 呼び出し
	cmpi.l	#1, %d0                 | 1 文字キューに入れたか確認
	bne	outbyte_loop            | 失敗 (0) ならリトライ

	movem.l	(%sp)+, %d1-%d3/%a0
	unlk	%a6
	rts
