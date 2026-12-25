// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      cpuarm_state.c
//      Purpose :   ARM2 CPU emulation : the CPU's state, the banked registers, and the
//                  functions that set its interrupt lines (which any file can call, while
//                  it runs or not).
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#include "cpuarm.h"

uintptr_t cpuarmMap[CPUARM_PAGES];

CPUARMSTATE cpuarm = {                                                              // The one CPU.
    .breakAddress = { 0xFFFFFFFF,0xFFFFFFFF },                                      // (No breakpoints.)
    .romCycles = 1,
    .psr = CPUARM_PSR_I | CPUARM_PSR_F | CPUARM_MODE_SVC                            // (As a reset leaves it.)
};

/**
 * @brief      Set the IRQ line. It is a level : while it is asserted, and the I bit is
 *             clear, the CPU takes the IRQ exception before its next instruction. The IOC
 *             drops it when the interrupt is cleared at its source.
 *
 * @param[in]  asserted  true if an interrupt is being asked for.
 */
void CPUARMSetIRQ(bool asserted) {
    if (asserted) {
        cpuarm.lines |= CPUARM_LINE_IRQ;
    } else {
        cpuarm.lines &= ~CPUARM_LINE_IRQ;
    }
}

/**
 * @brief      Set the FIQ line : as the IRQ line, but masked by the F bit, and taken first.
 *
 * @param[in]  asserted  true if a fast interrupt is being asked for.
 */
void CPUARMSetFIQ(bool asserted) {
    if (asserted) {
        cpuarm.lines |= CPUARM_LINE_FIQ;
    } else {
        cpuarm.lines &= ~CPUARM_LINE_FIQ;
    }
}

/**
 * @brief      End CPUARMExecute() when the instruction running now has finished, so the
 *             machine gets control back early (a write that needs the machine to catch up,
 *             a breakpoint).
 */
void CPUARMStopExecution(void) {
    cpuarm.lines |= CPUARM_LINE_STOP;
}

/**
 * @brief      R15 as the program sees it : the PC of the next instruction, with the mode,
 *             the interrupt masks and the flags.
 *
 * @return     PC | PSR
 */
uint32_t CPUARMGetR15(void) {
    return cpuarm.pc | cpuarm.psr;
}

/**
 * @brief      Change mode. R8-R14 are banked : FIQ mode has its own R8-R14, IRQ and SVC
 *             their own R13 and R14, and the rest are user mode's. The current mode's are
 *             always in r[] ; the others wait in the banks.
 *
 * @param[in]  mode  The new mode, CPUARM_MODE_xxx (only bits 0-1 are used).
 */
void CPUARMSetMode(int mode) {
    int old = cpuarm.psr & CPUARM_PSR_MODE;
    mode &= CPUARM_PSR_MODE;
    if (old == mode) return;                                                        // Nothing to swap.
    //
    //      Put the old mode's registers away.
    //
    if (old == CPUARM_MODE_FIQ) {                                                   // FIQ : R8-R14 are its own.
        memcpy(cpuarm.fiqBank,&cpuarm.r[8],7 * sizeof(uint32_t));
    } else {
        memcpy(cpuarm.userBank,&cpuarm.r[8],5 * sizeof(uint32_t));                  // R8-R12 are user mode's,
        uint32_t *bank = (old == CPUARM_MODE_USR) ? &cpuarm.userBank[5] :           // and R13-R14 the mode's own.
                         (old == CPUARM_MODE_IRQ) ? cpuarm.irqBank : cpuarm.svcBank;
        bank[0] = cpuarm.r[13];bank[1] = cpuarm.r[14];
    }
    //
    //      And get the new mode's out.
    //
    if (mode == CPUARM_MODE_FIQ) {
        memcpy(&cpuarm.r[8],cpuarm.fiqBank,7 * sizeof(uint32_t));
    } else {
        memcpy(&cpuarm.r[8],cpuarm.userBank,5 * sizeof(uint32_t));
        uint32_t *bank = (mode == CPUARM_MODE_USR) ? &cpuarm.userBank[5] :
                         (mode == CPUARM_MODE_IRQ) ? cpuarm.irqBank : cpuarm.svcBank;
        cpuarm.r[13] = bank[0];cpuarm.r[14] = bank[1];
    }
    cpuarm.psr = (cpuarm.psr & ~CPUARM_PSR_MODE) | mode;
}

/**
 * @brief      Set the PC and the whole PSR, changing mode (and so the banked registers) if
 *             the mode bits say so.
 *
 * @param[in]  r15   The new R15.
 */
void CPUARMSetR15(uint32_t r15) {
    CPUARMSetMode(r15 & CPUARM_PSR_MODE);
    cpuarm.psr = r15 & CPUARM_PSR_ALL;
    cpuarm.pc = r15 & CPUARM_PC_MASK;
}

/**
 * @brief      Where user mode's Rn is now : in r[] (shared with this mode, or this is user
 *             mode) or in the user bank.
 *
 * @param[in]  n     The register, 0-14.
 *
 * @return     A pointer to it.
 */
static uint32_t *_CPUARMUserRegisterAddress(int n) {
    int mode = cpuarm.psr & CPUARM_PSR_MODE;
    if (n < 8 || mode == CPUARM_MODE_USR) return &cpuarm.r[n];                      // Not banked, or user mode now.
    if (mode == CPUARM_MODE_FIQ) return &cpuarm.userBank[n-8];                      // FIQ banks all of R8-R14.
    return (n < 13) ? &cpuarm.r[n] : &cpuarm.userBank[n-8];                         // IRQ and SVC bank only R13-R14.
}

/**
 * @brief      User mode's Rn, whatever mode the CPU is in (for LDM / STM with ^, and the
 *             debugger).
 *
 * @param[in]  n     The register, 0-14.
 *
 * @return     Its value.
 */
uint32_t CPUARMUserRegister(int n) {
    return *_CPUARMUserRegisterAddress(n);
}

/**
 * @brief      Set user mode's Rn, whatever mode the CPU is in (LDM with ^ and no PC).
 *
 * @param[in]  n      The register, 0-14.
 * @param[in]  value  Its new value.
 */
void CPUARMSetUserRegister(int n,uint32_t value) {
    *_CPUARMUserRegisterAddress(n) = value;
}
