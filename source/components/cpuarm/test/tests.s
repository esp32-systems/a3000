@ *******************************************************************************************
@ *******************************************************************************************
@
@       Name :      tests.s
@       Purpose :   Checks of the ARM core, run by harness.c : each check reports to the
@                   harness's port whether it got what it should.
@       Date :      15th December 2026
@       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
@
@       The values wanted are worked out from the ARM2 data sheet (the VL86C010, in the
@       ARM Family Data Manual), not from another emulator.
@
@ *******************************************************************************************
@ *******************************************************************************************

        .syntax unified
        .arm
        .text

        .equ    PORT,       0x3F00000                   @ The harness's port
        .equ    ABORTS,     0x3E00000                   @ Accesses here abort
        .equ    SVCSTACK,   0x100000                    @ Supervisor stack
        .equ    USERSTACK,  0x0F0000                    @ User stack
        .equ    PCMASK,     0x03FFFFFC

        .set    checks,0                                @ Counted as they are made

@
@       Check that a register holds a value. It keeps every register and the PSR (put
@       back by TEQP from R12, which holds R15 as it was). (Not R13 or R12 : copy them first.)
@
        .macro  CHECK reg,value
        .set    checks,checks+1
        stmfd   r13!,{r0-r3,r12,r14}
        mov     r12,pc
        mov     r1,\reg
        ldr     r2,=\value
        mov     r0,#(checks & 0xFF)
        orr     r0,r0,#(checks & 0xFF00)
        bl      check
        teqp    r12,#0
        mov     r0,r0
        ldmfd   r13!,{r0-r3,r12,r14}
        .endm
@
@       A check that always fails, reported as check 4095 : this should never have been
@       reached. (Not counted : it is meant not to be run.)
@
        .macro  NEVER
        mov     r0,#0xF00
        orr     r0,r0,#0xFF
        mov     r1,#0
        mov     r2,#1
        bl      check
        .endm
@
@       The flags (N Z C V, bits 28-31) into a register.
@
        .macro  FLAGS reg
        mov     \reg,pc
        and     \reg,\reg,#0xF0000000
        .endm
@
@       Set the whole PSR (mode, I, F, flags) : TEQP, then the no-op the ARM2 needs after
@       a mode change before a banked register is used.
@
        .macro  SETPSR value
        ldr     r12,=\value
        teqp    r12,#0
        mov     r0,r0
        .endm
@
@       Clear what the handlers record.
@
        .macro  CLEAREXC
        mov     r12,#0
        str     r12,[r12,#0x20]                         @ lastvec
        str     r12,[r12,#0x24]                         @ lastlink
        .endm
@
@       Get what the handlers recorded (lastvec, lastlink are at &20 and &24 : the code is
@       too far away for a PC relative load).
@
        .macro  GETVEC reg
        mov     \reg,#0
        ldr     \reg,[\reg,#0x20]
        .endm
        .macro  GETLINK reg
        mov     \reg,#0
        ldr     \reg,[\reg,#0x24]
        .endm
@
@       A literal pool, jumped over.
@
        .macro  POOL
        b       1f
        .ltorg
1:
        .endm

@ *******************************************************************************************
@
@                                       The vectors
@
@ *******************************************************************************************

        b       reset                                   @ &00 reset
        b       h_undef                                 @ &04 undefined instruction
        b       h_swi                                   @ &08 SWI
        b       h_pabort                                @ &0C prefetch abort
        b       h_dabort                                @ &10 data abort
        b       h_address                               @ &14 address exception
        b       h_irq                                   @ &18 IRQ
        b       h_fiq                                   @ &1C FIQ

lastvec:  .word 0                                       @ The last exception's vector,
lastlink: .word 0                                       @ and its R14.

h_undef:                                                @ Return to the next instruction.
        str     r14,lastlink
        mov     r12,#0x04
        str     r12,lastvec
        movs    pc,r14

h_swi:                                                  @ Return to the next instruction ;
        str     r14,lastlink                            @ SWI &10 returns in SVC mode.
        mov     r12,#0x08
        str     r12,lastvec
        bic     r12,r14,#0xFC000003
        ldr     r12,[r12,#-4]
        bic     r12,r12,#0xFF000000
        cmp     r12,#0x10
        orreq   r14,r14,#3
        movs    pc,r14

h_pabort:                                               @ Return to R10.
        str     r14,lastlink
        mov     r12,#0x0C
        str     r12,lastvec
        mov     pc,r10

h_dabort:                                               @ Return past the instruction.
        str     r14,lastlink
        mov     r12,#0x10
        str     r12,lastvec
        subs    pc,r14,#4

h_address:                                              @ Return past the instruction.
        str     r14,lastlink
        mov     r12,#0x14
        str     r12,lastvec
        subs    pc,r14,#4

h_irq:                                                  @ Drop the line, return.
        str     r14,lastlink
        mov     r12,#0x18
        str     r12,lastvec
        ldr     r12,=PORT
        str     r12,[r12,#24]
        subs    pc,r14,#4

h_fiq:                                                  @ Drop the line, return.
        str     r14,lastlink
        mov     r12,#0x1C
        str     r12,lastvec
        ldr     r12,=PORT
        str     r12,[r12,#32]
        subs    pc,r14,#4

check:                                                  @ R0 the check, R1 got, R2 wanted
        ldr     r3,=PORT
        cmp     r1,r2
        streq   r0,[r3]
        strne   r0,[r3,#4]
        strne   r1,[r3,#8]
        strne   r2,[r3,#12]
        mov     pc,r14
        .ltorg

@ *******************************************************************************************
@
@                                         The checks
@
@ *******************************************************************************************

reset:
        ldr     r13,=SVCSTACK
        mov     r0,pc                                   @ 1 : reset is SVC, I and F set
        and     r0,r0,#0x0C000003
        CHECK   r0,0x0C000003

@ ------------------------------------------------------------------- Immediates and flags

        SETPSR  0x0C000003                              @ Flags clear
        movs    r0,#0x80000000                          @ A rotated immediate : C = bit 31
        FLAGS   r1
        CHECK   r0,0x80000000
        CHECK   r1,0xA0000000
        SETPSR  0x2C000003                              @ C set
        movs    r0,#1                                   @ Not rotated : C unchanged
        FLAGS   r1
        CHECK   r1,0x20000000
        SETPSR  0x1C000003                              @ V set : a logical op leaves it
        movs    r0,#0
        FLAGS   r1
        CHECK   r1,0x50000000

        SETPSR  0x0C000003
        ldr     r1,=0x7FFFFFFF
        adds    r0,r1,#1                                @ Overflow
        FLAGS   r2
        CHECK   r0,0x80000000
        CHECK   r2,0x90000000
        mvn     r1,#0
        adds    r0,r1,#1                                @ Carry, zero
        FLAGS   r2
        CHECK   r0,0
        CHECK   r2,0x60000000
        mov     r1,#5
        subs    r0,r1,#5                                @ No borrow : C set
        FLAGS   r2
        CHECK   r2,0x60000000
        mov     r1,#3
        subs    r0,r1,#5                                @ Borrow : C clear
        FLAGS   r2
        CHECK   r0,0xFFFFFFFE
        CHECK   r2,0x80000000
        ldr     r1,=0x80000000
        subs    r0,r1,#1                                @ Overflow going down
        FLAGS   r2
        CHECK   r0,0x7FFFFFFF
        CHECK   r2,0x30000000
        mov     r1,#3
        rsbs    r0,r1,#10                               @ 10 - 3
        FLAGS   r2
        CHECK   r0,7
        CHECK   r2,0x20000000

        SETPSR  0x2C000003                              @ C set
        mov     r1,#1
        mov     r2,#2
        adcs    r0,r1,r2                                @ 1 + 2 + 1
        FLAGS   r3
        CHECK   r0,4
        CHECK   r3,0x00000000
        SETPSR  0x0C000003                              @ C clear
        mov     r1,#5
        mov     r2,#3
        sbcs    r0,r1,r2                                @ 5 - 3 - 1
        FLAGS   r3
        CHECK   r0,1
        CHECK   r3,0x20000000
        SETPSR  0x2C000003                              @ C set
        mov     r1,#3
        mov     r2,#10
        rscs    r0,r1,r2                                @ 10 - 3 - 0
        FLAGS   r3
        CHECK   r0,7
        CHECK   r3,0x20000000
        SETPSR  0x0C000003                              @ C clear
        mvn     r1,#0
        mov     r2,#0
        adcs    r0,r1,r2                                @ -1 + 0 + 0 : no carry
        FLAGS   r3
        CHECK   r3,0x80000000
        SETPSR  0x2C000003
        adcs    r0,r1,r2                                @ -1 + 0 + 1 : carry, zero
        FLAGS   r3
        CHECK   r0,0
        CHECK   r3,0x60000000
        SETPSR  0x0C000003
        mov     r1,#0
        mov     r2,#0
        sbcs    r0,r1,r2                                @ 0 - 0 - 1 : borrow
        FLAGS   r3
        CHECK   r0,0xFFFFFFFF
        CHECK   r3,0x80000000

        SETPSR  0x0C000003                              @ Logical operations
        ldr     r1,=0xF0F0F0F0
        ldr     r2,=0xFF00FF00
        and     r0,r1,r2
        CHECK   r0,0xF000F000
        eor     r0,r1,r2
        CHECK   r0,0x0FF00FF0
        orr     r0,r1,r2
        CHECK   r0,0xFFF0FFF0
        bic     r0,r1,r2
        CHECK   r0,0x00F000F0
        mvn     r0,r1
        CHECK   r0,0x0F0F0F0F
        tst     r1,#0x0F
        FLAGS   r3
        CHECK   r3,0x40000000
        teq     r1,r1
        FLAGS   r3
        CHECK   r3,0x40000000
        cmn     r1,r2                                   @ F0F0F0F0 + FF00FF00 : carry, N
        FLAGS   r3
        CHECK   r3,0xA0000000
        POOL

@ ------------------------------------------------------------------- The barrel shifter

        SETPSR  0x0C000003
        ldr     r1,=0x80000001
        movs    r0,r1,lsl #1
        FLAGS   r3
        CHECK   r0,2
        CHECK   r3,0x20000000
        movs    r0,r1,lsr #32
        FLAGS   r3
        CHECK   r0,0
        CHECK   r3,0x60000000
        movs    r0,r1,asr #32
        FLAGS   r3
        CHECK   r0,0xFFFFFFFF
        CHECK   r3,0xA0000000
        SETPSR  0x0C000003
        movs    r0,r1,rrx                               @ C clear in
        FLAGS   r3
        CHECK   r0,0x40000000
        CHECK   r3,0x20000000
        movs    r0,r1,rrx                               @ C set in
        CHECK   r0,0xC0000000
        SETPSR  0x0C000003
        movs    r0,r1,ror #4
        FLAGS   r3
        CHECK   r0,0x18000000
        CHECK   r3,0x00000000
        movs    r0,r1,asr #1
        FLAGS   r3
        CHECK   r0,0xC0000000
        CHECK   r3,0xA0000000

        SETPSR  0x2C000003                              @ By a register : 0 leaves C
        mov     r2,#0
        movs    r0,r1,lsl r2
        FLAGS   r3
        CHECK   r0,0x80000001
        CHECK   r3,0xA0000000
        SETPSR  0x0C000003
        mov     r2,#32
        movs    r0,r1,lsl r2                            @ LSL 32 : 0, C = bit 0
        FLAGS   r3
        CHECK   r0,0
        CHECK   r3,0x60000000
        mov     r2,#33
        movs    r0,r1,lsl r2                            @ LSL 33 : 0, C clear
        FLAGS   r3
        CHECK   r3,0x40000000
        mov     r2,#32
        movs    r0,r1,lsr r2                            @ LSR 32 : 0, C = bit 31
        FLAGS   r3
        CHECK   r3,0x60000000
        mov     r2,#40
        movs    r0,r1,lsr r2                            @ LSR 40 : 0, C clear
        FLAGS   r3
        CHECK   r3,0x40000000
        movs    r0,r1,asr r2                            @ ASR 40 : all bit 31
        FLAGS   r3
        CHECK   r0,0xFFFFFFFF
        CHECK   r3,0xA0000000
        SETPSR  0x0C000003
        mov     r2,#32
        movs    r0,r1,ror r2                            @ ROR 32 : unchanged, C = bit 31
        FLAGS   r3
        CHECK   r0,0x80000001
        CHECK   r3,0xA0000000
        SETPSR  0x0C000003
        mov     r2,#36
        movs    r0,r1,ror r2                            @ ROR 36 is ROR 4
        CHECK   r0,0x18000000
        ldr     r2,=0x101                               @ Only the bottom byte counts
        movs    r0,r1,lsl r2
        FLAGS   r3
        CHECK   r0,2
        CHECK   r3,0x20000000
        mov     r2,#4
        mov     r3,#1
        add     r0,r3,r3,lsl r2                         @ 1 + 16
        CHECK   r0,17
        POOL

@ ------------------------------------------------------------------- R15 as an operand

        SETPSR  0x0C000003
r15a:   mov     r0,pc                                   @ Rm : PC + 8 with the PSR
        CHECK   r0,(r15a+8+0x0C000003)
r15b:   add     r0,pc,#0                                @ Rn : PC + 8 alone
        CHECK   r0,(r15b+8)
        mov     r2,#0
r15c:   mov     r0,pc,lsl r2                            @ Shift by a register : PC + 12
        CHECK   r0,(r15c+12+0x0C000003)
r15d:   add     r0,pc,r2,lsl r2                         @ and Rn too
        CHECK   r0,(r15d+12)
r15e:   str     pc,[r13,#-4]                            @ STR : PC + 12 with the PSR
        ldr     r0,[r13,#-4]
        CHECK   r0,(r15e+12+0x0C000003)
r15f:   stmfd   r13!,{pc}                               @ STM : the same
        ldmfd   r13!,{r0}
        CHECK   r0,(r15f+12+0x0C000003)
        ldr     r0,r15data                              @ PC relative load
        CHECK   r0,0x12345678
        b       1f
r15data: .word  0x12345678
1:
        POOL

@ ------------------------------------------------------------------- Writing R15

        SETPSR  0xFC000003                              @ Flags all set
        ldr     r0,=wpc1
        mov     pc,r0                                   @ Without S : the PC alone
        NEVER
wpc1:   FLAGS   r1
        CHECK   r1,0xF0000000
        ldr     r0,=(wpc2+0x4C000003)
        movs    pc,r0                                   @ With S : the PSR too
        NEVER
wpc2:   FLAGS   r1
        CHECK   r1,0x40000000
        SETPSR  0x0C000003
        ldr     r0,=(wpc3+0xF0000000)
        str     r0,[r13,#-4]
        ldr     pc,[r13,#-4]                            @ LDR : the PC alone
        NEVER
wpc3:   FLAGS   r1
        CHECK   r1,0x00000000
        ldr     r0,=(wpc4+0x6C000003)
        stmfd   r13!,{r0}
        ldmfd   r13!,{pc}^                              @ LDM ^ : the PSR too
        NEVER
wpc4:   FLAGS   r1
        CHECK   r1,0x60000000
        SETPSR  0x0C000003
        ldr     r0,=(wpc5+0x9C000003)
        stmfd   r13!,{r0}
        ldmfd   r13!,{pc}                               @ LDM without ^ : the PC alone
        NEVER
wpc5:   FLAGS   r1
        CHECK   r1,0x00000000
        SETPSR  0x0C000003
        bl      wpc6                                    @ BL : R14 is the next, with the PSR
wpc6r:  b       wpc7
wpc6:   CHECK   r14,(wpc6r+0x0C000003)
        mov     pc,r14
wpc7:
        mov     r1,#0
        mov     r0,#0
        add     pc,pc,r1                                @ PC + 8 : skips one
        mov     r0,#1
        CHECK   r0,0
        POOL

@ ------------------------------------------------------------------- Loads and stores

        SETPSR  0x0C000003
        ldr     r1,=data
        ldr     r2,=0x44332211
        str     r2,[r1]
        ldr     r0,[r1,#1]                              @ Not aligned : rotated
        CHECK   r0,0x11443322
        ldr     r0,[r1,#2]
        CHECK   r0,0x22114433
        ldr     r0,[r1,#3]
        CHECK   r0,0x33221144
        ldrb    r0,[r1,#2]
        CHECK   r0,0x33
        mov     r0,#0xAA
        strb    r0,[r1,#1]
        ldr     r0,[r1]
        CHECK   r0,0x4433AA11
        ldr     r2,=0x11223344
        str     r2,[r1,#3]                              @ Not aligned : stored at the word
        ldr     r0,[r1]
        CHECK   r0,0x11223344
        mov     r3,r1
        ldr     r0,[r3],#4                              @ Post indexed : always written back
        CHECK   r0,0x11223344
        sub     r0,r3,r1
        CHECK   r0,4
        mov     r3,r1
        ldr     r0,[r3,#4]!                             @ Pre indexed with !
        sub     r0,r3,r1
        CHECK   r0,4
        mov     r3,r1
        ldr     r0,[r3,#4]                              @ Pre indexed without
        sub     r0,r3,r1
        CHECK   r0,0
        mov     r2,#2
        mov     r3,r1
        ldr     r0,[r3,r2,lsl #1]!                      @ A shifted register offset
        sub     r0,r3,r1
        CHECK   r0,4
        add     r3,r1,#8
        ldr     r0,[r3,-r2,lsl #2]                      @ taken away
        CHECK   r0,0x11223344
        mov     r3,r1
        str     r3,[r3],#4                              @ Storing the base (post indexed)
        ldr     r0,[r1]
        CHECK   r0,data
        POOL

@ ------------------------------------------------------------------- LDM and STM

        ldr     r1,=data
        mov     r3,r1
        ldr     r4,=0x1111
        stmia   r3!,{r3,r4}                             @ The base first : stored as it was
        ldr     r0,[r1]
        CHECK   r0,data
        ldr     r0,[r1,#4]
        CHECK   r0,0x1111
        sub     r0,r3,r1
        CHECK   r0,8
        mov     r2,r1
        mov     r0,#7
        stmia   r2!,{r0,r2}                             @ Not first : stored written back
        ldr     r0,[r1,#4]
        CHECK   r0,(data+8)
        mov     r2,#0x22
        mov     r3,#0x33
        mov     r4,#0x44
        add     r5,r1,#16
        stmdb   r5!,{r2-r4}                             @ Full descending : R2 lowest
        sub     r0,r5,r1
        CHECK   r0,4
        ldr     r0,[r1,#4]
        CHECK   r0,0x22
        ldr     r0,[r1,#12]
        CHECK   r0,0x44
        add     r5,r1,#4
        ldmia   r5!,{r6-r8}
        CHECK   r6,0x22
        CHECK   r8,0x44
        sub     r0,r5,r1
        CHECK   r0,16
        add     r5,r1,#4
        ldmib   r5,{r6,r7}                              @ Increment before
        CHECK   r6,0x33
        CHECK   r7,0x44
        add     r5,r1,#12
        ldmda   r5,{r6,r7}                              @ Decrement after
        CHECK   r6,0x33
        CHECK   r7,0x44
        add     r5,r1,#4
        ldr     r0,=0x5555
        str     r0,[r1,#8]
        ldmia   r5!,{r4,r5}                             @ The base loaded : it wins
        CHECK   r5,0x5555
        POOL

@ ------------------------------------------------------------------- MUL, MLA, SWP

        SETPSR  0x3C000003                              @ C and V set : MUL leaves them
        mov     r1,#7
        mov     r2,#6
        muls    r0,r1,r2
        FLAGS   r3
        CHECK   r0,42
        CHECK   r3,0x30000000
        mov     r4,#8
        mla     r0,r1,r2,r4
        CHECK   r0,50
        mvn     r1,#0
        muls    r0,r1,r2                                @ -1 * 6
        FLAGS   r3
        CHECK   r0,0xFFFFFFFA
        CHECK   r3,0xB0000000
        mov     r1,#0
        muls    r0,r2,r1
        FLAGS   r3
        CHECK   r3,0x70000000
        ldr     r1,=0x12345678
        ldr     r2,=0x9ABCDEF0
        mul     r0,r1,r2                                @ The low 32 bits
        CHECK   r0,0x242D2080

.ifndef ARM2                                            @ An ARM2aS : SWP swaps
        ldr     r2,=data
        ldr     r0,=0xAABBCCDD
        str     r0,[r2]
        ldr     r1,=0x12345678
        swp     r0,r1,[r2]
        CHECK   r0,0xAABBCCDD
        ldr     r0,[r2]
        CHECK   r0,0x12345678
        mov     r1,#0x99
        swpb    r0,r1,[r2]
        CHECK   r0,0x78
        ldr     r0,[r2]
        CHECK   r0,0x12345699
.else                                                   @ The ARM2 : SWP is undefined
        CLEAREXC
        ldr     r2,=data
        swp     r0,r1,[r2]
        GETVEC  r0
        CHECK   r0,0x04
.endif
        POOL

@ ------------------------------------------------------------------- Conditions

        SETPSR  0x4C000003                              @ Z
        mov     r0,#0
        moveq   r0,#1
        movne   r0,#2
        CHECK   r0,1
        SETPSR  0x8C000003                              @ N, not V : LT
        mov     r0,#0
        movge   r0,#1
        movlt   r0,#2
        CHECK   r0,2
        SETPSR  0x9C000003                              @ N and V : GE, GT
        mov     r0,#0
        movgt   r0,#3
        CHECK   r0,3
        SETPSR  0x2C000003                              @ C, not Z : HI
        mov     r0,#0
        movhi   r0,#4
        movls   r0,#5
        CHECK   r0,4
        SETPSR  0x6C000003                              @ C and Z : LS
        mov     r0,#0
        movhi   r0,#4
        movls   r0,#5
        CHECK   r0,5
        mov     r0,#6
        .word   0xF3A00007                              @ MOVNV R0,#7 : never
        CHECK   r0,6
        POOL

@ ------------------------------------------------------------------- Modes and banks

        SETPSR  0x0C000003
        mov     r8,#8
        mov     r13,r13
        SETPSR  0x0C000001                              @ FIQ : R8-R14 its own
        mov     r8,#0xF8
        mov     r13,#0xFD
        SETPSR  0x0C000003
        CHECK   r8,8
        mov     r0,r13
        CHECK   r0,(SVCSTACK)
        SETPSR  0x0C000001
        mov     r0,r8
        mov     r1,r13
        SETPSR  0x0C000003
        CHECK   r0,0xF8
        CHECK   r1,0xFD
        SETPSR  0x0C000002                              @ IRQ : R13-R14 its own
        mov     r0,r8
        mov     r13,#0x1D
        mov     r1,r13
        SETPSR  0x0C000003
        CHECK   r0,8
        CHECK   r1,0x1D
        mov     r0,r13
        CHECK   r0,(SVCSTACK)

        ldr     r1,=uservalues                          @ LDM ^ : the user registers
        ldmia   r1,{r13,r14}^
        mov     r0,r0
        mov     r0,r13
        CHECK   r0,(SVCSTACK)
        ldr     r1,=data
        stmia   r1,{r13,r14}^                           @ STM ^ : the user registers
        ldr     r0,[r1]
        CHECK   r0,(USERSTACK)
        ldr     r0,[r1,#4]
        CHECK   r0,0x14
        POOL

        SETPSR  0x00000000                              @ User mode (interrupts on : none come)
        mov     r0,pc
        and     r0,r0,#0x0C000003
        CHECK   r0,0
        mov     r0,r13
        CHECK   r0,(USERSTACK)
        SETPSR  0xFC000003                              @ In user mode only the flags change
        mov     r0,pc
        and     r0,r0,#0xFC000003
        CHECK   r0,0xF0000000
        CLEAREXC
        SETPSR  0xFC000003
uswi:   swi     0x10                                    @ Back to SVC mode
        mov     r0,pc
        and     r0,r0,#3
        CHECK   r0,3
        SETPSR  0x0C000003
        GETVEC  r0
        CHECK   r0,0x08
        GETLINK r0                             @ R14 : the next instruction, with
        bic     r0,r0,#0xFC000003                       @ the PSR as it was (user mode)
        CHECK   r0,(uswi+4)
        GETLINK r0
        and     r0,r0,#0xFC000003
        CHECK   r0,0xF0000000
        mov     r0,r13
        CHECK   r0,(SVCSTACK)
        POOL

@ ------------------------------------------------------------------- Exceptions

        SETPSR  0x0C000003
        CLEAREXC
und1:   .word   0xE6000010                              @ LDR with a register and bit 4 : undefined
        GETVEC  r0
        CHECK   r0,0x04
        GETLINK r0
        bic     r0,r0,#0xFC000003
        CHECK   r0,(und1+4)
        CLEAREXC
und2:   .word   0xEE100F10                              @ MRC p15 : no coprocessor
        GETVEC  r0
        CHECK   r0,0x04
        CLEAREXC
und3:   .word   0xED900100                              @ LDC : no coprocessor
        GETVEC  r0
        CHECK   r0,0x04

        CLEAREXC
        mov     r1,#0x04000000
        mov     r0,#0x55
adr1:   ldr     r0,[r1]                                 @ 64MB : address exception
        CHECK   r0,0x55
        GETVEC  r0
        CHECK   r0,0x14
        GETLINK r0
        bic     r0,r0,#0xFC000003
        CHECK   r0,(adr1+8)
        CLEAREXC
        stmia   r1,{r0,r1}
        GETVEC  r0
        CHECK   r0,0x14

        CLEAREXC
        ldr     r1,=ABORTS
        mov     r0,#0x55
dab1:   ldr     r0,[r1]                                 @ Data abort : R0 not loaded
        CHECK   r0,0x55
        GETVEC  r0
        CHECK   r0,0x10
        GETLINK r0
        bic     r0,r0,#0xFC000003
        CHECK   r0,(dab1+8)
        CLEAREXC
        mov     r0,#0x66
        str     r0,[r1]
        GETVEC  r0
        CHECK   r0,0x10
        CLEAREXC
        mov     r2,#0x77
        ldmia   r1,{r2,r3}                              @ LDM : registers not loaded
        CHECK   r2,0x77
        GETVEC  r0
        CHECK   r0,0x10

        CLEAREXC
        ldr     r10,=pab1
        ldr     r1,=ABORTS
        mov     pc,r1                                   @ Run where it aborts : prefetch abort
        NEVER
pab1:   GETVEC  r0
        CHECK   r0,0x0C
        GETLINK r0
        bic     r0,r0,#0xFC000003
        CHECK   r0,(ABORTS+4)
        POOL

        SETPSR  0x0C000003
        CLEAREXC
        ldr     r1,=PORT
        str     r1,[r1,#20]                             @ IRQ line up : I set, not taken
        mov     r0,r0
        GETVEC  r0
        CHECK   r0,0
        ldr     r12,=0x04000003
irq1:   teqp    r12,#0                                  @ I clear : taken before the next
        mov     r0,r0
        GETVEC  r0
        CHECK   r0,0x18
        GETLINK r0                             @ R14 : the next instruction + 4
        bic     r0,r0,#0xFC000003
        CHECK   r0,(irq1+8)
        GETLINK r0
        and     r0,r0,#0x0C000003
        CHECK   r0,0x04000003
        mov     r0,pc                                   @ and back in SVC mode, I clear
        and     r0,r0,#0x0C000003
        CHECK   r0,0x04000003

        SETPSR  0x0C000003
        CLEAREXC
        ldr     r1,=PORT
        str     r1,[r1,#28]                             @ FIQ line up : F set, not taken
        ldr     r12,=0x08000003
fiq1:   teqp    r12,#0                                  @ F clear : taken
        mov     r0,r0
        GETVEC  r0
        CHECK   r0,0x1C
        GETLINK r0
        bic     r0,r0,#0xFC000003
        CHECK   r0,(fiq1+8)
        POOL

@ ------------------------------------------------------------------- Storing over what has been fetched

pipe1:  ldr     r1,=0xE3A00055                          @ mov r0,#&55, over the next : the old one is run,
        str     r1,over1
over1:  mov     r0,#0x11
        CHECK   r0,0x11
        ldr     r0,over1                                @ but it is there
        CHECK   r0,0xE3A00055
        str     r1,over2                                @ The one after next
        mov     r0,#0x22
over2:  mov     r0,#0x33
        CHECK   r0,0x33
        str     r1,over3                                @ The third is run as it is now.
        mov     r0,#0x22
        mov     r0,#0x44
over3:  mov     r0,#0x66
        CHECK   r0,0x55
        mov     r2,r1                                   @ Two at once
        adr     r3,over4
        stmia   r3,{r1,r2}
over4:  mov     r0,#0x77
        add     r0,r0,#1
        CHECK   r0,0x78
        b       pipe2
        .ltorg
pipe2:  str     r1,over5                                @ A branch that was fetched is still taken.
over5:  b       pipe3
        NEVER
pipe3:

@ ------------------------------------------------------------------- The end

        SETPSR  0x0C000003
        ldr     r1,=PORT
        ldr     r0,=checks
        str     r0,[r1,#16]
1:      b       1b
        .ltorg

        .align  4
uservalues:
        .word   USERSTACK,0x14
data:   .space  64
