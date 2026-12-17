| crt0.s -- entry point of the loaded game and the RS-232C receive interrupt.
        .text
        .global _start
_start:
        move.w  #0x2700,%sr
        lea     0xbfff0,%sp
        lea     __bss_start,%a0
        lea     __bss_end,%a1
1:      cmp.l   %a1,%a0
        bcc.s   2f
        clr.b   (%a0)+
        bra.s   1b
2:      jsr     main
3:      bra.s   3b

| SCC interrupt (channel A receive; any other source is acknowledged).
        .global scc_isr
scc_isr:
        movem.l %d0-%d1/%a0-%a1,-(%sp)
        lea     0xe98005,%a0            | channel A control
        lea     rx_buf,%a1
1:      move.b  (%a0),%d0               | RR0
        btst    #0,%d0
        beq.s   2f
        move.b  2(%a0),%d0              | data ($E98007)
        moveq   #0,%d1
        move.b  rx_head,%d1
        move.b  %d0,(%a1,%d1.w)
        addq.b  #1,%d1
        move.b  %d1,rx_head
        bra.s   1b
2:      move.b  #0x30,(%a0)             | error reset
        nop
        move.b  #0x38,(%a0)             | reset highest IUS
        movem.l (%sp)+,%d0-%d1/%a0-%a1
        rte

        .global ignore_isr
ignore_isr:
        rte

| 32 x 32 -> 32 bit multiply for GCC on a plain 68000 (mulu.w only).
        .global __mulsi3
__mulsi3:
        movem.l %d2-%d3,-(%sp)
        move.l  12(%sp),%d0             | a
        move.l  16(%sp),%d1             | b
        move.w  %d0,%d2
        mulu.w  %d1,%d2                 | lo(a) * lo(b)
        move.l  %d0,%d3
        swap    %d3
        mulu.w  %d1,%d3                 | hi(a) * lo(b)
        swap    %d1
        mulu.w  %d1,%d0                 | lo(a) * hi(b)
        add.w   %d3,%d0
        swap    %d0
        clr.w   %d0
        add.l   %d2,%d0
        movem.l (%sp)+,%d2-%d3
        rts
