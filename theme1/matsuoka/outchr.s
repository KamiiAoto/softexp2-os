.equ SYSCALL_NUM_PUTSTRING, 2

.global outbyte

.text
.even

outbyte:
link.w %a6, #0
movem.l %d0-%d3, -(%sp)

outbyte_retry:
move.l #SYSCALL_NUM_PUTSTRING, %d0
moveq.l #0, %d1
move.l %a6, %d2
addi.l #11, %d2
moveq.l #1, %d3
trap #0
cmpi.l #1, %d0
bne outbyte_retry
movem.l (%sp)+, %d0-%d3
unlk %a6
rts
