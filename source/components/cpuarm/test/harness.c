// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      harness.c
//      Purpose :   Runs the ARM core on a test program (tests.s, assembled to a binary),
//                  which checks itself and reports through a port.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      The memory is flat : 4MB of RAM from 0, the test program loaded at 0. Two areas
//      of the 64MB are special :
//
//          &3E00000-&3EFFFFF   aborts (a data abort, or a prefetch abort if run)
//          &3F00000            the port : the test program writes here
//              +0  a check passed (its number)
//              +4  a check failed : its number,   +8 the value got,   +12 the value wanted
//              +16 the end (the number of checks)
//              +20 raise IRQ,  +24 drop IRQ,  +28 raise FIQ,  +32 drop FIQ
//
// *******************************************************************************************
// *******************************************************************************************

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#define RAMSIZE     (4 * 1024 * 1024)
#define ABORTAREA   (0x3E00000)
#define PORT        (0x3F00000)

static uint8_t ram[RAMSIZE] __attribute__((aligned(4096)));                                                        // The memory
static int passed,failed,finished = -1;                                             // What the test program said
static uint32_t failNumber,failGot;                                                 // A failure, as it is reported

static void PortWrite(uint32_t address,uint32_t data);

#define ISABORT(a)  ((a) >= ABORTAREA && (a) < ABORTAREA + 0x100000)

#include "cpuarm_execute.h"

uint32_t CPUARMSlowRead(uint32_t address,bool isByte) {
    if (ISABORT(address)) { CPUARMAbort();return 0; }
    if (address >= RAMSIZE) return 0;
    return isByte ? ram[address] : *(uint32_t *)(ram + (address & ~3));             // (LDRT comes here for RAM.)
}

void CPUARMSlowWrite(uint32_t address,uint32_t data,bool isByte) {
    if (ISABORT(address)) CPUARMAbort();
    else if (address >= RAMSIZE) { if (!isByte) PortWrite(address & ~3,data); }
    else if (isByte) ram[address] = data;
    else *(uint32_t *)(ram + (address & ~3)) = data;
}

/**
 * @brief      A write to the port, from the test program.
 *
 * @param[in]  address  Where
 * @param[in]  data     What
 */
static void PortWrite(uint32_t address,uint32_t data) {
    switch(address - PORT) {
        case 0:  passed++;break;
        case 4:  failNumber = data;break;
        case 8:  failGot = data;break;
        case 12:
            failed++;
            printf("FAIL check %u : got &%08X, wanted &%08X\n",failNumber,failGot,data);
            break;
        case 16: finished = (int)data;CPUARMStopExecution();break;
        case 20: CPUARMSetIRQ(true);break;
        case 24: CPUARMSetIRQ(false);break;
        case 28: CPUARMSetFIQ(true);break;
        case 32: CPUARMSetFIQ(false);break;
    }
}

/**
 * @brief      Load the test program, run it, and say how it went.
 *
 * @param[in]  argc  2
 * @param      argv  The test program (a binary, to load at 0) ; -t to trace it, or how many cycles to run at once
 *
 * @return     0 if every check passed.
 */
int main(int argc,char *argv[]) {
    if (argc < 2) { fprintf(stderr,"Usage : %s <tests.bin> [-t]\n",argv[0]);return 2; }
    bool trace = (argc > 2 && strcmp(argv[2],"-t") == 0);
    FILE *f = fopen(argv[1],"rb");
    if (f == NULL) { perror(argv[1]);return 2; }
    size_t size = fread(ram,1,RAMSIZE,f);
    fclose(f);
    printf("Loaded %zu bytes\n",size);
    for (int i = 0;i < RAMSIZE / CPUARM_PAGE_SIZE;i++) cpuarmMap[i] = (uintptr_t)(ram + i * CPUARM_PAGE_SIZE) | 0x3F;
    CPUARMReset();
    int step = 1;
    if (argc > 2 && atoi(argv[2]) > 0) step = atoi(argv[2]);                        // Cycles at once : 1 is an instruction
    uint64_t instructions = 0;
    while (finished < 0 && instructions < 10000000) {
        if (trace) {
            char buffer[64];
            CPUARMDisassemble(cpuarm.pc,*(uint32_t *)(ram + (cpuarm.pc & (RAMSIZE-4))),buffer);
            printf("%07X : %08X  %s\n",cpuarm.pc,*(uint32_t *)(ram + (cpuarm.pc & (RAMSIZE-4))),buffer);
        }
        CPUARMExecute(step);
        instructions++;
    }
    if (finished < 0) { printf("The test program never finished (at &%07X)\n",cpuarm.pc);return 1; }
    printf("%d checks : %d passed, %d failed (the program counted %d)\n",passed + failed,passed,failed,finished);
    return (failed == 0 && passed == finished) ? 0 : 1;
}
