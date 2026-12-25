// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      cpuarm_execute.h
//      Purpose :   ARM2 CPU emulation : the instructions.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Included by one C file of the machine, which also has CPUARMSlowRead() and CPUARMSlowWrite().
//
//      What the ARM2 does that later ones don't, and is done here :
//
//      -   R15 is the PC and the PSR. As the first operand (Rn), or as a base, it is the PC alone. As the second (Rm, Rs),
//          or stored, it has the PSR.
//      -   The PC is 8 ahead of the instruction. It is 12 if there is a shift by a register, or it is being stored.
//      -   With S, writing R15 writes the PSR too (only the flags, in user mode). TEQP and the like write only the PSR.
//      -   LDR into R15 is only the PC. LDM with R15 and ^ has the PSR too. Any other LDM or STM with ^ is user mode's registers.
//      -   An address of 64MB or more is an address exception.
//      -   A word from an address that isn't a multiple of 4 is rotated, so that the byte there is at the bottom.
//      -   A load or store that aborts still writes the base back. LDM loads nothing after it.
//      -   There is no SWP, unless CPUARM_SWP is 1 (for an ARM2aS, or an ARM3).
//
//      What is used all the time is in CPUARMExecute()'s own variables, so that the compiler keeps it in registers :
//
//          ip          Where the next instruction is on the host. delta makes that the ARM's address.
//          n z c v     The flags. N is bit 31 of n, Z is that z is 0, C is c (0 or 1), and V is bit 31 of v.
//          cycles      What is left
//          reading     The bit in cpuarmMap[] that a page has if it can be read now, and writing if it can be written
//
//      Anything which can change the map, the mode or an interrupt goes to "changed", which works them all out again. So
//      nothing is looked at for each instruction. The slow ones are all in one place, at the end.
//

#pragma once
#include "cpuarm.h"

#ifndef CPUARM_SWP
#define CPUARM_SWP  (0)
#endif

static int _armCycles;                                                              // Cycles left to run in this call,
static int _armAskedFor;                                                            // of these. (Both 0 between calls.)

void CPUARMAddCycles(int cycles) { _armCycles -= cycles; }

/**
 * @return     The cycles since the reset. In CPUARMExecute(), it is right when a slow access is made.
 */
static inline uint64_t CPUARMCyclesNow(void) { return cpuarm.totalCycles + (uint64_t)(int64_t)(_armAskedFor - _armCycles); }

/**
 * @brief      Reset : supervisor mode, with IRQ and FIQ off, from 0. The registers aren't cleared.
 */
void CPUARMReset(void) {
    uint32_t oldR15 = cpuarm.pc | cpuarm.psr;
    CPUARMSetMode(CPUARM_MODE_SVC);
    cpuarm.r[14] = oldR15;
    cpuarm.psr = (cpuarm.psr & CPUARM_PSR_FLAGS) | CPUARM_PSR_I | CPUARM_PSR_F | CPUARM_MODE_SVC;
    cpuarm.pc = CPUARM_VEC_RESET;
    cpuarm.lines &= ~CPUARM_LINE_STOP;
    cpuarm.abort = cpuarm.forceUser = false;
    cpuarm.totalCycles = 0;
}

/**
 * @brief      Write the PSR, as an instruction with S does to R15. In user mode only the flags change.
 */
static void KEEPINRAM(_CPUARMWritePSR)(uint32_t value) {
    if ((cpuarm.psr & CPUARM_PSR_MODE) == CPUARM_MODE_USR) {
        cpuarm.psr = (cpuarm.psr & ~CPUARM_PSR_FLAGS) | (value & CPUARM_PSR_FLAGS);
        return;
    }
    CPUARMSetMode(value & CPUARM_PSR_MODE);
    cpuarm.psr = value & CPUARM_PSR_ALL;
}

// *******************************************************************************************
//
//                                    The barrel shifter
//
// *******************************************************************************************

/**
 * @brief      Shift by an amount in the instruction. LSR #0 and ASR #0 are by 32, and ROR #0 is RRX.
 *
 * @param[in]  op       The instruction
 * @param[in]  value    Rm
 * @param[in]  carryIn  C, 0 or 1
 * @param      carry    What is shifted out. It is left alone if nothing is.
 */
static inline __attribute__((always_inline)) uint32_t _ShiftImmediate(uint32_t op,uint32_t value,uint32_t carryIn,uint32_t *carry) {
    const int amount = (op >> 7) & 31;
    switch ((op >> 5) & 3) {
        case 0:
            if (amount == 0) return value;
            *carry = (value >> (32 - amount)) & 1;
            return value << amount;
        case 1:
            if (amount == 0) { *carry = value >> 31;return 0; }
            *carry = (value >> (amount - 1)) & 1;
            return value >> amount;
        case 2:
            if (amount == 0) { *carry = value >> 31;return (uint32_t)((int32_t)value >> 31); }
            *carry = (value >> (amount - 1)) & 1;
            return (uint32_t)((int32_t)value >> amount);
        default:
            if (amount == 0) { *carry = value & 1;return (value >> 1) | (carryIn << 31); }
            *carry = (value >> (amount - 1)) & 1;
            return (value >> amount) | (value << (32 - amount));
    }
}

/**
 * @brief      Shift by the bottom byte of a register. 0 is no shift at all.
 */
static uint32_t KEEPINRAM(_ShiftRegister)(uint32_t op,uint32_t value,int amount,uint32_t *carry) {
    if (amount == 0) return value;
    switch ((op >> 5) & 3) {
        case 0:
            if (amount < 32) { *carry = (value >> (32 - amount)) & 1;return value << amount; }
            *carry = (amount == 32) ? (value & 1) : 0;
            return 0;
        case 1:
            if (amount < 32) { *carry = (value >> (amount - 1)) & 1;return value >> amount; }
            *carry = (amount == 32) ? (value >> 31) : 0;
            return 0;
        case 2:
            if (amount < 32) { *carry = (value >> (amount - 1)) & 1;return (uint32_t)((int32_t)value >> amount); }
            *carry = value >> 31;
            return (uint32_t)((int32_t)value >> 31);
        default:
            amount &= 31;
            if (amount == 0) { *carry = value >> 31;return value; }
            *carry = (value >> (amount - 1)) & 1;
            return (value >> amount) | (value << (32 - amount));
    }
}

// *******************************************************************************************
//
//                                      Running
//
// *******************************************************************************************

#define LIKELY(x)       __builtin_expect(!!(x),1)
#define UNLIKELY(x)     __builtin_expect(!!(x),0)

#define PC_NEXT         ((uint32_t)((uintptr_t)ip + delta))                         // This instruction's address + 4
#define PSR_NOW         ((n & 0x80000000) | ((z == 0) ? CPUARM_PSR_Z : 0) | (c << 29) | ((v >> 31) << 28) | psr)
#define PUT_FLAGS()     { cpuarm.psr = PSR_NOW; }
#define GET_FLAGS()     { const uint32_t _p = cpuarm.psr; n = _p;z = ~_p & CPUARM_PSR_Z;c = (_p >> 29) & 1;v = _p << 3;psr = _p & ~CPUARM_PSR_FLAGS; }

#define RN              (((op >> 16) & 15) == 15 ? (PC_NEXT + 4) & CPUARM_PC_MASK : r[(op >> 16) & 15])
#define RM              ((op & 15) == 15 ? (PC_NEXT + 4) | PSR_NOW : r[op & 15])

#define JUMP(address) \
    { const uint32_t _t = (address) & CPUARM_PC_MASK; \
      if (LIKELY(((_t ^ page) >> CPUARM_PAGE_SHIFT) == 0)) { ip = (const uint32_t *)((uintptr_t)_t - delta);goto next; } \
      target = _t;goto newPage; }

#define EXCEPTION(v_,mode_,link_) { vector = (v_);newMode = (mode_);link = (link_);goto exception; }

//
//      The second operand. carry is the shifter's, and only used with S.
//
#define OPERAND_IMMEDIATE() \
    uint32_t b = op & 0xFF,carry = c;const int rotate = (op >> 7) & 0x1E; \
    if (rotate != 0) { b = (b >> rotate) | (b << (32 - rotate));carry = b >> 31; } \
    const uint32_t a = RN;

#define OPERAND_REGISTER() \
    if (UNLIKELY((op & 0x90) == 0x90)) goto multiply; \
    uint32_t a,b,carry = c; \
    if (LIKELY(!(op & 0x10))) { \
        a = RN;b = RM; \
        if (op & 0xFE0) b = _ShiftImmediate(op,b,c,&carry); \
    } else { \
        const uint32_t pc12 = PC_NEXT + 8;const int rn = (op >> 16) & 15,rm = op & 15,rs = (op >> 8) & 15; \
        cycles--; \
        a = (rn == 15) ? pc12 & CPUARM_PC_MASK : r[rn]; \
        b = _ShiftRegister(op,(rm == 15) ? pc12 | PSR_NOW : r[rm],((rs == 15) ? pc12 | PSR_NOW : r[rs]) & 0xFF,&carry); \
    }

#define FINISH          { const int rd = (op >> 12) & 15; if (UNLIKELY(rd == 15)) { cycles -= 1 + CPUARM_NCYCLE;JUMP(result); } r[rd] = result;goto next; }
#define FINISH_S(SET)   { const int rd = (op >> 12) & 15; if (UNLIKELY(rd == 15)) { cycles -= 1 + CPUARM_NCYCLE;target = result;goto writeR15; } \
                          r[rd] = result; SET; n = z = result;goto next; }
#define FINISH_TEST(SET) { if (UNLIKELY(((op >> 12) & 15) == 15)) { target = PC_NEXT;link = result;goto writePSR; } SET; n = z = result;goto next; }

#define LOGIC           c = carry
#define SUBTRACT(x,y)   { c = (x) >= (y);v = ((x) ^ (y)) & ((x) ^ result); }
#define ADDED           { c = result < a;v = ~(a ^ b) & (a ^ result); }

//
//      Each operation, without S and then with it.
//
#define BOTH(code,OPERAND,CALCULATE,SET) \
        case (code):     { OPERAND() const uint32_t result = CALCULATE;(void)carry;(void)a;FINISH } \
        case (code) | 1: { OPERAND() const uint32_t result = CALCULATE;(void)carry;(void)a;FINISH_S(SET) }
#define TEST(code,OPERAND,CALCULATE,SET) \
        case (code) | 1: { OPERAND() const uint32_t result = CALCULATE;(void)carry;FINISH_TEST(SET) }
#define WITH_CARRY(code,OPERAND,X,Y,CHANGED) \
        case (code):     { OPERAND() const uint32_t result = (X) + (Y) + c;(void)carry;FINISH } \
        case (code) | 1: { OPERAND() const uint64_t wide = (uint64_t)(X) + (uint32_t)(Y) + c;const uint32_t result = (uint32_t)wide; \
                           (void)carry;FINISH_S({ v = (CHANGED) & ((X) ^ result);c = (uint32_t)(wide >> 32); }) }

#define DATA_PROCESSING(at,OPERAND) \
        BOTH((at) + 0x00,OPERAND,a & b,LOGIC) \
        BOTH((at) + 0x02,OPERAND,a ^ b,LOGIC) \
        BOTH((at) + 0x04,OPERAND,a - b,SUBTRACT(a,b)) \
        BOTH((at) + 0x06,OPERAND,b - a,SUBTRACT(b,a)) \
        BOTH((at) + 0x08,OPERAND,a + b,ADDED) \
        WITH_CARRY((at) + 0x0A,OPERAND,a,b,~(a ^ b)) \
        WITH_CARRY((at) + 0x0C,OPERAND,a,~b,a ^ b) \
        WITH_CARRY((at) + 0x0E,OPERAND,b,~a,a ^ b) \
        TEST((at) + 0x10,OPERAND,a & b,LOGIC) \
        TEST((at) + 0x12,OPERAND,a ^ b,LOGIC) \
        TEST((at) + 0x14,OPERAND,a - b,SUBTRACT(a,b)) \
        TEST((at) + 0x16,OPERAND,a + b,ADDED) \
        BOTH((at) + 0x18,OPERAND,a | b,LOGIC) \
        BOTH((at) + 0x1A,OPERAND,b,LOGIC) \
        BOTH((at) + 0x1C,OPERAND,a & ~b,LOGIC) \
        BOTH((at) + 0x1E,OPERAND,~b,LOGIC)

//
//      LDR and STR. Bits 20 to 24 are load, write back, byte, up and pre. The four kinds have a case each.
//
#define ADDRESS_OF_SINGLE(OFFSET) \
    const uint32_t base = RN,offset = OFFSET; \
    moved = (op & 0x00800000) ? base + offset : base - offset; \
    address = (op & 0x01000000) ? moved : base; \
    const uintptr_t entry = LIKELY(address < 0x4000000) ? cpuarmMap[address >> CPUARM_PAGE_SHIFT] : 0;

#define WRITE_BACK      { if ((op & 0x01200000) != 0x01000000) { const int rn = (op >> 16) & 15; if (rn != 15) r[rn] = moved; } }
#define IS_AS_USER      ((op & 0x01200000) == 0x00200000)                           // LDRT and STRT
#define ON_HOST         ((entry & ~(uintptr_t)(CPUARM_PAGE_SIZE - 1)) + (address & (CPUARM_PAGE_SIZE - 1)))

#define LOAD_WORD(OFFSET) { \
    ADDRESS_OF_SINGLE(OFFSET) \
    if (UNLIKELY(!(entry & reading) || IS_AS_USER)) goto slowSingle; \
    uint32_t value = *(const uint32_t *)(ON_HOST & ~(uintptr_t)3); \
    const int turn = (address & 3) * 8; \
    if (UNLIKELY(turn != 0)) value = (value >> turn) | (value << (32 - turn)); \
    cycles -= CPUARM_NCYCLE + 1; \
    WRITE_BACK \
    const int rd = (op >> 12) & 15; \
    if (UNLIKELY(rd == 15)) { cycles -= 1 + CPUARM_NCYCLE;JUMP(value); } \
    r[rd] = value;goto next; }

#define LOAD_BYTE(OFFSET) { \
    ADDRESS_OF_SINGLE(OFFSET) \
    if (UNLIKELY(!(entry & reading) || IS_AS_USER)) goto slowSingle; \
    const uint32_t value = *(const uint8_t *)ON_HOST; \
    cycles -= CPUARM_NCYCLE + 1; \
    WRITE_BACK \
    const int rd = (op >> 12) & 15; \
    if (UNLIKELY(rd == 15)) { cycles -= 1 + CPUARM_NCYCLE;JUMP(value); } \
    r[rd] = value;goto next; }

#define STORE(OFFSET,PUT) { \
    ADDRESS_OF_SINGLE(OFFSET) \
    if (UNLIKELY(!(entry & writing) || IS_AS_USER)) goto slowSingle; \
    const int rd = (op >> 12) & 15; \
    const uint32_t value = (rd == 15) ? (PC_NEXT + 8) | PSR_NOW : r[rd]; \
    PUT; \
    cycles -= 2 * CPUARM_NCYCLE - 1; \
    WRITE_BACK \
    goto next; }

#define PUT_WORD        *(uint32_t *)(ON_HOST & ~(uintptr_t)3) = value
#define PUT_BYTE        *(uint8_t *)ON_HOST = value
#define BY_NUMBER       (op & 0xFFF)
#define BY_REGISTER     ({ uint32_t _o = RM,_c = c; if (op & 0xFE0) _o = _ShiftImmediate(op,_o,c,&_c); _o; })

#define FOUR(x)         case (x) + 0x00: case (x) + 0x02: case (x) + 0x08: case (x) + 0x0A
#define EIGHT(x)        FOUR(x): FOUR((x) + 0x10)                                   // Write back, up and pre

/**
 * @brief      Run at least so many cycles, or until CPUARMStopExecution(), or a breakpoint.
 *
 * @return     How many it was
 */
int KEEPINRAM(CPUARMExecute)(int count) {
    uint32_t *const r = cpuarm.r;
    const uint32_t *ip = NULL;
    uintptr_t delta = 0,reading,writing;
    uint32_t op,n,z,c,v,psr,page = 0,target = cpuarm.pc,address,moved,vector,link;
    int cycles = count,newMode,fetchCycles = 1;

    _armCycles = _armAskedFor = count;
    cpuarm.breakHit = false;
    if (UNLIKELY(cpuarm.lines & CPUARM_LINE_BREAK) && (cpuarm.pc == cpuarm.breakAddress[0] || cpuarm.pc == cpuarm.breakAddress[1])) {
        cpuarm.breakHit = true;_armCycles = _armAskedFor = 0;return 0;              // (With these it runs one at a time.)
    }
    GET_FLAGS();

changed:                                                                            // The next is at target.
    switch (psr & CPUARM_PSR_MODE) {
        case CPUARM_MODE_USR:
            reading = cpuarm.osMode ? CPUARM_OS_READ : CPUARM_USER_READ;writing = cpuarm.osMode ? CPUARM_OS_WRITE : CPUARM_USER_WRITE;break;
        default:
            reading = CPUARM_SVC_READ;writing = CPUARM_SVC_WRITE;break;
    }
    if (UNLIKELY(cpuarm.lines != 0)) {
        if (cpuarm.lines & CPUARM_LINE_STOP) { cpuarm.lines &= ~CPUARM_LINE_STOP;goto stopped; }
        if (cycles > 0 && (cpuarm.lines & CPUARM_LINE_FIQ) && !(psr & CPUARM_PSR_F)) EXCEPTION(CPUARM_VEC_FIQ,CPUARM_MODE_FIQ,target + 4)
        if (cycles > 0 && (cpuarm.lines & CPUARM_LINE_IRQ) && !(psr & CPUARM_PSR_I)) EXCEPTION(CPUARM_VEC_IRQ,CPUARM_MODE_IRQ,target + 4)
    }

newPage:
    target &= CPUARM_PC_MASK;
    if (cycles <= 0) goto stopped;
    {
        const uintptr_t entry = cpuarmMap[target >> CPUARM_PAGE_SHIFT];
        if (UNLIKELY(!(entry & reading))) { cycles--;EXCEPTION(CPUARM_VEC_PABORT,CPUARM_MODE_SVC,target + 4) }
        page = target & ~(CPUARM_PAGE_SIZE - 1);
        delta = (uintptr_t)page - (entry & ~(uintptr_t)(CPUARM_PAGE_SIZE - 1));
        ip = (const uint32_t *)((uintptr_t)target - delta);
        fetchCycles = (entry & CPUARM_IS_ROM) ? cpuarm.romCycles : 1;
    }
    goto fetch;

next:
    if (UNLIKELY(cycles <= 0)) { target = PC_NEXT & CPUARM_PC_MASK;goto stopped; }
    if (UNLIKELY(((uintptr_t)ip & (CPUARM_PAGE_SIZE - 1)) == 0)) { target = PC_NEXT;goto newPage; }
fetch:
    op = *ip++;
    cycles -= fetchCycles;
    if ((op >> 28) != 14) {
        bool pass;
        switch (op >> 28) {
            case 0x0: pass = z == 0;break;                                          // EQ
            case 0x1: pass = z != 0;break;                                          // NE
            case 0x2: pass = c;break;                                               // CS
            case 0x3: pass = !c;break;                                              // CC
            case 0x4: pass = n >> 31;break;                                         // MI
            case 0x5: pass = !(n >> 31);break;                                      // PL
            case 0x6: pass = v >> 31;break;                                         // VS
            case 0x7: pass = !(v >> 31);break;                                      // VC
            case 0x8: pass = c && z != 0;break;                                     // HI
            case 0x9: pass = !c || z == 0;break;                                    // LS
            case 0xA: pass = (int32_t)(n ^ v) >= 0;break;                           // GE
            case 0xB: pass = (int32_t)(n ^ v) < 0;break;                            // LT
            case 0xC: pass = z != 0 && (int32_t)(n ^ v) >= 0;break;                 // GT
            case 0xD: pass = z == 0 || (int32_t)(n ^ v) < 0;break;                  // LE
            default:  pass = false;break;                                           // NV
        }
        if (!pass) goto next;
    }
    switch ((op >> 20) & 0xFF) {
        DATA_PROCESSING(0x00,OPERAND_REGISTER)
        DATA_PROCESSING(0x20,OPERAND_IMMEDIATE)
        case 0x10: case 0x12: case 0x14: case 0x16:                                 // TST and so on without S are nothing, or SWP
            if ((op & 0x90) == 0x90) goto multiply;
            if (op & 0x10) cycles--;
            goto next;
        case 0x30: case 0x32: case 0x34: case 0x36:
            goto next;

        EIGHT(0x40): STORE(BY_NUMBER,PUT_WORD)
        EIGHT(0x41): LOAD_WORD(BY_NUMBER)
        EIGHT(0x44): STORE(BY_NUMBER,PUT_BYTE)
        EIGHT(0x45): LOAD_BYTE(BY_NUMBER)
        EIGHT(0x60): if (UNLIKELY(op & 0x10)) goto undefined; STORE(BY_REGISTER,PUT_WORD)
        EIGHT(0x61): if (UNLIKELY(op & 0x10)) goto undefined; LOAD_WORD(BY_REGISTER)
        EIGHT(0x64): if (UNLIKELY(op & 0x10)) goto undefined; STORE(BY_REGISTER,PUT_BYTE)
        EIGHT(0x65): if (UNLIKELY(op & 0x10)) goto undefined; LOAD_BYTE(BY_REGISTER)

        case 0x80 ... 0x9F: {                                                       // LDM and STM
            const uint32_t base = RN;
            const int registers = __builtin_popcount(op & 0xFFFF);
            const bool isUp = (op & 0x00800000) != 0;
            moved = isUp ? base + registers * 4 : base - registers * 4;
            address = isUp ? base : moved;                                          // The lowest, whichever way it goes
            if (((op & 0x01000000) != 0) == isUp) address += 4;
            const uintptr_t entry = LIKELY(address < 0x4000000) ? cpuarmMap[address >> CPUARM_PAGE_SHIFT] : 0;
            if (UNLIKELY(registers == 0 || (op & 0x00400000) || !(entry & ((op & 0x00100000) ? reading : writing)) ||
                         (address & (CPUARM_PAGE_SIZE - 1)) + registers * 4 > CPUARM_PAGE_SIZE)) goto slowBlock;
            const int rn = (op >> 16) & 15;
            uint32_t *m = (uint32_t *)(ON_HOST & ~(uintptr_t)3),*to = r;
            uint32_t list = op & 0x7FFF;
            if (op & 0x00100000) {
                cycles -= registers + CPUARM_NCYCLE;
                if ((op & 0x00200000) && rn != 15) r[rn] = moved;                   // First, as the base may be loaded
                for (;list != 0;list >>= 1,to++) if (list & 1) *to = *m++;
                if (op & 0x8000) { cycles -= 1 + CPUARM_NCYCLE;JUMP(*m); }
            } else {
                cycles -= registers + 2 * CPUARM_NCYCLE - 2;
                bool isFirst = (op & 0x00200000) && rn != 15;                       // The base is written after the first is stored.
                for (;list != 0;list >>= 1,to++) if (list & 1) {
                    *m++ = *to;
                    if (UNLIKELY(isFirst)) { r[rn] = moved;isFirst = false; }
                }
                if (op & 0x8000) *m = (PC_NEXT + 8) | PSR_NOW;
                if (UNLIKELY(isFirst)) r[rn] = moved;
            }
            goto next;
        }
        case 0xB0 ... 0xBF:                                                         // BL
            r[14] = (PC_NEXT & CPUARM_PC_MASK) | PSR_NOW;
            __attribute__((fallthrough));
        case 0xA0 ... 0xAF:                                                         // B
            cycles -= 1 + CPUARM_NCYCLE;
            JUMP(PC_NEXT + 4 + (uint32_t)((int32_t)(op << 8) >> 6))
        case 0xF0 ... 0xFF:
            EXCEPTION(CPUARM_VEC_SWI,CPUARM_MODE_SVC,PC_NEXT)
        default:
            goto undefined;
    }

multiply:                                                                           // MUL, MLA, and what isn't anything
    if (UNLIKELY((op & 0x0FC000F0) != 0x00000090)) {
        if (CPUARM_SWP && (op & 0x0FB00FF0) == 0x01000090) goto swap;
        goto undefined;
    }
    {
        const int rd = (op >> 16) & 15,rn = (op >> 12) & 15,rs = (op >> 8) & 15;
        const uint32_t vs = (rs == 15) ? (PC_NEXT + 4) | PSR_NOW : r[rs];
        uint32_t result = RM * vs;
        if (op & 0x00200000) result += (rn == 15) ? (PC_NEXT + 4) | PSR_NOW : r[rn];
        const int steps = (vs < 4) ? 1 : (33 - __builtin_clz(vs)) / 2;              // A cycle for each two bits of Rs
        cycles -= (steps > 16) ? 16 : steps;
        if (rd != 15) r[rd] = result;
        if (op & 0x00100000) n = z = result;
        goto next;
    }

// ------------------------------------------------------------------------------------------------------------------
//      From here on is seldom run.
// ------------------------------------------------------------------------------------------------------------------

undefined:
    EXCEPTION(CPUARM_VEC_UNDEF,CPUARM_MODE_SVC,PC_NEXT)

exception:                                                                          // vector, newMode and link are set.
    PUT_FLAGS();
    link = (link & CPUARM_PC_MASK) | cpuarm.psr;
    CPUARMSetMode(newMode);
    r[14] = link;
    cpuarm.psr |= CPUARM_PSR_I | ((vector == CPUARM_VEC_FIQ) ? CPUARM_PSR_F : 0);
    psr = cpuarm.psr & ~CPUARM_PSR_FLAGS;
    cycles -= 2 + CPUARM_NCYCLE;
    target = vector;
    goto changed;

writeR15:                                                                           // target is all of R15.
    link = target;
writePSR:                                                                           // And link here is the PSR.
    PUT_FLAGS();
    _CPUARMWritePSR(link);
    GET_FLAGS();
    goto changed;

slowSingle: {                                                                       // address and moved are set.
        const int rd = (op >> 12) & 15;
        const bool isLoad = (op & 0x00100000) != 0,isByte = (op & 0x00400000) != 0;
        if (address >= 0x4000000) { cycles -= CPUARM_NCYCLE;EXCEPTION(CPUARM_VEC_ADDRESS,CPUARM_MODE_SVC,PC_NEXT + 4) }
        uint32_t value = (rd == 15) ? (PC_NEXT + 8) | PSR_NOW : r[rd];
        PUT_FLAGS();
        cpuarm.pc = PC_NEXT;cpuarm.abort = false;cpuarm.forceUser = IS_AS_USER;
        cycles -= isLoad ? CPUARM_NCYCLE + 1 : 2 * CPUARM_NCYCLE - 1;
        _armCycles = cycles;
        if (isLoad) {
            value = CPUARMSlowRead(address,isByte);
            const int turn = isByte ? 0 : (address & 3) * 8;
            if (turn != 0) value = (value >> turn) | (value << (32 - turn));
        } else CPUARMSlowWrite(address,value,isByte);
        cycles = _armCycles;
        cpuarm.forceUser = false;
        WRITE_BACK
        if (cpuarm.abort) { cpuarm.abort = false;EXCEPTION(CPUARM_VEC_DABORT,CPUARM_MODE_SVC,PC_NEXT + 4) }
        target = PC_NEXT;
        if (isLoad && rd == 15) { target = value;cycles -= 1 + CPUARM_NCYCLE; }
        else if (isLoad) r[rd] = value;
        goto changed;
    }

slowBlock: {                                                                        // The same
        const int rn = (op >> 16) & 15;
        const bool isLoad = (op & 0x00100000) != 0,isHat = (op & 0x00400000) != 0;
        bool writesBack = (op & 0x00200000) && rn != 15,isAborted = false;
        uint32_t list = op & 0xFFFF;
        if (list == 0) {                                                            // It moves R15, and the base by 64.
            list = 0x8000;
            const uint32_t base = RN;
            const bool isUp = (op & 0x00800000) != 0;
            moved = isUp ? base + 0x40 : base - 0x40;
            address = (isUp ? base : moved) + ((((op & 0x01000000) != 0) == isUp) ? 4 : 0);
        }
        if (address >= 0x4000000) { cycles -= CPUARM_NCYCLE;EXCEPTION(CPUARM_VEC_ADDRESS,CPUARM_MODE_SVC,PC_NEXT + 4) }
        const int registers = __builtin_popcount(list);
        const bool isUserBank = isHat && !(isLoad && (list & 0x8000));
        const uint32_t pc = PC_NEXT;
        PUT_FLAGS();
        cpuarm.pc = pc;cpuarm.abort = false;
        cycles -= isLoad ? registers + CPUARM_NCYCLE : registers + 2 * CPUARM_NCYCLE - 2;
        _armCycles = cycles;
        target = pc;
        if (isLoad && writesBack) { r[rn] = moved;writesBack = false; }
        uint32_t newR15 = 0;
        for (int i = 0;i < 16;i++) {
            if (!(list & (1 << i))) continue;
            const uint32_t at = address & 0x3FFFFFC;
            const uintptr_t entry = cpuarmMap[at >> CPUARM_PAGE_SHIFT];
            uint32_t *m = (uint32_t *)((entry & ~(uintptr_t)(CPUARM_PAGE_SIZE - 1)) + (at & (CPUARM_PAGE_SIZE - 1)));
            address += 4;
            if (isLoad) {
                const uint32_t value = (entry & reading) ? *m : CPUARMSlowRead(at,false);
                if (cpuarm.abort) isAborted = true;
                if (isAborted) continue;                                            // No more are loaded.
                if (i == 15) newR15 = value; else if (isUserBank) CPUARMSetUserRegister(i,value); else r[i] = value;
            } else {
                const uint32_t value = (i == 15) ? (pc + 8) | cpuarm.psr : isUserBank ? CPUARMUserRegister(i) : r[i];
                if (entry & writing) *m = value; else CPUARMSlowWrite(at,value,false);
                if (cpuarm.abort) isAborted = true;
                if (writesBack) { r[rn] = moved;writesBack = false; }
            }
        }
        cycles = _armCycles;
        if (isAborted) { cpuarm.abort = false;EXCEPTION(CPUARM_VEC_DABORT,CPUARM_MODE_SVC,pc + 4) }
        if (isLoad && (list & 0x8000)) {
            cycles -= 1 + CPUARM_NCYCLE;
            target = newR15;
            if (isHat) goto writeR15;
        }
        goto changed;
    }

swap: {                                                                             // SWP and SWPB
        const int rd = (op >> 12) & 15;
        const bool isByte = (op & 0x00400000) != 0;
        address = RN;
        cycles -= 2 * CPUARM_NCYCLE + 1;
        if (address >= 0x4000000) EXCEPTION(CPUARM_VEC_ADDRESS,CPUARM_MODE_SVC,PC_NEXT + 4)
        const uint32_t store = ((op & 15) == 15) ? (PC_NEXT + 8) | PSR_NOW : r[op & 15];
        const uintptr_t entry = cpuarmMap[address >> CPUARM_PAGE_SHIFT];
        PUT_FLAGS();
        cpuarm.pc = PC_NEXT;cpuarm.abort = false;
        _armCycles = cycles;
        uint32_t value = (entry & reading) ? (isByte ? *(uint8_t *)ON_HOST : *(uint32_t *)(ON_HOST & ~(uintptr_t)3)) : CPUARMSlowRead(address,isByte);
        const int turn = isByte ? 0 : (address & 3) * 8;
        if (turn != 0) value = (value >> turn) | (value << (32 - turn));
        if (!cpuarm.abort) {
            if (!(entry & writing)) CPUARMSlowWrite(address & (isByte ? ~0 : ~3),store,isByte);
            else if (isByte) *(uint8_t *)ON_HOST = store;
            else *(uint32_t *)(ON_HOST & ~(uintptr_t)3) = store;
        }
        cycles = _armCycles;
        if (cpuarm.abort) { cpuarm.abort = false;EXCEPTION(CPUARM_VEC_DABORT,CPUARM_MODE_SVC,PC_NEXT + 4) }
        if (rd != 15) r[rd] = value;
        target = PC_NEXT;
        goto changed;
    }

stopped:
    PUT_FLAGS();
    cpuarm.pc = target & CPUARM_PC_MASK;
    const int run = count - cycles;
    cpuarm.totalCycles += run;
    _armCycles = _armAskedFor = 0;
    return run;
}
