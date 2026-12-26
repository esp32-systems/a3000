// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      arc_module.h
//      Purpose :   The BBC A3000 : an ARM2, MEMC, VIDC, IOC and a WD1772
//      Date :      25th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "common_module.h"
#include "cpuarm.h"
#include "wd1772_module.h"
#include "roms_module.h"

#define ARC_CLOCK       (8000000)                                                   // The ARM's, Hz
#define ARC_FRAME_US    (19968)                                                     // Usually
#define ARC_MOST_RAM    (4 * 1024 * 1024)
#define ARC_DRIVES      (2)
#define ARC_MAX_SPEED   (16)

typedef enum { ARC_A3000,ARC_A3010,ARC_A3020,ARC_A4000,ARC_MODELS } ARCMODEL;           // All but the first have an ARM250, and an 82C711

typedef enum { ROM_RISCOS3,ROM_RISCOS2,ARC_ROMS } ARCROM;                           // In the order that ARCSetROMs() has them

// *******************************************************************************************
//
//                                          MEMC
//
// *******************************************************************************************

typedef struct {
    uint32_t control;                                                               // The control register, as it was written
    uint32_t vinit,vstart,vend,cinit;                                               // Physical addresses
    uint32_t sstart,send;                                                           // The next buffer of sound,
    uint32_t sptr,sstartNow,sendNow;                                                // and the one being played
    bool isNextReady;
    int pageShift;                                                                  // 12 to 15 : 4K to 32K
    uint16_t logical[128];                                                          // Each physical page's
    uint8_t protection[128];
    bool isMapped[128];
    bool isROMAtZero;                                                               // After a reset
} MEMC;

#define MEMC_VIDEO_DMA  (0x400)
#define MEMC_SOUND_DMA  (0x800)
#define MEMC_OS_MODE    (0x1000)

// *******************************************************************************************
//
//                                          IOC
//
// *******************************************************************************************

#define IRQA_PRINTER    (0x04)
#define IRQA_INDEX      (0x04)                                                      // The later models' : a disk's hole has gone by
#define IRQA_FLYBACK    (0x08)
#define IRQA_POWER_ON   (0x10)
#define IRQA_TIMER0     (0x20)
#define IRQA_TIMER1     (0x40)
#define IRQA_FORCE      (0x80)
#define IRQB_SOUND      (0x02)
#define IRQB_SERIAL     (0x04)
#define IRQB_HARD_DISK  (0x20)                                                      // Any expansion card's
#define IRQB_IDE        (0x08)                                                      // The later models'
#define IRQB_FLOPPY     (0x10)                                                      // and this
#define IRQB_CHANGED    (0x10)                                                      // A disk has been taken out, or put in
#define IRQB_KEY_SENT   (0x40)
#define IRQB_KEY_IN     (0x80)
#define FIQ_DRQ         (0x01)                                                      // The disk controller's
#define FIQ_INTRQ       (0x02)
#define FIQ_FORCE       (0x80)

typedef struct {
    uint16_t latch,output;                                                          // What it starts again from, and the count that can be read
    int64_t start,nextZero;
} IOCTIMER;

typedef struct {
    uint8_t control;                                                                // C0 to C5, as written
    uint8_t statusA,maskA,statusB,maskB,statusF,maskF;
    IOCTIMER timer[4];
    uint8_t received,sending;                                                       // The keyboard's bytes
    int64_t sentAt;                                                                 // When it has gone. 0 : none is
    bool isFlyback;
} IOC;

// *******************************************************************************************
//
//                                          VIDC
//
// *******************************************************************************************

enum { HCR,HSWR,HBSR,HDSR,HDER,HBER,HCSR,HIR,VCR,VSWR,VBSR,VDSR,VDER,VBER,VCSR,VCER };  // Its timing registers

typedef struct {
    uint16_t palette[16],border,cursor[3];                                          // 13 bits each
    uint8_t stereo[8];
    uint32_t timing[16];
    uint8_t soundRate;                                                              // Microseconds for each byte, less 2
    uint32_t control;
} VIDC;

#define ARC_LINE_BYTES  (1152)
typedef struct {                                                                    // A line to be drawn. (The queue has them.)
    uint16_t line;                                                                  // From the picture's first. ARC_LINE_START : a frame starts
    uint16_t lines,width,bytes;                                                     // The whole picture's lines, and pixels across
    uint8_t depth,rate;                                                             // 0 to 3 for 1 to 8 bits, and of pixels : 0 to 3 for 8 to 24MHz
    bool isFast;                                                                    // Its lines are half as long as a television's.
    bool hasCursor;
    int16_t cursorAt;
    uint8_t cursor[8];
    uint16_t palette[16],colours[3],border;
    uint8_t data[ARC_LINE_BYTES];
} ARCLINE;
#define ARC_LINE_START  (0xFFFF)

typedef struct {
    uint8_t *ram;
    const uint8_t *rom;
    uint32_t ramSize,romSize;
    MEMC memc;
    IOC ioc;
    VIDC vidc;
    FDC fdc;
    bool isLater;                                                                   // Not an A3000
    int videoClock;                                                                 // kHz
    uint8_t latchA,latchB;                                                          // The disks', and the printer's
} ARCSTATE;

extern ARCSTATE arc;

typedef struct {
    uint64_t cycles,busy;                                                           // The ARM's, and microseconds
    uint32_t frames,drawn;
    int outOfStep;                                                                  // With the display, microseconds. -1 : not kept
} ARCSTATISTICS;

//      arc_machine.c
bool ARCInitialise(void);                                                           // false if there isn't enough memory
void ARCSetROMs(ROMFILE *roms);                                                     // In ARCROM's order, before ARCReset()
const char *ARCMissingROMs(void);                                                   // What it can't start without, or ""
void ARCSetModel(int model);                                                        // From the next reset
int ARCGetModel(void);
const char *ARCModelName(int model);
void ARCSetVGA(int on);                                                             // The later models' monitor, or it is a television
int ARCGetVGA(void);
bool ARCHasIDE(void);                                                               // Of its own
void ARCSetMemory(int k);                                                           // 1024, 2048 or 4096, from the next reset
int ARCGetMemory(void);
void ARCSetSystem(int version);                                                     // 3 or 2, RISC OS's, from the next reset
int ARCGetSystem(void);
void ARCReset(void);                                                                // Turn it off, and on
void ARCPressReset(void);                                                           // The button : memory is kept
void ARCSetTurbo(bool on);                                                          // The ARM has all the time there is
bool ARCGetTurbo(void);
void ARCAdjustTurbo(int taken,int most);                                            // After a frame, microseconds
void ARCRunFrame(bool draw);
int ARCFrameTime(void);                                                             // Of the last, microseconds
int64_t ARCClock(void);                                                             // Cycles since the start, but for turbo's
int64_t ARCNow(void);                                                               // and in the middle of a line
uint8_t ARCPeek(uint32_t address);                                                  // As supervisor mode sees it, but not the chips
void ARCPoke(uint32_t address,uint8_t data);
#ifdef CPU_DEBUGGER
void ARCSetIdle(void (*idle)(void));                                                // Tell the debugger about it, and what to call while it is stopped
#endif
//      arc_memc.c
void MEMCReset(void);
void MEMCWriteRegister(uint32_t address);
void MEMCWritePage(uint32_t address);
void MEMCEndROMAtZero(void);
uint32_t MEMCWhere(uint32_t physical);                                              // In the RAM
//      arc_ioc.c
void IOCReset(bool isPowerOn);
uint8_t IOCRead(uint32_t address);
void IOCWrite(uint32_t address,uint8_t data);
void IOCUpdate(int64_t now);
int64_t IOCNext(void);                                                              // When it next has something to do
void IOCSetA(uint8_t bits,bool on);                                                 // A line into each of its registers
void IOCSetB(uint8_t bits,bool on);
void IOCSetF(uint8_t bits,bool on);
void IOCFlyback(bool on);
bool IOCKeyboardByte(uint8_t byte);                                                 // From the keyboard. false if the last hasn't been read
//      arc_io.c
uint8_t IOReadChip(int select,uint32_t address);
void IOWriteChip(int select,uint32_t address,uint8_t data);
void IOReset(void);
//      arc_vidc.c
void VIDCReset(void);
void VIDCWrite(uint32_t data);
int VIDCLineCycles(void);
int VIDCFrameLines(void);
int VIDCSoundCycles(int line);                                                      // What the sound's takes, in a line of so many
int VIDCStartLine(int line,bool draw);                                              // Gives the cycles that its DMA takes from the ARM
//      arc_video.c
bool VIDInitialise(void);
bool VIDReady(void);                                                                // The last frame has all been drawn
void VIDFlush(void);                                                                // Wait until it has
void VIDRedraw(void);                                                               // All of the next
ARCLINE *VIDNext(void);                                                             // Fill this in,
void VIDQueue(void);                                                                // then draw it.
void VIDEnd(void);
//      arc_sound.c
bool AUDInitialise(int sampleRate);
void AUDAdvance(int64_t now);                                                       // MEMC's sound, until now
void AUDStart(void);                                                                // Its Sptr has been written.
void AUDFill(int16_t *stereo,int frames);
//      arc_keyboard.c
void KEYReset(void);
void KEYReceive(uint8_t byte);                                                      // From the A3000
void KEYUpdate(int64_t now);                                                        // Each line : what is waiting to be sent
void KEYScan(void);                                                                 // Each frame
void KEYType(const char *text);
bool KEYIsTyping(void);
void KEYHold(uint8_t usbKey);                                                       // While it starts. 0 for none
void KEYHoldJoystick(uint8_t bits);                                                 // As if a gamepad did
void KEYSetJoystick(int pad,uint8_t bits);
uint8_t KEYPortJoystick(int port);                                                  // The A3010's own
int KEYGetPad(void);                                                                // Which keys a gamepad is : see KEYPadName()
void KEYSetPad(int n);
const char *KEYPadName(void);
#define KEY_PADS        (5)
#define KEY_PAD_PORT    (4)                                                         // The A3010's joystick ports, and no keys
enum { JOY_LEFT = 1,JOY_RIGHT = 2,JOY_UP = 4,JOY_DOWN = 8,JOY_FIRE = 16,JOY_SECOND = 32 };
//      arc_cmos.c
void CMOSReset(void);
void CMOSLines(bool clock,bool data);
bool CMOSData(void);
bool CMOSLoad(const char *name);                                                    // false if it isn't there, so it is empty
bool CMOSIsMade(void);                                                              // false if RISC OS hasn't made its settings yet
bool CMOSUpdate(void);                                                              // Each frame : saves it, when it is quiet
void CMOSSave(void);
//      arc_disk.c
bool DSKInsert(int drive,const char *name);                                         // On the storage, or "" for none
bool DSKInsertData(int drive,const char *name,const uint8_t *data,int size);        // Or one that has been read
const char *DSKWhere(int drive);
bool DSKIsBusy(void);
void DSKReset(void);
void DSKSave(void);                                                                 // What was written
void DSKUpdate(void);                                                               // Each frame : saves it, when it is quiet
void DSKRun(int64_t now);
int64_t DSKNext(void);                                                              // When it next has something to do
void DSKLatch(void);                                                                // The latches have changed.
bool DSKIsReady(void);
bool DSKHasChanged(int drive);                                                      // It has been taken out or put in,
void DSKSeen(int drive);                                                            // until the head moves
uint8_t DSKRead(int reg);
void DSKWrite(int reg,uint8_t data);
//      arc_ide.c
bool IDEInsert(const char *name);                                                   // On the storage, or "" for none. Then ARCReset()
const char *IDEWhere(void);
bool IDEIsBusy(void);
void IDEReset(void);
void IDESave(void);                                                                 // What was written
void IDEUpdate(void);                                                               // Each frame
uint32_t IDERead(uint32_t address,bool isByte);                                     // The card's registers, $3000000 to $3003FFF
uint8_t IDEReadROM(uint32_t address);                                               // and its ROM
void IDEWrite(uint32_t address,uint32_t data);
uint32_t IDEReadPort(int port,bool isByte);                                         // As a PC has them : $1F0 to $1F7, and $3F6
void IDEWritePort(int port,uint32_t data);
//      arc_upc.c
void UPCReset(void);
uint32_t UPCRead(uint32_t address,bool isByte);                                     // $3010000 to $302FFFF
void UPCWrite(uint32_t address,uint32_t data);
int64_t UPCNext(void);
void UPCRun(int64_t now);
bool UPCIsBusy(void);
bool UPCIsHighDensity(void);                                                        // The disk in the drive that is selected is
//      arc_run.c
bool ARCUpdate(void);                                                               // Run a frame, if it is time for one
void ARCSetSpeed(int times);                                                        // 0 is flat out
int ARCGetSpeed(void);
void ARCPause(bool on);
bool ARCIsPaused(void);
void ARCRunFrames(uint32_t frames);                                                 // Then pause
uint32_t ARCFramesLeft(void);
void ARCDrawNextFrame(void);
ARCSTATISTICS *ARCGetStatistics(void);
