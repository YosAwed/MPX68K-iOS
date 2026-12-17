| boot.s -- TANK DUEL floppy boot sector.
|
| The IPL-ROM loads this 1024-byte sector to $2000 and jumps to it. It reads
| the game (sectors 2.. of the disk, one track side at a time with IOCS
| _B_READ) to $10000 and jumps there. Nothing else from the ROM is used
| afterwards, so no Human68k and no copyrighted code is needed.

        .equ    LOAD, 0x10000
        .equ    SIDES, 8                | track sides to read: 7 + 7*8 = 63 sectors

        .text
        .global entry
entry:
        bra.s   start
        .ascii  "TANKDUEL"
        .even
start:                                  | interrupts stay as the ROM left them: _B_READ needs them
        lea     0x2000,%sp
        lea     LOAD,%a1
        move.l  #0x03000002,%d2         | N=3 (1024 bytes), C=0, H=0, R=2
        move.l  #7*1024,%d3             | rest of the first track side
        moveq   #SIDES-1,%d4
1:      move.w  #0x9070,%d1             | 2HD drive 0
        moveq   #0x46,%d0               | _B_READ
        movem.l %d2-%d4/%a1,-(%sp)
        trap    #15
        movem.l (%sp)+,%d2-%d4/%a1
        tst.l   %d0
        bmi.s   fail
        and.l   #0xc0000000,%d0         | error class bits
        bne.s   fail
        add.l   %d3,%a1
| next side: H 0 -> 1, or C+1 with H 1 -> 0; whole sides from now on
        move.b  #1,%d2                  | R=1
        bchg    #8,%d2                  | flip H
        bne.s   2f                      | was 1: next cylinder
        bra.s   3f
2:      add.l   #0x00010000,%d2
3:      move.l  #8*1024,%d3
        dbra    %d4,1b
        jmp     LOAD
fail:
        moveq   #0x21,%d0               | _B_PRINT
        lea     msg(%pc),%a1
        trap    #15
4:      bra.s   4b
msg:    .asciz  "TANK DUEL: disk read error"
