// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      arc_io.c
//      Purpose :   The chips on IOC's selects : the disk controller, latches and serial port
//      Date :      25th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//          1   The WD1772              5   The printer's data, and the latches
//          2   Econet : not fitted     6   The expansion cards' interrupts : none
//          3   The 6551 : nothing is connected to it
//          4   The hard disk's card (arc_ide.c)
//
//      The later models have none of 1 and 3 (theirs are in the 82C711), and other things on 5 :
//
//          $48         The clock of the picture (bits 2 and 3), and which way its syncs go
//          $50         Which machine it is : 5             $70         Which monitor is plugged in
//          $58         Clears the printer's interrupt      $78 $7C     The A3010's joysticks
//

#include <string.h>
#include "arc_module.h"

#define MONITOR_VGA     (0x0E)                                                      // Its pins. With none of them connected,
#define MONITOR_TV      (0x0F)                                                      // RISC OS uses a television's timing.
#define NO_JOYSTICK     (0xFF)

#define ACIA_EMPTY      (0x10)                                                      // It can be given another byte.
#define ACIA_NO_DCD     (0x20)
#define ACIA_NO_DSR     (0x40)

static bool isVGA = false;
void ARCSetVGA(int on) { isVGA = on != 0; }
int ARCGetVGA(void) { return isVGA; }

static uint8_t _ReadLater(uint32_t address) {
    switch (address & 0xFC) {
        case 0x50:  return 0x05;
        case 0x70:  return 0xF0 | (isVGA ? MONITOR_VGA : MONITOR_TV);
        case 0x78:  return (ARCGetModel() == ARC_A3010) ? KEYPortJoystick(0) : NO_JOYSTICK;
        case 0x7C:  return (ARCGetModel() == ARC_A3010) ? KEYPortJoystick(1) : NO_JOYSTICK;
    }
    return 0xFF;
}

static void _WriteLater(uint32_t address,uint8_t d) {
    static const int clocks[4] = { 24000,25175,36000,24000 };
    if ((address & 0xFC) == 0x48) arc.videoClock = clocks[(d >> 2) & 3];
}

static uint8_t aciaCommand,aciaControl,cardMask;

void IOReset(void) {
    arc.latchA = 0xFF;arc.latchB = 0;
    arc.videoClock = 24000;
    aciaCommand = 2;aciaControl = cardMask = 0;
    DSKLatch();
}

uint8_t KEEPINRAM(IOReadChip)(int select,uint32_t address) {
    const int reg = (address >> 2) & 3;
    if (arc.isLater && (select == 1 || select == 3)) return 0xFF;
    if (arc.isLater && select == 5) return _ReadLater(address);
    switch (select) {
        case 1:     return DSKRead(reg);
        case 3:     return (reg == 1) ? ACIA_EMPTY | ACIA_NO_DCD | ACIA_NO_DSR : (reg == 2) ? aciaCommand : (reg == 3) ? aciaControl : 0;
        case 4:     return IDEReadROM(address);
        case 5:     return ((address & 0xFC) == 0x18 || (address & 0xFC) == 0x40 || (address & 0xFC) == 0x50) ? 0 : 0xFF; // ($50 : a later chip's name)
        case 6:     return (reg & 1) ? cardMask : 0;
    }
    return 0xFF;
}

void KEEPINRAM(IOWriteChip)(int select,uint32_t address,uint8_t d) {
    const int reg = (address >> 2) & 3;
    if (arc.isLater && (select == 1 || select == 3)) return;
    if (arc.isLater && select == 5) { _WriteLater(address,d);return; }
    switch (select) {
        case 1:     DSKWrite(reg,d);break;
        case 3:     if (reg == 1) aciaCommand = (aciaCommand & 0xE0) | 2; else if (reg == 2) aciaCommand = d; else if (reg == 3) aciaControl = d;break;
        case 5:
            if ((address & 0xFC) == 0x18) { arc.latchB = d;DSKLatch(); }
            if ((address & 0xFC) == 0x40) { arc.latchA = d;DSKLatch(); }
            break;
        case 6:     if (reg & 1) cardMask = d;break;
    }
}
