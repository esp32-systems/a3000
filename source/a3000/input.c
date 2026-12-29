// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      input.c
//      Purpose :   Keys for the emulator itself, gamepads, and typing by itself
//      Date :      25th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Ctrl-Esc        Turn it off and on
//

#include <stdlib.h>
#include <string.h>
#include "a3000.h"
#include "arc_module.h"
#include "usb_keycodes.h"
#include "input.h"
#include "menu.h"
#ifdef CPU_DEBUGGER
#include "cpu_debugger.h"
#endif

#define CTRL            (0x11)                                                      // Either
#define READY_FRAMES    (250)                                                       // With the disk quiet for this long, it is ready for keys.
#define START_FRAMES    (1100)                                                      // RISC OS 3 has its desktop by then.
#define MADE_FRAMES     (50)                                                        // Its settings have been there, and right, for this long.
#define DELETE_FRAMES   (1500)                                                      // With 4M of memory to test first, it makes them after 610.
#define SHIFT_FRAMES    (350)
#define DEAD            (64)                                                        // A stick this near its middle is there

static volatile bool resetWanted = false,turboWanted = false;
static char *toType = NULL;
static int waitFrames = 0,startFrames = 0,resetFrames = 0,madeFrames = 0;
static bool isNew = false;                                                          // It has no settings yet.
static bool isStarting = false;

static void _KeyChanged(uint8_t code,uint8_t modifiers,bool isDown) {               // (This is in the keyboard's task.)
    if (!isDown || MENKey(code)) return;
    #ifdef CPU_DEBUGGER
    DBGKeyPressed(code);
    #endif
    if (code == KEY_ESC && (modifiers & CTRL)) resetWanted = true;
    if (code == KEY_F12 && (modifiers & CTRL)) turboWanted = true;
}

void INPInitialise(void) { KBDSetKeyHandler(_KeyChanged); }

void INPTypeWhenReady(const char *text) {
    free(toType);
    toType = strdup(text);
    waitFrames = 0;
    char *to = toType;
    for (const char *p = text;*p != '\0' && toType != NULL;p++) if (p[0] == '\\' && (p[1] == 'n' || p[1] == 'f')) { *to++ = (*++p == 'n') ? '\n' : '\f'; } else *to++ = *p;
    if (toType != NULL) *to = '\0';
}

/**
 * @param[in]  startsDisk  With SHIFT held, RISC OS starts the disk
 */
void INPRestart(bool startsDisk) {
    free(toType);toType = NULL;
    ARCReset();
    isNew = !CMOSLoad(SETCMOSName());                                               // With Delete held, RISC OS makes its settings the usual ones.
    resetFrames = startFrames = madeFrames = 0;
    isStarting = startsDisk;
    KEYHold(isNew ? KEY_DELETE : isStarting ? KEY_LEFTSHIFT : 0);
}

void INPFrame(void) {
    static bool again = false;
    if (isNew) { resetFrames++;madeFrames = CMOSIsMade() ? madeFrames + 1 : 0; }
    if (isNew && (madeFrames == MADE_FRAMES || resetFrames == DELETE_FRAMES)) {
        if (!CMOSIsMade() && !again) { again = true;INPRestart(isStarting);return; } // It was reset, so didn't see Delete.
        again = false;
        CMOSSave();
        isNew = false;KEYHold(0);
        if (isStarting) { ARCReset();KEYHold(KEY_LEFTSHIFT); }
        resetFrames = 0;
    }
    if (isStarting && !isNew && ++resetFrames == SHIFT_FRAMES) { isStarting = false;KEYHold(0); }
    waitFrames = (DSKIsBusy() || isNew || isStarting) ? 0 : waitFrames + 1;
    startFrames = isNew ? 0 : startFrames + 1;
    if (toType == NULL || waitFrames < READY_FRAMES || startFrames < START_FRAMES) return;
    KEYType(toType);
    free(toType);toType = NULL;
}

void INPUpdate(void) {
    for (int i = 0;i < 2;i++) {
        const HIDGAMEPAD *p = HIDReadGamepad(i);
        uint8_t bits = 0;
        if (p != NULL && p->connected) {
            const int x = (p->dx != 0) ? p->dx * 128 : p->lx,y = (p->dy != 0) ? p->dy * 128 : p->ly;
            bits = ((x < -DEAD) ? JOY_LEFT : 0) | ((x > DEAD) ? JOY_RIGHT : 0) | ((y < -DEAD) ? JOY_UP : 0) | ((y > DEAD) ? JOY_DOWN : 0) |
                   ((p->a || p->b) ? JOY_FIRE : 0) | ((p->x || p->y) ? JOY_SECOND : 0);
        }
        KEYSetJoystick(i,bits);
    }
    if (turboWanted) { turboWanted = false;ARCSetTurbo(!ARCGetTurbo()); }
    if (resetWanted) { resetWanted = false;INPRestart(false); }
}
