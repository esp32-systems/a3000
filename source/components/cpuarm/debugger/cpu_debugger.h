// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      cpu_debugger.h
//      Purpose :   Debugger for a machine with two 6809s, on the board and in the runtime.
//      Date :      16th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

//
//      Compiled when CPU_DEBUGGER is defined (the library and the runtime define it). The
//      machine describes itself (DBGSetMachine()), and is run by DBGExecute(), at full speed :
//      only with a breakpoint is it run an instruction at a time. Scroll Lock
//      stops the machine, and runs it again. The runtime's -debug option starts it stopped.
//
//      The screen is drawn in the middle of the display's frame buffer, over what is there,
//      which is put back when it goes. While it shows, the application should not draw
//      (DBGIsShowing()).
//
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "cpuarm.h"

typedef struct _DebuggerMachine {
    uint8_t (*peek)(uint32_t address);                                              // A byte. $FF for a chip, or nothing
    void (*describe)(int line,char *buffer,int size);                               // Two lines about it : a name, a tab, its value, a tab
    int (*run)(int cycles);                                                         // Run it : stops at a breakpoint (cpuarm.breakHit)
    void (*reset)(void);
    void (*idle)(void);                                                             // Called while it is stopped. Can be NULL
} DBGMACHINE;

void DBGSetMachine(const DBGMACHINE *machine);                                      // What to debug
void DBGStartStopped(void);                                                         // Start in the debugger (-debug)
int DBGExecute(int cycles);                                                         // Run the machine, under the debugger
bool DBGIsShowing(void);                                                            // The debugger's screen is on the display.
void DBGKeyPressed(uint8_t code);                                                   // For every key, as it goes down, that isn't the menu's
