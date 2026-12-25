// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      debugger.c
//      Purpose :   6809 debugger : keys, running, stopping, stepping and breakpoints.
//      Date :      16th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

//
//      From the other emulators', which are modelled on the Neo6502 emulator's. The ARM looks for
//      the breakpoints itself (cpuarm.breakAddress[]). F6 is checked between calls of DBGExecute().
//
//      While stopped, DBGExecute() waits here (keeping the display, USB and keys going) until
//      it is told to step or run.
//
#include <stddef.h>
#include "common_module.h"
#include "keyboard_module.h"
#include "sound_module.h"
#include "usb_keycodes.h"
#include "debugger_local.h"

DEBUGGERSTATE dbg = { .running = true,.breakpoint = DBG_NONE,.stepBreakpoint = DBG_NONE };

static bool startStopped = false,started = false;
static bool enabled = false;                                                        // The function keys work.
static bool stepRequest = false,resetRequest = false,runRequest = false;
static uint32_t lastKeyCheck,lastDraw;

/**
 * @brief      Set what is debugged.
 */
void DBGSetMachine(const DBGMACHINE *machine) {
    dbg.machine = machine;
}

/**
 * @brief      Start stopped, in the debugger, rather than running.
 */
void DBGStartStopped(void) {
    startStopped = true;
    enabled = true;
}

/**
 * @brief      Turn the debugger on : F6 stops the program, and the other keys work.
 */
void DBGEnable(void) {
    if (!enabled) {
        LOG("Debugger on : F6 stops the program.");
        SNDBeep(220,150);                                                           // A short beep to say so.
    }
    enabled = true;
}

uint32_t DBGPeekWord(uint32_t address) {
    uint32_t w = 0;
    for (int i = 0;i < 4;i++) w |= (uint32_t)(*dbg.machine->peek)((address & ~3) + i) << (i * 8);
    return w;
}

static void _SetBreakpoints(uint32_t first,uint32_t second) {
    cpuarm.breakAddress[0] = first;cpuarm.breakAddress[1] = second;
    if (first == DBG_NONE && second == DBG_NONE) cpuarm.lines &= ~CPUARM_LINE_BREAK; else cpuarm.lines |= CPUARM_LINE_BREAK;
}

// *******************************************************************************************
//
//                                  Running and stopping
//
// *******************************************************************************************

/**
 * @brief      Draw the screen, now, and show it (or take it off).
 */
static void _Redraw(void) {
    DBGDrawScreen();
    DBGPlatformShow();
    lastDraw = COMClock();
}

/**
 * @return     true if the debugger's screen is on the display : the application should
 *             not draw.
 */
bool DBGIsShowing(void) {
    return dbg.showing;
}

/**
 * @brief      Stop : no breakpoints, sound off, the screen showing the PC.
 */
static void _Stop(void) {
    _SetBreakpoints(DBG_NONE,DBG_NONE);
    cpuarm.breakHit = false;
    dbg.running = false;
    dbg.stepBreakpoint = DBG_NONE;
    dbg.codeAddress = cpuarm.pc;
    DBGPlatformSound(false);
    dbg.showing = true;
    _Redraw();
}

/**
 * @brief      Start running (F5, or stepping over a call). An instruction is run first, in case
 *             the PC is on a breakpoint.
 *
 * @return     Cycles run
 */
static int _Run(void) {
    const int cycles = (*dbg.machine->run)(1);
    _SetBreakpoints(dbg.breakpoint,dbg.stepBreakpoint);
    dbg.running = true;
    dbg.showing = false;
    DBGPlatformShow();                                                              // The display back.
    DBGPlatformSound(true);
    return cycles;
}

/**
 * @brief      Where step over should stop : after a BL, or a SWI, but for one with a string after it.
 *
 * @return     The address, or DBG_NONE to just single step.
 */
static uint32_t _StepOverAddress(void) {
    const uint32_t op = DBGPeekWord(cpuarm.pc),kind = (op >> 24) & 15;
    const bool isWriteS = (op & 0xFDFFFF) == 1;
    return (kind == 11 || (kind == 15 && !isWriteS)) ? cpuarm.pc + 4 : DBG_NONE;
}

// *******************************************************************************************
//
//                                          Keys
//
// *******************************************************************************************

static const uint8_t hexKeys[16] = {
    KEY_0,KEY_1,KEY_2,KEY_3,KEY_4,KEY_5,KEY_6,KEY_7,KEY_8,KEY_9,KEY_A,KEY_B,KEY_C,KEY_D,KEY_E,KEY_F
};
static bool wasDown[256];

#define PRESSED(k)  (keys[k] && !wasDown[k])

/**
 * @brief      The keys that work while it is stopped.
 *
 * @param[in]  keys  Those down, by USB code
 *
 * @return     true if the screen is to be drawn again.
 */
static bool _StoppedKeys(const bool *keys) {
    bool changed = false;
    for (int i = 0;i < 16;i++) {                                                    // Hex digits into the code address, with
        if (!PRESSED(hexKeys[i])) continue;                                         // SHIFT, CTRL or ALT the data address.
        uint32_t *a = KBDIsKeyDown(KBD_MODIFIER) ? &dbg.dataAddress : &dbg.codeAddress;
        *a = ((*a << 4) | i) & 0x3FFFFFF;
        changed = true;
    }
    if (PRESSED(KEY_F2)) { dbg.codeAddress = cpuarm.pc;changed = true; }            // F2 : back to the PC
    if (PRESSED(KEY_F5)) runRequest = true;                                         // F5 : run
    if (PRESSED(KEY_F7)) stepRequest = true;                                        // F7 : step
    if (PRESSED(KEY_F8)) {                                                          // F8 : step over a call
        dbg.stepBreakpoint = _StepOverAddress();
        if (dbg.stepBreakpoint == DBG_NONE) stepRequest = true; else runRequest = true;
    }
    if (PRESSED(KEY_F9)) {                                                          // F9 : the breakpoint here, or none if it was here.
        const uint32_t here = dbg.codeAddress & ~3;
        dbg.breakpoint = (dbg.breakpoint == here) ? DBG_NONE : here;
        changed = true;
    }
    if (PRESSED(KEY_UP) || PRESSED(KEY_DOWN)) {                                     // The memory, a screen up or down.
        dbg.dataAddress = (dbg.dataAddress + (PRESSED(KEY_UP) ? -0x80 : 0x80)) & 0x3FFFFFF;
        changed = true;
    }
    bool showing = !keys[KEY_TAB];                                                  // TAB held : the display.
    if (showing != dbg.showing) { dbg.showing = showing;changed = true; }
    return changed;
}

/**
 * @brief      Check the keys (at most once a millisecond), acting on those that have gone
 *             down : the keyboard state, as USB key codes, on the board and in the runtime.
 */
static void _Keys(void) {
    uint32_t now = COMClock();
    if (now == lastKeyCheck) return;
    lastKeyCheck = now;
    bool keys[256],changed = false;                                                 // The keys down, by USB code.
    for (int i = 0;i < 256;i++) keys[i] = KBDIsUSBKeyDown(i);
    if (PRESSED(KEY_SCROLLLOCK)) {                                                  // Scroll Lock : stop, or run
        enabled = true;
        if (dbg.running) _Stop(); else runRequest = true;
    } else if (!enabled) {                                                          // Off : only the Windows key, or
        if (keys[KEY_LEFTMETA] || keys[KEY_RIGHTMETA] ||                            // CTRL SHIFT ALT, which turn it on.
            ((keys[KEY_LEFTCTRL] || keys[KEY_RIGHTCTRL]) &&
             (keys[KEY_LEFTSHIFT] || keys[KEY_RIGHTSHIFT]) &&
             (keys[KEY_LEFTALT] || keys[KEY_RIGHTALT]))) DBGEnable();
    } else {
        if (PRESSED(KEY_F1)) resetRequest = true;                                   // F1 : reset
        if (!dbg.running) changed = _StoppedKeys(keys);
        else if (PRESSED(KEY_F6)) _Stop();                                          // F6 : stop
    }
    for (int i = 0;i < 256;i++) wasDown[i] = keys[i];
    if (changed) _Redraw();
}

// *******************************************************************************************
//
//                                      Running the machine
//
// *******************************************************************************************

/**
 * @brief      Run the machine, under the debugger.
 *
 * @param[in]  cycles  Cycles to run
 *
 * @return     Cycles run. When stopped it waits here, so it can return having run nothing
 *             only if the application has been closed, or when it stops.
 */
int DBGExecute(int cycles) {
    if (!started) {                                                                 // First time : set up, stopping if -debug.
        started = true;
        DBGPlatformStart();
        if (startStopped) _Stop();
    }
    _Keys();
    int done = 0;
    while (true) {
        if (resetRequest) {                                                         // F1
            resetRequest = false;
            (*dbg.machine->reset)();
            if (dbg.running) _SetBreakpoints(dbg.breakpoint,dbg.stepBreakpoint);
            dbg.codeAddress = cpuarm.pc;
            if (!dbg.running) _Redraw();
        }
        if (dbg.running) break;
        if (runRequest) {                                                           // F5, F8 on a call
            runRequest = false;
            done += _Run();
            break;
        }
        if (stepRequest) {                                                          // F7, F8 not on a call
            stepRequest = false;
            done += (*dbg.machine->run)(1);
            dbg.codeAddress = cpuarm.pc;
            _Redraw();
            return done;
        }
        if (!COMAppRunning()) return cycles;                                        // Closed : let the application end.
        COMUpdate();                                                                // Display, USB, keys.
        if (dbg.machine->idle != NULL) (*dbg.machine->idle)();                      // (Commands work in it too.)
        _Keys();
        if (COMClock() - lastDraw >= 100) _Redraw();
    }
    if (done < cycles) done += (*dbg.machine->run)(cycles - done);                  // Full speed.
    if (cpuarm.breakHit) _Stop();    // Stopped on a breakpoint.
    return done;
}
