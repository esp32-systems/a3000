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
//      -   The next two instructions have been fetched already. So one that is stored over is still run as it was, the first time.
//          Elite writes over its next instruction, to run away from anyone who copies what it does.
//      -   There is no SWP, unless CPUARM_SWP is 1 (for an ARM2aS, or an ARM3).
//
//      What is used all the time is in CPUARMExecute()'s own variables, so that the compiler keeps it in registers :
//
//          ip          Where the next instruction is on the host. delta makes that the ARM's address.
//          n z c v     The flags. N is bit 31 of n, Z is that z is 0, C is c (0 or 1), and V is bit 31 of v.
//          cycles      What is left
//          reading     The bit in cpuarmMap[] that a page has if it can be read now, and writing if it can be written
//
//      Each kind of instruction has its own code, for each kind of operand, and a table has where. Its index is bits 20 to 27
//      and 4 to 7 of the instruction, which are all that say what it is. One that has a condition goes by another table first.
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

//
//      Is what is stored, at address, over either of the next two instructions ? Then they are run from fetched[], as they
//      were. No page is NO_PAGE, so any jump from there finds its page again.
//
#define IS_OVER_NEXT(size)  (PC_NEXT + 4 - (address & ~3u) < (uint32_t)(size) + 4)
#define KEEP_FETCHED()      { fetchedCount = (pageEnd - ip < 2) ? (int)(pageEnd - ip) : 2; \
                              for (int _i = 0;_i < fetchedCount;_i++) fetched[_i] = ip[_i]; }
#define NO_PAGE             (0xFFFFFFFF)

#define EXCEPTION(v_,mode_,link_) { vector = (v_);newMode = (mode_);link = (link_);goto exception; }

//
//      The second operand. carry is the shifter's, and only used with S.
//
#define OPERAND_IMMEDIATE \
    uint32_t b = op & 0xFF,carry = c;const int rotate = (op >> 7) & 0x1E; \
    if (rotate != 0) { b = (b >> rotate) | (b << (32 - rotate));carry = b >> 31; } \
    const uint32_t a = RN;

#define OPERAND_LSL \
    const uint32_t a = RN;uint32_t b = RM,carry = c;const int amount = (op >> 7) & 31; \
    if (IS_LOGIC && amount != 0) carry = (b >> (32 - amount)) & 1; \
    b <<= amount;

#define OPERAND_RIGHT \
    const uint32_t a = RN;uint32_t b = RM,carry = c; \
    b = _ShiftImmediate(op,b,c,&carry);

#define OPERAND_BY_REGISTER \
    uint32_t carry = c;const uint32_t pc12 = PC_NEXT + 8;const int rn = (op >> 16) & 15,rm = op & 15,rs = (op >> 8) & 15; \
    cycles--; \
    const uint32_t a = (rn == 15) ? pc12 & CPUARM_PC_MASK : r[rn]; \
    const uint32_t b = _ShiftRegister(op,(rm == 15) ? pc12 | PSR_NOW : r[rm],((rs == 15) ? pc12 | PSR_NOW : r[rs]) & 0xFF,&carry);

//
//      What is done with it, without S and then with it. TST and so on only have the second.
//
#define FINISH          { const int rd = (op >> 12) & 15; if (UNLIKELY(rd == 15)) { cycles -= 1 + CPUARM_NCYCLE;JUMP(result); } r[rd] = result;goto next; }
#define FINISH_S(SET)   { const int rd = (op >> 12) & 15; if (UNLIKELY(rd == 15)) { cycles -= 1 + CPUARM_NCYCLE;target = result;goto writeR15; } \
                          r[rd] = result; SET; n = z = result;goto next; }
#define FINISH_TEST(SET) { if (UNLIKELY(((op >> 12) & 15) == 15)) { target = PC_NEXT;link = result;goto writePSR; } SET; n = z = result;goto next; }

#define LOGIC           c = carry
#define SUBTRACT(x,y)   { c = (x) >= (y);v = ((x) ^ (y)) & ((x) ^ result); }
#define ADDED           { c = result < a;v = ~(a ^ b) & (a ^ result); }

#define FOUR_KINDS(at,DO,...) \
    lsl_##at:   { OPERAND_LSL DO(__VA_ARGS__) } \
    right_##at: { OPERAND_RIGHT DO(__VA_ARGS__) } \
    byReg_##at: { OPERAND_BY_REGISTER DO(__VA_ARGS__) } \
    imm_##at:   { OPERAND_IMMEDIATE DO(__VA_ARGS__) }

#define DO_PLAIN(CALCULATE)             const uint32_t result = CALCULATE;(void)carry;(void)a;FINISH
#define DO_S(CALCULATE,SET)             const uint32_t result = CALCULATE;(void)carry;(void)a;FINISH_S(SET)
#define DO_TEST(CALCULATE,SET)          const uint32_t result = CALCULATE;(void)carry;FINISH_TEST(SET)
#define DO_CARRY(X,Y,CHANGED)           const uint32_t result = (X) + (Y) + c;(void)carry;FINISH
#define DO_CARRY_S(X,Y,CHANGED)         const uint64_t wide = (uint64_t)(X) + (uint32_t)(Y) + c;const uint32_t result = (uint32_t)wide; \
                                        (void)carry;FINISH_S({ v = (CHANGED) & ((X) ^ result);c = (uint32_t)(wide >> 32); })

//
//      Their places in the table
//
#define AT_KINDS(at) \
    [0x##at * 16] = &&lsl_##at,[0x##at * 16 + 8] = &&lsl_##at,[0x##at * 16 + 2] = &&right_##at,[0x##at * 16 + 4] = &&right_##at, \
    [0x##at * 16 + 6] = &&right_##at,[0x##at * 16 + 10] = &&right_##at,[0x##at * 16 + 12] = &&right_##at,[0x##at * 16 + 14] = &&right_##at, \
    [0x##at * 16 + 1] = &&byReg_##at,[0x##at * 16 + 3] = &&byReg_##at,[0x##at * 16 + 5] = &&byReg_##at,[0x##at * 16 + 7] = &&byReg_##at, \
    AT_MULTIPLY(at),[0x##at * 16 + 0x200 ... 0x##at * 16 + 0x20F] = &&imm_##at
#define AT_MULTIPLY(at) \
    [0x##at * 16 + 9] = &&multiply,[0x##at * 16 + 11] = &&multiply,[0x##at * 16 + 13] = &&multiply,[0x##at * 16 + 15] = &&multiply
#define AT_NOTHING(at) \
    [0x##at * 16 ... 0x##at * 16 + 8] = &&nothing,[0x##at * 16 + 10] = &&nothing,[0x##at * 16 + 12] = &&nothing,[0x##at * 16 + 14] = &&nothing, \
    AT_MULTIPLY(at),[0x##at * 16 + 0x200 ... 0x##at * 16 + 0x20F] = &&next

//
//      LDR and STR. WHAT is bits 20 to 24 : load, write back, byte, up and pre. Each of the 32 has its own code.
//
#define SINGLE_ADDRESS(WHAT,OFFSET) \
    const uint32_t base = RN,offset = OFFSET; \
    moved = ((WHAT) & 8) ? base + offset : base - offset; \
    address = ((WHAT) & 16) ? moved : base; \
    const uintptr_t entry = LIKELY(address < 0x4000000) ? cpuarmMap[address >> CPUARM_PAGE_SHIFT] : 0;

#define WRITE_BACK      { if ((op & 0x01200000) != 0x01000000) { const int rn = (op >> 16) & 15; if (rn != 15) r[rn] = moved; } }
#define IS_AS_USER      ((op & 0x01200000) == 0x00200000)                           // LDRT and STRT
#define ON_HOST         ((entry & ~(uintptr_t)(CPUARM_PAGE_SIZE - 1)) + (address & (CPUARM_PAGE_SIZE - 1)))

#define SINGLE(WHAT,OFFSET) { \
    SINGLE_ADDRESS(WHAT,OFFSET) \
    if (((WHAT) & 0x12) == 0x02 || UNLIKELY(!(entry & (((WHAT) & 1) ? reading : writing)))) goto slowSingle; \
    const int rd = (op >> 12) & 15; \
    if ((WHAT) & 1) { \
        uint32_t value; \
        if ((WHAT) & 4) value = *(const uint8_t *)ON_HOST; \
        else { \
            value = *(const uint32_t *)(ON_HOST & ~(uintptr_t)3); \
            const int turn = (address & 3) * 8; \
            if (UNLIKELY(turn != 0)) value = (value >> turn) | (value << (32 - turn)); \
        } \
        cycles -= CPUARM_NCYCLE + 1; \
        if (((WHAT) & 0x12) != 0x10) { const int rn = (op >> 16) & 15; if (rn != 15) r[rn] = moved; } \
        if (UNLIKELY(rd == 15)) { cycles -= 1 + CPUARM_NCYCLE;JUMP(value); } \
        r[rd] = value; \
    } else { \
        if (UNLIKELY(IS_OVER_NEXT(4))) goto storeOverNext; \
        const uint32_t value = UNLIKELY(rd == 15) ? (PC_NEXT + 8) | PSR_NOW : r[rd]; \
        if ((WHAT) & 4) *(uint8_t *)ON_HOST = value; else *(uint32_t *)(ON_HOST & ~(uintptr_t)3) = value; \
        cycles -= 2 * CPUARM_NCYCLE - 1; \
        if (((WHAT) & 0x12) != 0x10) { const int rn = (op >> 16) & 15; if (rn != 15) r[rn] = moved; } \
    } \
    goto next; }

#define THREE_SINGLES(what) \
    number_##what:  SINGLE(0x##what,op & 0xFFF) \
    left_##what:    SINGLE(0x##what,RM << ((op >> 7) & 31)) \
    shifted_##what: SINGLE(0x##what,({ uint32_t _c = c;const uint32_t _o = RM;_ShiftImmediate(op,_o,c,&_c); }))
#define AT_SINGLES(what) \
    [0x##what * 16 + 0x400 ... 0x##what * 16 + 0x40F] = &&number_##what, \
    [0x##what * 16 + 0x600] = &&left_##what,[0x##what * 16 + 0x608] = &&left_##what,[0x##what * 16 + 0x602] = &&shifted_##what, \
    [0x##what * 16 + 0x604] = &&shifted_##what,[0x##what * 16 + 0x606] = &&shifted_##what,[0x##what * 16 + 0x60A] = &&shifted_##what, \
    [0x##what * 16 + 0x60C] = &&shifted_##what,[0x##what * 16 + 0x60E] = &&shifted_##what, \
    [0x##what * 16 + 0x601] = &&undefined,[0x##what * 16 + 0x603] = &&undefined,[0x##what * 16 + 0x605] = &&undefined, \
    [0x##what * 16 + 0x607] = &&undefined,[0x##what * 16 + 0x609] = &&undefined,[0x##what * 16 + 0x60B] = &&undefined, \
    [0x##what * 16 + 0x60D] = &&undefined,[0x##what * 16 + 0x60F] = &&undefined
#define EACH_SINGLE(X,SEPARATOR) \
    X(00) SEPARATOR X(01) SEPARATOR X(02) SEPARATOR X(03) SEPARATOR X(04) SEPARATOR X(05) SEPARATOR X(06) SEPARATOR X(07) SEPARATOR \
    X(08) SEPARATOR X(09) SEPARATOR X(0A) SEPARATOR X(0B) SEPARATOR X(0C) SEPARATOR X(0D) SEPARATOR X(0E) SEPARATOR X(0F) SEPARATOR \
    X(10) SEPARATOR X(11) SEPARATOR X(12) SEPARATOR X(13) SEPARATOR X(14) SEPARATOR X(15) SEPARATOR X(16) SEPARATOR X(17) SEPARATOR \
    X(18) SEPARATOR X(19) SEPARATOR X(1A) SEPARATOR X(1B) SEPARATOR X(1C) SEPARATOR X(1D) SEPARATOR X(1E) SEPARATOR X(1F)
#define COMMA           ,
#define NONE

//
//      The next instruction
//
#define WHERE(op)       *places[(((op) >> 16) & 0xFF0) | (((op) >> 4) & 15)]
#define NEXT { \
    if (UNLIKELY(cycles <= 0)) goto outOfTime; \
    if (UNLIKELY(ip == pageEnd)) goto endOfPage; \
    op = *ip++; \
    cycles -= fetchCycles; \
    if ((op >> 28) != 14) goto *conditions[op >> 28]; \
    goto WHERE(op); }

/**
 * @brief      Run at least so many cycles, or until CPUARMStopExecution(), or a breakpoint.
 *
 * @return     How many it was
 */
int KEEPINRAM(CPUARMExecute)(int count) {
    static const void *const places[0x1000] = {
        AT_KINDS(00),AT_KINDS(01),AT_KINDS(02),AT_KINDS(03),AT_KINDS(04),AT_KINDS(05),AT_KINDS(06),AT_KINDS(07),
        AT_KINDS(08),AT_KINDS(09),AT_KINDS(0A),AT_KINDS(0B),AT_KINDS(0C),AT_KINDS(0D),AT_KINDS(0E),AT_KINDS(0F),
        AT_NOTHING(10),AT_KINDS(11),AT_NOTHING(12),AT_KINDS(13),AT_NOTHING(14),AT_KINDS(15),AT_NOTHING(16),AT_KINDS(17),
        AT_KINDS(18),AT_KINDS(19),AT_KINDS(1A),AT_KINDS(1B),AT_KINDS(1C),AT_KINDS(1D),AT_KINDS(1E),AT_KINDS(1F),
        EACH_SINGLE(AT_SINGLES,COMMA),
        [0x800 ... 0x9FF] = &&block,[0xA00 ... 0xAFF] = &&branch,[0xB00 ... 0xBFF] = &&branchLink,
        [0xC00 ... 0xEFF] = &&undefined,[0xF00 ... 0xFFF] = &&call
    };
    static const void *const conditions[16] = {
        &&isEQ,&&isNE,&&isCS,&&isCC,&&isMI,&&isPL,&&isVS,&&isVC,&&isHI,&&isLS,&&isGE,&&isLT,&&isGT,&&isLE,&&always,&&next
    };
    uint32_t *const r = cpuarm.r;
    const uint32_t *ip = NULL,*pageEnd = NULL;
    uintptr_t delta = 0,reading,writing;
    uint32_t op,n,z,c,v,psr,page = 0,target = cpuarm.pc,address,moved,vector,link;
    int cycles = count,newMode,fetchCycles = 1,fetchedCount = 0;
    uint32_t fetched[2];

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
        pageEnd = (const uint32_t *)((uintptr_t)page + CPUARM_PAGE_SIZE - delta);
        fetchCycles = (entry & CPUARM_IS_ROM) ? cpuarm.romCycles : 1;
    }
fetch:
    op = *ip++;                                                                     // (There is always one to do here.)
    cycles -= fetchCycles;
    if ((op >> 28) != 14) goto *conditions[op >> 28];
always:
    goto WHERE(op);

next:
    NEXT

outOfTime:
    if (UNLIKELY(page == NO_PAGE && ip != pageEnd)) goto fetch;                     // (What is in fetched[] would be forgotten.)
    target = PC_NEXT & CPUARM_PC_MASK;
    goto stopped;
endOfPage:
    target = PC_NEXT;
    goto newPage;

isEQ:   if (z == 0) goto WHERE(op); goto next;
isNE:   if (z != 0) goto WHERE(op); goto next;
isCS:   if (c) goto WHERE(op); goto next;
isCC:   if (!c) goto WHERE(op); goto next;
isMI:   if ((int32_t)n < 0) goto WHERE(op); goto next;
isPL:   if ((int32_t)n >= 0) goto WHERE(op); goto next;
isVS:   if ((int32_t)v < 0) goto WHERE(op); goto next;
isVC:   if ((int32_t)v >= 0) goto WHERE(op); goto next;
isHI:   if (c && z != 0) goto WHERE(op); goto next;
isLS:   if (!c || z == 0) goto WHERE(op); goto next;
isGE:   if ((int32_t)(n ^ v) >= 0) goto WHERE(op); goto next;
isLT:   if ((int32_t)(n ^ v) < 0) goto WHERE(op); goto next;
isGT:   if (z != 0 && (int32_t)(n ^ v) >= 0) goto WHERE(op); goto next;
isLE:   if (z == 0 || (int32_t)(n ^ v) < 0) goto WHERE(op); goto next;

#define IS_LOGIC    0                                                               // Those that don't need the shifter's carry
    FOUR_KINDS(00,DO_PLAIN,a & b)
    FOUR_KINDS(02,DO_PLAIN,a ^ b)
    FOUR_KINDS(04,DO_PLAIN,a - b)
    FOUR_KINDS(05,DO_S,a - b,SUBTRACT(a,b))
    FOUR_KINDS(06,DO_PLAIN,b - a)
    FOUR_KINDS(07,DO_S,b - a,SUBTRACT(b,a))
    FOUR_KINDS(08,DO_PLAIN,a + b)
    FOUR_KINDS(09,DO_S,a + b,ADDED)
    FOUR_KINDS(0A,DO_CARRY,a,b,~(a ^ b))
    FOUR_KINDS(0B,DO_CARRY_S,a,b,~(a ^ b))
    FOUR_KINDS(0C,DO_CARRY,a,~b,a ^ b)
    FOUR_KINDS(0D,DO_CARRY_S,a,~b,a ^ b)
    FOUR_KINDS(0E,DO_CARRY,b,~a,a ^ b)
    FOUR_KINDS(0F,DO_CARRY_S,b,~a,a ^ b)
    FOUR_KINDS(15,DO_TEST,a - b,SUBTRACT(a,b))
    FOUR_KINDS(17,DO_TEST,a + b,ADDED)
    FOUR_KINDS(18,DO_PLAIN,a | b)
    FOUR_KINDS(1A,DO_PLAIN,b)
    FOUR_KINDS(1C,DO_PLAIN,a & ~b)
    FOUR_KINDS(1E,DO_PLAIN,~b)
#undef IS_LOGIC
#define IS_LOGIC    1
    FOUR_KINDS(01,DO_S,a & b,LOGIC)
    FOUR_KINDS(03,DO_S,a ^ b,LOGIC)
    FOUR_KINDS(11,DO_TEST,a & b,LOGIC)
    FOUR_KINDS(13,DO_TEST,a ^ b,LOGIC)
    FOUR_KINDS(19,DO_S,a | b,LOGIC)
    FOUR_KINDS(1B,DO_S,b,LOGIC)
    FOUR_KINDS(1D,DO_S,a & ~b,LOGIC)
    FOUR_KINDS(1F,DO_S,~b,LOGIC)
#undef IS_LOGIC

nothing:                                                                            // TST and so on without S
    if (op & 0x10) cycles--;
    goto next;

    EACH_SINGLE(THREE_SINGLES,NONE)

block: {                                                                            // LDM and STM
    const uint32_t base = RN;
    const int registers = __builtin_popcount(op & 0xFFFF);
    const bool isUp = (op & 0x00800000) != 0;
    moved = isUp ? base + registers * 4 : base - registers * 4;
    address = isUp ? base : moved;                                                  // The lowest, whichever way it goes
    if (((op & 0x01000000) != 0) == isUp) address += 4;
    const uintptr_t entry = LIKELY(address < 0x4000000) ? cpuarmMap[address >> CPUARM_PAGE_SHIFT] : 0;
    if (UNLIKELY(registers == 0 || (op & 0x00400000) || !(entry & ((op & 0x00100000) ? reading : writing)) ||
                 (address & (CPUARM_PAGE_SIZE - 1)) + registers * 4 > CPUARM_PAGE_SIZE)) goto slowBlock;
    const int rn = (op >> 16) & 15;
    uint32_t *m = (uint32_t *)(ON_HOST & ~(uintptr_t)3),*to = r;
    uint32_t list = op & 0x7FFF;
    if (op & 0x00100000) {
        cycles -= registers + CPUARM_NCYCLE;
        if ((op & 0x00200000) && rn != 15) r[rn] = moved;                           // First, as the base may be loaded
        for (;list != 0;list >>= 1,to++) if (list & 1) *to = *m++;
        if (op & 0x8000) { cycles -= 1 + CPUARM_NCYCLE;JUMP(*m); }
    } else {
        cycles -= registers + 2 * CPUARM_NCYCLE - 2;
        const bool isOver = IS_OVER_NEXT(registers * 4);
        if (UNLIKELY(isOver)) KEEP_FETCHED()
        bool isFirst = (op & 0x00200000) && rn != 15;                               // The base is written after the first is stored.
        for (;list != 0;list >>= 1,to++) if (list & 1) {
            *m++ = *to;
            if (UNLIKELY(isFirst)) { r[rn] = moved;isFirst = false; }
        }
        if (op & 0x8000) *m = (PC_NEXT + 8) | PSR_NOW;
        if (UNLIKELY(isFirst)) r[rn] = moved;
        if (UNLIKELY(isOver)) goto runFetched;
    }
    goto next;
}
branchLink:                                                                         // BL
    r[14] = (PC_NEXT & CPUARM_PC_MASK) | PSR_NOW;
branch:                                                                             // B
    cycles -= 1 + CPUARM_NCYCLE;
    JUMP(PC_NEXT + 4 + (uint32_t)((int32_t)(op << 8) >> 6))
call:
    EXCEPTION(CPUARM_VEC_SWI,CPUARM_MODE_SVC,PC_NEXT)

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

storeOverNext: {                                                                    // address and moved are set.
        const int rd = (op >> 12) & 15;
        const uint32_t value = (rd == 15) ? (PC_NEXT + 8) | PSR_NOW : r[rd];
        const uintptr_t entry = cpuarmMap[address >> CPUARM_PAGE_SHIFT];
        KEEP_FETCHED()
        if (op & 0x00400000) *(uint8_t *)ON_HOST = value; else *(uint32_t *)(ON_HOST & ~(uintptr_t)3) = value;
        cycles -= 2 * CPUARM_NCYCLE - 1;
        WRITE_BACK
    }
runFetched:
    if (fetchedCount == 0) goto next;                                               // (It is in the next page.)
    target = PC_NEXT;
    ip = fetched;pageEnd = fetched + fetchedCount;page = NO_PAGE;
    delta = (uintptr_t)target - (uintptr_t)ip;
    goto fetch;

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
