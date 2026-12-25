// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      cpuarm.h
//      Purpose :   ARM2 CPU emulation : the CPU's state, and its interface.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Written from Acorn's and VLSI's descriptions of the ARM2 (the VL86C010 data sheet, in the ARM Family Data
//      Manual). No code is from any other emulator.
//
//      It is a 26 bit ARM : R15 has the program counter (bits 2-25) and the status (bits 0-1 the mode, 26 F, 27 I,
//      28-31 V C Z N) together. There is no coprocessor, so coprocessor instructions are undefined ones, which is how
//      RISC OS's floating point emulator gets them.
//
//      An S cycle is one of the CPU's clocks, an N cycle CPUARM_NCYCLE, and an I cycle one. It is good enough to keep
//      time by, but isn't exact.
//

#pragma once
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include "common_module.h"

#define CPUARM_MODE_USR     (0)                                                     // R15's bits 0 and 1
#define CPUARM_MODE_FIQ     (1)
#define CPUARM_MODE_IRQ     (2)
#define CPUARM_MODE_SVC     (3)

#define CPUARM_PSR_MODE     (0x00000003)
#define CPUARM_PSR_F        (0x04000000)                                            // FIQ disabled
#define CPUARM_PSR_I        (0x08000000)                                            // IRQ disabled
#define CPUARM_PSR_V        (0x10000000)
#define CPUARM_PSR_C        (0x20000000)
#define CPUARM_PSR_Z        (0x40000000)
#define CPUARM_PSR_N        (0x80000000)
#define CPUARM_PSR_FLAGS    (0xF0000000)
#define CPUARM_PSR_ALL      (0xFC000003)                                            // Everything that isn't the PC
#define CPUARM_PC_MASK      (0x03FFFFFC)

#define CPUARM_VEC_RESET    (0x00)                                                  // The exceptions, in order of priority
#define CPUARM_VEC_UNDEF    (0x04)
#define CPUARM_VEC_SWI      (0x08)
#define CPUARM_VEC_PABORT   (0x0C)
#define CPUARM_VEC_DABORT   (0x10)
#define CPUARM_VEC_ADDRESS  (0x14)                                                  // An address of 64MB or more
#define CPUARM_VEC_IRQ      (0x18)
#define CPUARM_VEC_FIQ      (0x1C)

#define CPUARM_NCYCLE       (2)

//
//      The memory. Each 4K of the 64MB has an entry : where it is on the host (which must start at a multiple of 4K), with
//      these bits for who may use it. If the bit isn't there, the machine's CPUARMSlowRead() or CPUARMSlowWrite() is asked,
//      which does the chips, and says if it aborts.
//
#define CPUARM_PAGE_SHIFT   (12)
#define CPUARM_PAGE_SIZE    (1 << CPUARM_PAGE_SHIFT)
#define CPUARM_PAGES        (0x4000000 >> CPUARM_PAGE_SHIFT)
#define CPUARM_USER_READ    (0x01)
#define CPUARM_USER_WRITE   (0x02)
#define CPUARM_OS_READ      (0x04)                                                  // User mode, with MEMC's OS bit on
#define CPUARM_OS_WRITE     (0x08)
#define CPUARM_SVC_READ     (0x10)                                                  // Any other mode
#define CPUARM_SVC_WRITE    (0x20)
#define CPUARM_IS_ROM       (0x40)                                                  // Fetching from it takes cpuarm.romCycles.
extern uintptr_t cpuarmMap[CPUARM_PAGES];

typedef struct _CPUARMState {                                                       // To change the mode, use CPUARMSetR15().
    uint32_t r[16];                                                                 // R0-R14 of the current mode. r[15] isn't used.
    uint32_t pc;                                                                    // The next instruction's address
    uint32_t psr;                                                                   // R15's other bits
    uint32_t userBank[7];                                                           // R8-R14 of user mode, in another mode
    uint32_t fiqBank[7];                                                            // R8-R14 of FIQ mode, while not in it
    uint32_t irqBank[2],svcBank[2];                                                 // R13 and R14 of these, while not in them
    volatile uint8_t lines;                                                         // CPUARM_LINE_xxx
    uint32_t breakAddress[2];                                                       // The debugger's. 0xFFFFFFFF for none
    bool breakHit;                                                                  // CPUARMExecute() ended at one of them.
    bool abort;                                                                     // The machine says that this access aborts.
    bool forceUser;                                                                 // LDRT and STRT are as if in user mode.
    bool osMode;                                                                    // MEMC's OS bit
    int romCycles;                                                                  // For each instruction fetched from ROM
    uint64_t totalCycles;                                                           // Since the reset
} CPUARMSTATE;

extern CPUARMSTATE cpuarm;

#define CPUARM_LINE_IRQ     (0x01)                                                  // Levels, from the IOC
#define CPUARM_LINE_FIQ     (0x02)
#define CPUARM_LINE_STOP    (0x04)                                                  // CPUARMStopExecution() was called.
#define CPUARM_LINE_BREAK   (0x08)                                                  // There are breakpoints.

void CPUARMSetIRQ(bool asserted);
void CPUARMSetFIQ(bool asserted);
void CPUARMStopExecution(void);                                                     // End CPUARMExecute() soon.
uint32_t CPUARMGetR15(void);                                                        // The PC and PSR together
void CPUARMSetR15(uint32_t r15);                                                    // And the mode
void CPUARMSetMode(int mode);                                                       // Swaps the banked registers
uint32_t CPUARMUserRegister(int n);                                                 // User mode's Rn, whatever the mode is
void CPUARMSetUserRegister(int n,uint32_t value);

static inline void CPUARMAbort(void) { cpuarm.abort = true; }
static inline bool CPUARMPrivileged(void) { return (cpuarm.psr & CPUARM_PSR_MODE) != 0 && !cpuarm.forceUser; }

//
//      The machine has these. A word's address has bits 0 and 1 as the program gave them, as MEMC's page table uses them.
//
uint32_t CPUARMSlowRead(uint32_t address,bool isByte);
void CPUARMSlowWrite(uint32_t address,uint32_t data,bool isByte);

//
//      BBC BASIC's assembler's syntax. buffer needs 64 bytes.
//
void CPUARMDisassemble(uint32_t address,uint32_t opcode,char *buffer);

//
//      In cpuarm_execute.h, which one C file of the machine includes.
//
void CPUARMReset(void);
int CPUARMExecute(int cycles);                                                      // At least so many. Gives how many it was.
void CPUARMAddCycles(int cycles);                                                   // Something was slow.
