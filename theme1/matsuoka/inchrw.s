.equ SYSCALL_NUM_GETSTRING, 1

.global inbyte

.text
.even

inbyte:
link.w %a6, #-4
movem.l %d1-%d3, -(%sp)

inbyte_retry:
move.l #SYSCALL_NUM_GETSTRING, %d0
moveq.l #0, %d1
move.l %a6, %d2
subq.l #4, %d2
moveq.l #1, %d3
trap #0
cmpi.l #1, %d0
bne inbyte_retry
moveq.l #0, %d0
move.b -4(%a6), %d0
movem.l (%sp)+, %d1-%d3
unlk %a6
rts
