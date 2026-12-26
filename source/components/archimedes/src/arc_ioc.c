// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      arc_ioc.c
//      Purpose :   IOC : interrupts, the timers, and the keyboard's serial line
//      Date :      25th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      The timers count down at 2MHz, and start again from their latches after 0. Timers 0 and 1 then interrupt. Their counts
//      are worked out when they are wanted, and the machine runs the ARM until the next is due.
//
//      A byte takes 11 bits' time to the keyboard or from it, at 31250 a second.
//

#include <string.h>
#include "arc_module.h"

#define TICK            (ARC_CLOCK / 2000000)                                       // Cycles
#define BYTE_CYCLES     (ARC_CLOCK / 31250 * 11)
#define LATCHED         (0x7C)                                                      // Those of IRQ A that stay until they are cleared

#define ioc             (arc.ioc)

static void KEEPINRAM(_Lines)(void) {
    ioc.statusA |= IRQA_FORCE;ioc.statusF |= FIQ_FORCE;
    CPUARMSetIRQ(((ioc.statusA & ioc.maskA) | (ioc.statusB & ioc.maskB)) != 0);
    CPUARMSetFIQ((ioc.statusF & ioc.maskF) != 0);
}

void IOCReset(bool isPowerOn) {
    memset(&ioc,0,sizeof(ioc));
    ioc.control = 0x3F;
    ioc.statusA = isPowerOn ? IRQA_POWER_ON : 0;ioc.statusB = IRQB_KEY_SENT;
    for (int i = 0;i < 4;i++) { ioc.timer[i].start = ARCNow();ioc.timer[i].latch = 0xFFFF;ioc.timer[i].nextZero = ARCNow() + 0x10000 * TICK; }
    CMOSLines(true,true);
    _Lines();
}

static uint16_t _Count(const IOCTIMER *t,int64_t now) { return t->latch - (uint16_t)((now - t->start) / TICK % (t->latch + 1)); }

int64_t KEEPINRAM(IOCNext)(void) {
    int64_t next = (ioc.timer[0].nextZero < ioc.timer[1].nextZero) ? ioc.timer[0].nextZero : ioc.timer[1].nextZero;
    if (ioc.sentAt != 0 && ioc.sentAt < next) next = ioc.sentAt;
    return next;
}

void KEEPINRAM(IOCUpdate)(int64_t now) {
    if (now < IOCNext()) return;
    for (int i = 0;i < 2;i++) {
        IOCTIMER *t = &ioc.timer[i];
        if (now < t->nextZero) continue;
        const int64_t period = (int64_t)(t->latch + 1) * TICK;
        t->nextZero += ((now - t->nextZero) / period + 1) * period;
        ioc.statusA |= (i == 0) ? IRQA_TIMER0 : IRQA_TIMER1;
    }
    if (ioc.sentAt != 0 && now >= ioc.sentAt) {
        ioc.sentAt = 0;ioc.statusB |= IRQB_KEY_SENT;
        KEYReceive(ioc.sending);
    }
    _Lines();
}

static void _Set(uint8_t *status,uint8_t bits,bool on) {
    const uint8_t was = *status;
    *status = on ? was | bits : was & ~bits;
    if (*status != was) _Lines();
}

void KEEPINRAM(IOCSetA)(uint8_t bits,bool on) { _Set(&ioc.statusA,bits,on); }
void KEEPINRAM(IOCSetB)(uint8_t bits,bool on) { _Set(&ioc.statusB,bits,on); }
void KEEPINRAM(IOCSetF)(uint8_t bits,bool on) { _Set(&ioc.statusF,bits,on); }

void IOCFlyback(bool on) {
    if (on && !ioc.isFlyback) IOCSetA(IRQA_FLYBACK,true);
    ioc.isFlyback = on;
}

bool IOCKeyboardByte(uint8_t byte) {
    if (ioc.statusB & IRQB_KEY_IN) return false;
    ioc.received = byte;
    IOCSetB(IRQB_KEY_IN,true);
    return true;
}

/**
 * @brief      The control lines. C0 is the clock chip's data, C1 its clock, C2 that a disk drive is ready (or on the later
 *             models that its disk is of 1.6M), and C5 mutes the sound.
 */
static uint8_t _Control(void) {
    uint8_t lines = ioc.control | 0x18;
    if (!CMOSData()) lines &= ~0x01;
    if (arc.isLater ? !UPCIsHighDensity() : !DSKIsReady()) lines &= ~0x04;
    return lines | 0x40 | (ioc.isFlyback ? 0x80 : 0);
}

uint8_t KEEPINRAM(IOCRead)(uint32_t address) {
    const int64_t now = ARCNow();
    const IOCTIMER *t = &ioc.timer[(address >> 4) & 3];
    IOCUpdate(now);
    switch (address & 0x7C) {
        case 0x00:  return _Control();
        case 0x04:  IOCSetB(IRQB_KEY_IN,false);return ioc.received;
        case 0x10:  return ioc.statusA;
        case 0x14:  return ioc.statusA & ioc.maskA;
        case 0x18:  return ioc.maskA;
        case 0x20:  return ioc.statusB;
        case 0x24:  return ioc.statusB & ioc.maskB;
        case 0x28:  return ioc.maskB;
        case 0x30:  return ioc.statusF;
        case 0x34:  return ioc.statusF & ioc.maskF;
        case 0x38:  return ioc.maskF;
        case 0x40: case 0x50: case 0x60: case 0x70: return t->output;
        case 0x44: case 0x54: case 0x64: case 0x74: return t->output >> 8;
    }
    return 0;
}

void KEEPINRAM(IOCWrite)(uint32_t address,uint8_t d) {
    const int64_t now = ARCNow();
    IOCTIMER *t = &ioc.timer[(address >> 4) & 3];
    IOCUpdate(now);
    switch (address & 0x7C) {
        case 0x00:  ioc.control = d & 0x3F;CMOSLines((d & 2) != 0,(d & 1) != 0);break;
        case 0x04:  ioc.sending = d;ioc.sentAt = now + BYTE_CYCLES;IOCSetB(IRQB_KEY_SENT,false);break;
        case 0x14:  ioc.statusA &= ~(d & LATCHED);_Lines();break;
        case 0x18:  ioc.maskA = d;_Lines();break;
        case 0x28:  ioc.maskB = d;_Lines();break;
        case 0x38:  ioc.maskF = d;_Lines();break;
        case 0x40: case 0x50: case 0x60: case 0x70: t->latch = (t->latch & 0xFF00) | d;break;
        case 0x44: case 0x54: case 0x64: case 0x74: t->latch = (t->latch & 0x00FF) | (d << 8);break;
        case 0x48: case 0x58: case 0x68: case 0x78: t->start = now;t->nextZero = now + (int64_t)(t->latch + 1) * TICK;break;
        case 0x4C: case 0x5C: case 0x6C: case 0x7C: t->output = _Count(t,now);break;
    }
}
