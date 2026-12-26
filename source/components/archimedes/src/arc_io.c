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

#include <string.h>
#include "arc_module.h"

#define ACIA_EMPTY      (0x10)                                                      // It can be given another byte.
#define ACIA_NO_DCD     (0x20)
#define ACIA_NO_DSR     (0x40)

static uint8_t aciaCommand,aciaControl,cardMask;

void IOReset(void) {
    arc.latchA = 0xFF;arc.latchB = 0;
    aciaCommand = 2;aciaControl = cardMask = 0;
    DSKLatch();
}

uint8_t KEEPINRAM(IOReadChip)(int select,uint32_t address) {
    const int reg = (address >> 2) & 3;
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
