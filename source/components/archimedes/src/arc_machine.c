// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      arc_machine.c
//      Purpose :   The machine : what isn't plain memory, resets, and running a frame
//      Date :      25th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//          $0000000    32MB of logical memory, as MEMC's entries say
//          $2000000    The memory itself : only for the supervisor, as is all but the ROM from here on
//          $3000000    An expansion card : the hard disk (arc_ide.c)
//          $3200000    IOC, and the chips and expansion cards that it chooses
//          $3400000    Written, VIDC. Read, a second ROM, which isn't there
//          $3600000    Written, MEMC's registers
//          $3800000    Read, the ROM. Written, MEMC's entries
//
//      Memory and the ROM are in cpuarmMap[] (arc_memc.c), so only the rest comes here, and what aborts. After a reset the ROM
//      is at 0 as well, until something from $2000000 to $33FFFFF is used, or MEMC is told where a page goes.
//
//      IOC's bus is bits 16 to 31 when it is written, and a byte that is read is on all four.
//
//      All of the times here are in the A3000's cycles, of 8MHz. The later models' ARM250 is at 12MHz, so has half as many again.
//
//      Each line is run in pieces, which end when a timer, the keyboard's line or the disk has something to do.
//

#include <stdlib.h>
#include <string.h>
#include "arc_module.h"
#ifdef CPU_DEBUGGER
#include "cpu_debugger.h"
#endif
#ifndef RUNTIME
#include "esp_heap_caps.h"
#endif

#define ROM_START       (0x3800000)
#define LEAST_PIECE     (16)                                                        // Cycles
#define TURBO_MOST      (64)
#define CARD_WAIT       (6)                                                         // For the hard disk's registers

ARCSTATE arc;

static ROMFILE *roms;
static int nextMemory = 4096,nextSystem = 3,nextModel = ARC_A3000,model = ARC_A3000;
static bool turbo = false;
static int turboRate = 1,rate = 2;                                                  // The ARM's cycles in two of the time's
static int64_t pieceStart = 0;                                                      // The clock when this piece began,
static int pieceAsked = 0;                                                          // and the ARM's cycles in it
static int ranBefore = 0;                                                           // In this piece, an instruction at a time
static int overrun = 0,frameCycles = ARC_CLOCK / 50;

#include "cpuarm_execute.h"

int64_t ARCClock(void) { return pieceStart; }

int64_t KEEPINRAM(ARCNow)(void) {
    const int ran = ranBefore + _armAskedFor - _armCycles;                                     // (0, unless the ARM is running)
    return pieceStart + ((rate == 2) ? ran : ran * 2 / rate);
}

// *******************************************************************************************
//
//                                  What isn't plain memory
//
// *******************************************************************************************

static bool _MayUse(uint32_t address,bool isWrite) {                                // As cpuarmMap[] says, for LDRT and STRT
    const uintptr_t entry = cpuarmMap[address >> CPUARM_PAGE_SHIFT];
    if (CPUARMPrivileged()) return entry & (isWrite ? CPUARM_SVC_WRITE : CPUARM_SVC_READ);
    if (cpuarm.osMode) return entry & (isWrite ? CPUARM_OS_WRITE : CPUARM_OS_READ);
    return entry & (isWrite ? CPUARM_USER_WRITE : CPUARM_USER_READ);
}

static uint8_t *_Host(uint32_t address) {
    return (uint8_t *)(cpuarmMap[address >> CPUARM_PAGE_SHIFT] & ~(uintptr_t)(CPUARM_PAGE_SIZE - 1)) + (address & (CPUARM_PAGE_SIZE - 1));
}

static void _Wait(uint32_t address) {                                               // IOC's four speeds. (Roughly)
    static const uint8_t cycles[4] = { 7,6,5,8 };
    CPUARMAddCycles(arc.isLater ? cycles[(address >> 19) & 3] * 3 / 2 : cycles[(address >> 19) & 3]);
}

uint32_t KEEPINRAM(CPUARMSlowRead)(uint32_t address,bool isByte) {
    if (_MayUse(address,false)) return isByte ? *_Host(address) : *(uint32_t *)_Host(address & ~3);
    if (address < 0x2000000 || address >= ROM_START || !CPUARMPrivileged()) { CPUARMAbort();return 0; }
    if (address >= 0x3400000) return isByte ? 0xFF : 0xFFFFFFFF;
    if (arc.memc.isROMAtZero) {
        MEMCEndROMAtZero();
        if (address < 0x3000000) return CPUARMSlowRead(address,isByte);
    }
    if (arc.isLater && address >= 0x3010000 && address < 0x3030000) { CPUARMAddCycles(CARD_WAIT);return UPCRead(address,isByte); }
    if (address < 0x3200000) {                                                      // No other expansion cards
        if ((address & 0x3FFC000) != 0x3000000) return isByte ? 0xFF : 0xFFFFFFFF;
        CPUARMAddCycles(CARD_WAIT);
        return IDERead(address,isByte);
    }
    _Wait(address);
    const int select = (address >> 16) & 7;
    const uint8_t d = (select == 0) ? IOCRead(address) : IOReadChip(select,address);
    return isByte ? d : d * 0x01010101u;
}

void KEEPINRAM(CPUARMSlowWrite)(uint32_t address,uint32_t data,bool isByte) {
    if (_MayUse(address,true)) {
        if (isByte) *_Host(address) = data; else *(uint32_t *)_Host(address & ~3) = data;
        return;
    }
    if (address < 0x2000000 && arc.memc.isROMAtZero) return;
    if (address < 0x2000000 || !CPUARMPrivileged()) { CPUARMAbort();return; }
    if (isByte) data = (data & 0xFF) * 0x01010101u;
    if (address >= 0x3800000) { MEMCWritePage(address);return; }
    if (address >= 0x3600000) { MEMCWriteRegister(address);return; }
    if (address >= 0x3400000) { VIDCWrite(data);return; }
    if (arc.memc.isROMAtZero) {
        MEMCEndROMAtZero();
        if (address < 0x3000000) { CPUARMSlowWrite(address,data,isByte);return; }
    }
    if (arc.isLater && address >= 0x3010000 && address < 0x3030000) { CPUARMAddCycles(CARD_WAIT);UPCWrite(address,data);return; }
    if (address < 0x3200000) {
        if ((address & 0x3FFC000) == 0x3000000) { CPUARMAddCycles(CARD_WAIT);IDEWrite(address,data); }
        return;
    }
    _Wait(address);
    const int select = (address >> 16) & 7;
    if (select == 0) IOCWrite(address,data >> 16); else IOWriteChip(select,address,data >> 16);
}

uint8_t ARCPeek(uint32_t address) {
    address &= 0x3FFFFFF;
    return (cpuarmMap[address >> CPUARM_PAGE_SHIFT] & CPUARM_SVC_READ) ? *_Host(address) : 0xFF;
}
void ARCPoke(uint32_t address,uint8_t data) {
    address &= 0x3FFFFFF;
    if (cpuarmMap[address >> CPUARM_PAGE_SHIFT] & CPUARM_SVC_WRITE) *_Host(address) = data;
}

// *******************************************************************************************
//
//                                           Reset
//
// *******************************************************************************************

#ifdef CPU_DEBUGGER
/**
 * @brief      The debugger runs it with this. With a breakpoint it is an instruction at a time.
 */
static int _RunARM(int cycles) {
    if (!(cpuarm.lines & CPUARM_LINE_BREAK)) return CPUARMExecute(cycles);
    int done = 0;
    while (done < cycles) {
        done += CPUARMExecute(1);
        if (cpuarm.breakHit) break;
        ranBefore = done;
    }
    ranBefore = 0;
    return done;
}
static void _Describe(int line,char *buffer,int size) {
    const MEMC *m = &arc.memc;const IOC *i = &arc.ioc;
    if (line == 0) snprintf(buffer,size,"MEMC  \t%05X  \tpages \t%3dK   \tvideo \t%05X  \tfrom  \t%05X  \tto \t%05X \tsnd \t%05X",(unsigned)m->control,
                            4 << (m->pageShift - 12),(unsigned)m->vinit,(unsigned)m->vstart,(unsigned)m->vend,(unsigned)m->sptr);
    else snprintf(buffer,size,"IRQ A \t%02X/%02X  \tIRQ B \t%02X/%02X  \tFIQ   \t%02X/%02X  \tIOC   \t%02X     \ttimer \t%04X %04X",i->statusA,i->maskA,
                  i->statusB,i->maskB,i->statusF,i->maskF,i->control,i->timer[0].latch,i->timer[1].latch);
}
static DBGMACHINE debugged = { .peek = ARCPeek,.describe = _Describe,.run = _RunARM,.reset = ARCPressReset };
void ARCSetIdle(void (*idle)(void)) { debugged.idle = idle;DBGSetMachine(&debugged); }
#define EXECUTE(n)      DBGExecute(n)
#else
#define EXECUTE(n)      CPUARMExecute(n)
#endif

static uint8_t *_Pages(int size) {                                                  // From a multiple of 4K, as cpuarmMap[] needs
    #ifdef RUNTIME
    uint8_t *p = malloc(size + CPUARM_PAGE_SIZE);
    return (p == NULL) ? NULL : (uint8_t *)(((uintptr_t)p + CPUARM_PAGE_SIZE - 1) & ~(uintptr_t)(CPUARM_PAGE_SIZE - 1));
    #else
    return heap_caps_aligned_alloc(CPUARM_PAGE_SIZE,size,MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    #endif
}

bool ARCInitialise(void) {
    arc.ram = _Pages(ARC_MOST_RAM);
    return arc.ram != NULL && VIDInitialise();
}

/**
 * @brief      What was loaded may not be at a multiple of 4K, so is copied to where it is.
 */
void ARCSetROMs(ROMFILE *files) {
    roms = files;
    for (int i = 0;i < ARC_ROMS;i++) if (roms[i].data != NULL) {
        uint8_t *copy = _Pages(roms[i].size);
        if (copy == NULL) continue;
        memcpy(copy,roms[i].data,roms[i].size);
        ROMFree(&roms[i]);
        roms[i].data = copy;
    }
}
const char *ARCMissingROMs(void) { return (roms[ROM_RISCOS3].data != NULL || roms[ROM_RISCOS2].data != NULL) ? "" : roms[ROM_RISCOS3].name; }

int ARCGetMemory(void) { return nextMemory; }
void ARCSetMemory(int k) { nextMemory = (k <= 1024) ? 1024 : (k <= 2048) ? 2048 : 4096; }
int ARCGetModel(void) { return nextModel; }
void ARCSetModel(int n) {
    nextModel = (n >= 0 && n < ARC_MODELS) ? n : ARC_A3000;
    if (nextModel == ARC_A3010) KEYSetPad(KEY_PAD_PORT); else if (KEYGetPad() == KEY_PAD_PORT) KEYSetPad(0);
}
const char *ARCModelName(int n) { static const char *const names[ARC_MODELS] = { "A3000","A3010","A3020","A4000" };return names[n]; }
bool KEEPINRAM(ARCHasIDE)(void) { return model == ARC_A3020 || model == ARC_A4000; }
int ARCGetSystem(void) { return (nextModel == ARC_A3000) ? nextSystem : 3; }           // (RISC OS 2 is older than the others.)
void ARCSetSystem(int version) { nextSystem = (version == 2) ? 2 : 3; }

static void _Reset(bool isPowerOn) {
    arc.videoClock = 24000;
    DSKReset();IDEReset();
    MEMCReset();
    VIDCReset();
    IOCReset(isPowerOn);
    IOReset();
    CMOSReset();
    KEYReset();
    cpuarm.lines = 0;overrun = 0;
    CPUARMReset();
}

void ARCPressReset(void) { _Reset(false); }

void ARCReset(void) {
    model = nextModel;arc.isLater = model != ARC_A3000;
    ARCROM which = (nextSystem == 2 && !arc.isLater) ? ROM_RISCOS2 : ROM_RISCOS3;
    if (roms[which].data == NULL) which = (which == ROM_RISCOS2) ? ROM_RISCOS3 : ROM_RISCOS2;
    arc.rom = roms[which].data;arc.romSize = roms[which].size;
    arc.ramSize = nextMemory * 1024;
    memset(arc.ram,0,ARC_MOST_RAM);
    _Reset(true);
    VIDRedraw();
}

void ARCSetTurbo(bool on) { turbo = on;turboRate = 1; }
bool ARCGetTurbo(void) { return turbo; }

/**
 * @brief      After a frame : change turbo's speed for what is left of the time.
 */
void ARCAdjustTurbo(int taken,int most) {
    if (!turbo || taken <= 0) return;
    int better = turboRate * most / taken;
    if (better > turboRate + 1) better = turboRate + 1;                             // Slowly up, but straight down.
    turboRate = (better < 1) ? 1 : (better > TURBO_MOST) ? TURBO_MOST : better;
}

// *******************************************************************************************
//
//                                          A frame
//
// *******************************************************************************************

/**
 * @brief      A line's time.
 *
 * @param[in]  cycles  All of it
 * @param[in]  stolen  How many of those the ARM waits for, which is at the start
 */
static void KEEPINRAM(_RunFor)(int cycles,int stolen) {
    const int64_t end = pieceStart + cycles;
    pieceStart += arc.isLater ? stolen * 2 / 3 : stolen;
    while (pieceStart < end) {
        IOCUpdate(pieceStart);DSKRun(pieceStart);KEYUpdate(pieceStart);
        const int64_t timer = IOCNext(),disk = DSKNext(),next = (timer < disk) ? timer : disk;
        int n = (int)(((next < end) ? next : end) - pieceStart);
        if (n < LEAST_PIECE) n = LEAST_PIECE;
        pieceAsked = n * rate / 2 - overrun;
        overrun = 0;
        if (pieceAsked > 0) overrun = EXECUTE(pieceAsked) - pieceAsked; else overrun = -pieceAsked;
        if (overrun < 0) overrun = 0;                                               // (A breakpoint)
        pieceStart += n;
    }
}

int ARCFrameTime(void) { return (int)((int64_t)frameCycles * 1000000 / ARC_CLOCK); }

void KEEPINRAM(ARCRunFrame)(bool draw) {
    const int64_t before = pieceStart;
    rate = (arc.isLater ? 3 : 2) * (turbo ? turboRate : 1);
    KEYScan();DSKUpdate();IDEUpdate();CMOSUpdate();
    if (draw) { VIDNext()->line = ARC_LINE_START;VIDQueue(); }
    for (int line = 0;line < VIDCFrameLines();line++) {
        const int cycles = VIDCLineCycles(),stolen = VIDCStartLine(line,draw) + VIDCSoundCycles(cycles);
        const int64_t end = pieceStart + cycles;
        _RunFor((int)(end - pieceStart),stolen);
        AUDAdvance(pieceStart);
        #ifdef CPU_DEBUGGER
        if (!COMAppRunning()) break;
        #endif
    }
    if (draw) VIDEnd();
    frameCycles = (int)(pieceStart - before);
    ARCGetStatistics()->cycles += (int64_t)frameCycles * rate / 2;
}
