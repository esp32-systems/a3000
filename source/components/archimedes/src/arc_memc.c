// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      arc_memc.c
//      Purpose :   MEMC : the memory map, and the addresses of its DMA
//      Date :      25th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      MEMC has an entry for each of 128 physical pages : the logical page that it is seen at, and who may use it. They are
//      written by writing to $3800000-$3FFFFFF, with the entry in the address. Here they make cpuarmMap[], which has where
//      each 4K of what the ARM can address is. Anything that isn't in that is a chip, or aborts (arc_machine.c).
//
//      With 1MB, which physical addresses are the same memory depends on the size of the pages, as MEMC makes the rows and
//      columns for the RAM differently. RISC OS works out how much it has from that. With 4MB all of the address is used.
//

#include <string.h>
#include "arc_module.h"

#define PIECE           (CPUARM_PAGE_SIZE)
#define LOGICAL_PIECES  (0x2000000 >> CPUARM_PAGE_SHIFT)
#define PHYSICAL        (0x2000000)
#define PHYSICAL_PIECES (0x1000000 >> CPUARM_PAGE_SHIFT)
#define ROM             (0x3800000)
#define ROM_PIECES      (0x800000 >> CPUARM_PAGE_SHIFT)

#define READERS         (CPUARM_USER_READ | CPUARM_OS_READ | CPUARM_SVC_READ)

static uintptr_t *const map = cpuarmMap;

uint32_t KEEPINRAM(MEMCWhere)(uint32_t physical) {
    if (arc.ramSize > 1024 * 1024) return physical & (arc.ramSize - 1);
    switch (arc.memc.pageShift) {
        case 12:    return physical & 0x7FFFF;                                      // (Only half of it)
        case 15:    return (physical & 0x1FFF) | ((physical & 0xFC000) >> 1) | ((physical & 0x200000) >> 2);
        default:    return physical & 0xFFFFF;
    }
}

static uintptr_t _Protection(int level) {
    static const uint8_t bits[4] = {
        CPUARM_USER_READ | CPUARM_USER_WRITE | CPUARM_OS_READ | CPUARM_OS_WRITE,CPUARM_USER_READ | CPUARM_OS_READ | CPUARM_OS_WRITE,
        CPUARM_OS_READ,CPUARM_OS_READ
    };
    return bits[level] | CPUARM_SVC_READ | CPUARM_SVC_WRITE;
}

/**
 * @brief      Put a physical page where its entry says, or take it away.
 */
static void KEEPINRAM(_Map)(int page,bool isIn) {
    const MEMC *m = &arc.memc;
    const int pieces = 1 << (m->pageShift - CPUARM_PAGE_SHIFT);
    const uint32_t first = m->logical[page] * pieces;
    const uintptr_t flags = _Protection(m->protection[page]);
    for (int i = 0;i < pieces && first + i < LOGICAL_PIECES;i++) {
        const uintptr_t at = (uintptr_t)(arc.ram + MEMCWhere(((uint32_t)page << m->pageShift) + i * PIECE));
        if (isIn) map[first + i] = at | flags;
        else if ((map[first + i] & ~(uintptr_t)(PIECE - 1)) == at) map[first + i] = 0; // (Unless another is there now)
    }
}

/**
 * @brief      Make all of the map.
 */
static void _MapAll(void) {
    memset(map,0,sizeof(cpuarmMap));
    const bool isAtZero = arc.memc.isROMAtZero;                                     // Then using anything else ends it, so it isn't in the map.
    for (int i = 0;i < LOGICAL_PIECES && isAtZero;i++) map[i] = (uintptr_t)(arc.rom + (i * PIECE & (arc.romSize - 1))) | READERS | CPUARM_IS_ROM;
    for (int i = 0;i < 128 && !isAtZero;i++) if (arc.memc.isMapped[i]) _Map(i,true);
    for (int i = 0;i < PHYSICAL_PIECES && !isAtZero;i++)
        map[(PHYSICAL >> CPUARM_PAGE_SHIFT) + i] = (uintptr_t)(arc.ram + MEMCWhere(i * PIECE)) | CPUARM_SVC_READ | CPUARM_SVC_WRITE;
    for (int i = 0;i < ROM_PIECES;i++)
        map[(ROM >> CPUARM_PAGE_SHIFT) + i] = (uintptr_t)(arc.rom + (i * PIECE & (arc.romSize - 1))) | READERS | CPUARM_IS_ROM;
}

void MEMCReset(void) {
    memset(&arc.memc,0,sizeof(arc.memc));
    arc.memc.pageShift = 12;arc.memc.isROMAtZero = true;
    cpuarm.osMode = false;cpuarm.romCycles = 4;
    _MapAll();
}

void MEMCEndROMAtZero(void) {
    if (!arc.memc.isROMAtZero) return;
    arc.memc.isROMAtZero = false;
    _MapAll();
}

/**
 * @brief      A write to $3600000-$37FFFFF. The register is bits 17 to 19 of the address, and the rest is what it is to be.
 */
void MEMCWriteRegister(uint32_t address) {
    static const uint8_t romCycles[4] = { 4,3,2,2 };
    MEMC *m = &arc.memc;
    const uint32_t value = ((address >> 2) & 0x7FFF) << 4;
    switch ((address >> 17) & 7) {
        case 0:     m->vinit = value;break;
        case 1:     m->vstart = value;break;
        case 2:     m->vend = value;break;
        case 3:     m->cinit = value;break;
        case 4:     m->sstart = value;m->isNextReady = true;IOCSetB(IRQB_SOUND,false);break;
        case 5:     m->send = value;break;
        case 6:     AUDStart();break;
        case 7:
            m->control = address & 0x1FFFF;
            cpuarm.osMode = (address & MEMC_OS_MODE) != 0;
            cpuarm.romCycles = romCycles[(address >> 6) & 3];
            if (12 + (int)((address >> 2) & 3) != m->pageShift) {                   // The entries mean something else now, so RISC OS
                m->pageShift = 12 + ((address >> 2) & 3);                           // writes them all again.
                memset(m->isMapped,0,sizeof(m->isMapped));
                _MapAll();
            }
            break;
    }
}

/**
 * @brief      A write to $3800000-$3FFFFFF. Which bits are which depends on the size of the pages. Bit 7 (and bit 12, but not
 *             for 4K) is for a second MEMC.
 */
void KEEPINRAM(MEMCWritePage)(uint32_t address) {
    MEMC *m = &arc.memc;
    const uint32_t a = address;
    int page,logical;
    switch (m->pageShift) {
        case 12:    page = a & 0x7F;logical = ((a >> 12) & 0x7FF) | (((a >> 10) & 3) << 11);break;
        case 13:    page = ((a >> 1) & 0x3F) | ((a & 1) << 6);logical = ((a >> 13) & 0x3FF) | (((a >> 10) & 3) << 10);break;
        case 14:    page = ((a >> 2) & 0x1F) | ((a & 3) << 5);logical = ((a >> 14) & 0x1FF) | (((a >> 10) & 3) << 9);break;
        default:    page = ((a >> 3) & 0x0F) | ((a & 1) << 4) | (((a >> 2) & 1) << 5) | (((a >> 1) & 1) << 6);
                    logical = ((a >> 15) & 0xFF) | (((a >> 10) & 3) << 8);break;
    }
    MEMCEndROMAtZero();
    if ((a & 0x80) || (m->pageShift > 12 && (a & 0x1000))) return;
    if (m->isMapped[page]) _Map(page,false);
    m->logical[page] = logical;m->protection[page] = (a >> 8) & 3;m->isMapped[page] = true;
    _Map(page,true);
}
