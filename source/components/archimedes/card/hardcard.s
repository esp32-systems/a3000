@ *******************************************************************************************
@ *******************************************************************************************
@
@       Name :      hardcard.s
@       Purpose :   What is in the hard disk card's ROM : a RISC OS module
@       Date :      26th December 2026
@       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
@
@ *******************************************************************************************
@ *******************************************************************************************
@
@       RISC OS 3's ADFS sends out service call $10801 to find an IDE controller on a card. This answers it. See arc_ide.c.
@       A card's modules are started after the ROM's, so ADFS has already asked : at the end of the reset it is started again.
@       source/scripts/hardcard.py makes arc_card.h from it.
@
        .arm
        .syntax unified
start:  .word   0                                                   @ Not an application
        .word   0                                                   @ Nothing to start, or to end
        .word   0
        .word   service - start
        .word   title - start
        .word   help - start
        .word   0                                                   @ No commands
service:
        str     r0,[sp,#-4]!
        ldr     r0,wanted
        teq     r1,r0
        ldr     r0,[sp],#4
        bne     other
        mov     r1,#0                                               @ Claimed
        ldr     r2,registers
        ldr     r3,status
        mov     r4,#1                                               @ The interrupt's bit in it
        ldr     r5,status
        mov     r6,#0
        mov     r7,#0                                               @ ADFS has its own routines for the data.
        mov     r8,#0
        movs    pc,lr
other:  teq     r1,#0x27                                            @ The end of a reset
        movsne  pc,lr
        stmfd   sp!,{r0-r3,lr}
        mov     r0,#3                                               @ Start it again
        adr     r1,adfs
        svc     0x2001E                                             @ XOS_Module
        ldmfd   sp!,{r0-r3,pc}^
wanted: .word   0x10801
registers:
        .word   0x3002000
status: .word   0x3240000
title:  .asciz  "HardCard"
adfs:   .asciz  "ADFS"
help:   .asciz  "HardCard\t1.00 (26 Dec 2026)"
        .align  2
