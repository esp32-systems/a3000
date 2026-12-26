// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      arc_ide.c
//      Purpose :   A hard disk : an expansion card, with IDE on it
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      An A3000 had none of its own, but could have a card. This isn't any one that was made. RISC OS 3.11's ADFS can use the A5000's
//      own controller, or one on a card, and finds out where that is by asking the modules : there is one in this card's ROM to
//      tell it (card/hardcard.s). The disk is drive 4, if RISC OS's settings say that there is one (IDEDiscs), which arc_cmos.c
//      sees to. RISC OS 2 doesn't know of IDE.
//
//          $3240000    The ROM, a byte to each word. Bit 0 of the first is its interrupt, which is also IOC's IRQ B bit 5
//          $3002000    The disk's registers, a word apart, and its other status is $818 after them, as a PC's $3F6 is after $1F0
//
//      An A3020 or A4000 has IDE of its own, in the 82C711 (arc_upc.c), with the same registers at a PC's ports. Then there is no
//      card. An A3010 has neither, so it has the card.
//
//      The registers are the usual ones : data (16 bits, on the bus's low half when read and its high when written), error,
//      count, sector, cylinder (two), drive and head, and status or command. Each sector is read from the file, or written to
//      it, as it is wanted. A command is done at once, as RISC OS waits for the interrupt or looks at the status.
//
//      The file has only the sectors. Its shape is in RISC OS's own disc record, at $DC0, or if there isn't one it is 16 heads
//      of 63 sectors.
//

#include <string.h>
#include "arc_module.h"
#include "storage_module.h"
#include "arc_card.h"

#define SECTOR          (512)
#define MOST_SECTORS    (0x100000)                                                  // 512M, all that RISC OS 3.11 can use
#define SAVE_FRAMES     (50)

#define ERR             (0x01)
#define DRQ             (0x08)
#define SEEK_DONE       (0x10)
#define READY           (0x40)
#define ABORTED         (0x04)
#define NOT_FOUND       (0x10)
#define NO_INTERRUPT    (0x02)

static char where[FS_MAXFILENAMESIZE+1];
static int32_t file = -1;
static uint32_t sectors;                                                            // All of it
static int cylinders,heads,perTrack;                                                // Its shape,
static int useHeads,usePerTrack;                                                    // and as it has been told to have

static struct {
    uint8_t error,count,sector,cylinderLow,cylinderHigh,drive,status,control;
    bool interrupt,isWriting;
    int at,left;                                                                    // In the buffer, and sectors after it
    uint32_t next;                                                                  // Where the buffer goes, or the next comes from
    uint8_t buffer[SECTOR];
} ide;
static bool isUnsaved = false;
static int quiet = 0;

const char *IDEWhere(void) { return where; }
bool IDEIsBusy(void) { return quiet < 5 && file >= 0; }

static bool _Interrupts(void) { return ide.interrupt && !(ide.control & NO_INTERRUPT); }
static void _Lines(void) { IOCSetB(ARCHasIDE() ? IRQB_IDE : IRQB_HARD_DISK,_Interrupts()); }

uint8_t IDEReadROM(uint32_t address) {                                              // Only there if there is a disk
    const uint32_t n = (address & 0xFFFF) >> 2;
    if (ARCHasIDE()) return 0xFF;
    if (file < 0 || n >= sizeof(cardROM)) return (address & 0xC000) || file < 0 ? 0xFF : 0;
    return cardROM[n] | ((n == 0 && _Interrupts()) ? 1 : 0);
}

/**
 * @brief      Put a hard disk in, from the storage, or take it out. It should be reset after it.
 */
bool IDEInsert(const char *name) {
    if (file >= 0) FSClose(file);
    file = -1;where[0] = '\0';sectors = 0;
    if (name[0] == '\0') return true;
    const int32_t h = STGIsAvailable() ? FSOpenMode((char *)name,FSMODE_READ | FSMODE_WRITE) : -1;
    if (h < 0) return false;
    const int32_t size = FSSize(h);
    uint8_t record[32];
    if (size < 64 * 1024 || FSSeek(h,0xDC0) < 0 || FSRead(h,record,sizeof(record)) != sizeof(record)) { FSClose(h);return false; }
    sectors = size / SECTOR;
    if (sectors > MOST_SECTORS) sectors = MOST_SECTORS;
    heads = 16;perTrack = 63;
    if (record[0] == 9 && record[1] >= 4 && record[1] <= 63 && record[2] >= 1 && record[2] <= 16) { perTrack = record[1];heads = record[2]; }
    cylinders = sectors / (heads * perTrack);
    if (cylinders == 0) { heads = 1;perTrack = 16;cylinders = sectors / 16; }
    file = h;
    snprintf(where,sizeof(where),"%s",name);
    return true;
}

void IDEReset(void) {
    const uint8_t control = ide.control;
    memset(&ide,0,sizeof(ide));
    ide.control = control & ~4;
    ide.error = ide.count = ide.sector = 1;                                         // (Its test was all right.)
    ide.status = READY | SEEK_DONE;
    useHeads = heads;usePerTrack = perTrack;
    _Lines();
}

void IDEUpdate(void) {                                                              // Each frame : when it is quiet, all that was written is kept.
    if (quiet < SAVE_FRAMES) quiet++;
    if (quiet == SAVE_FRAMES && isUnsaved) IDESave();
}
void IDESave(void) {
    if (!isUnsaved || file < 0) return;
    isUnsaved = false;
    FSClose(file);
    file = FSOpenMode(where,FSMODE_READ | FSMODE_WRITE);
}

static void _End(uint8_t error) {
    ide.error = error;
    ide.status = READY | SEEK_DONE | (error ? ERR : 0);
    ide.interrupt = true;
}

static bool _FindSector(void) {                                                     // From the registers
    const int head = ide.drive & 15,cylinder = ide.cylinderLow | (ide.cylinderHigh << 8);
    if (ide.drive & 0x40) ide.next = ide.sector | (cylinder << 8) | ((uint32_t)head << 24);
    else {
        if (ide.sector == 0 || ide.sector > usePerTrack || head >= useHeads) return false;
        ide.next = (cylinder * useHeads + head) * usePerTrack + ide.sector - 1;
    }
    return ide.next < sectors;
}

static void _SetRegisters(uint32_t n) {                                             // They say where it got to.
    if (ide.drive & 0x40) {
        ide.sector = n;ide.cylinderLow = n >> 8;ide.cylinderHigh = n >> 16;ide.drive = (ide.drive & 0xF0) | ((n >> 24) & 15);
    } else {
        const int track = n / usePerTrack;
        ide.sector = n % usePerTrack + 1;ide.drive = (ide.drive & 0xF0) | (track % useHeads);
        ide.cylinderLow = track / useHeads;ide.cylinderHigh = (track / useHeads) >> 8;
    }
}

static void _ReadNext(void) {
    if (ide.next >= sectors) { _End(NOT_FOUND);return; }
    if (FSSeek(file,ide.next * SECTOR) < 0 || FSRead(file,ide.buffer,SECTOR) != SECTOR) { _End(0x40);return; }
    _SetRegisters(ide.next);
    ide.next++;ide.left--;ide.at = 0;
    ide.status = READY | SEEK_DONE | DRQ;ide.interrupt = true;
}

static void _Word(int n,uint16_t v) { ide.buffer[n * 2] = v;ide.buffer[n * 2 + 1] = v >> 8; }
static void _Text(int n,int words,const char *s) {
    for (int i = 0;i < words * 2;i++) ide.buffer[(n * 2 + i) ^ 1] = (*s != '\0') ? *s++ : ' ';
}

static void _Identify(void) {
    memset(ide.buffer,0,SECTOR);
    _Word(0,0x0040);_Word(1,cylinders);_Word(3,heads);_Word(4,perTrack * SECTOR);_Word(5,SECTOR);_Word(6,perTrack);
    _Text(10,10,"1");_Text(23,4,"1.0");_Text(27,20,"Emulated hard disk");
    _Word(47,1);_Word(49,0x0200);_Word(53,1);
    const uint32_t now = (uint32_t)useHeads * usePerTrack * cylinders;
    _Word(54,cylinders);_Word(55,useHeads);_Word(56,usePerTrack);_Word(57,now);_Word(58,now >> 16);
    _Word(60,sectors);_Word(61,sectors >> 16);
    ide.at = ide.left = 0;ide.isWriting = false;
    ide.status = READY | SEEK_DONE | DRQ;ide.interrupt = true;
}

static void _Command(uint8_t command) {
    ide.error = 0;ide.interrupt = false;ide.isWriting = false;
    ide.left = (ide.count == 0) ? 256 : ide.count;
    if ((command & 0xF0) == 0x10) command = 0x10;                                   // To cylinder 0. (The low bits were its speed.)
    if ((command & 0xF0) == 0x70) command = 0x70;
    switch (command) {
        case 0x20: case 0x21:                                                       // Read
            if (_FindSector()) _ReadNext(); else _End(NOT_FOUND);
            break;
        case 0x30: case 0x31:                                                       // Write : the first doesn't interrupt until it is all here.
            if (!_FindSector()) { _End(NOT_FOUND);break; }
            ide.isWriting = true;ide.at = 0;ide.status = READY | SEEK_DONE | DRQ;
            break;
        case 0x40: case 0x41: case 0x70:                                            // Check, and seek
            if (!_FindSector()) { _End(NOT_FOUND);break; }
            if (command != 0x70 && ide.next + ide.left > sectors) { _End(NOT_FOUND);break; }
            if (command != 0x70) _SetRegisters(ide.next + ide.left - 1);
            _End(0);
            break;
        case 0x10: ide.cylinderLow = ide.cylinderHigh = 0;_End(0);break;
        case 0x90: _End(0);ide.error = 1;break;                                     // Test itself
        case 0x91:                                                                  // Have this shape
            if (ide.count != 0) { usePerTrack = ide.count;useHeads = (ide.drive & 15) + 1; }
            _End(0);
            break;
        case 0xEC: _Identify();break;
        case 0xE0: case 0xE1: case 0xE2: case 0xE3: case 0x94: case 0x95: case 0x96: case 0x97: case 0xEF: case 0xE7: // Its motor, and settings
            _End(0);break;
        case 0xE5: case 0x98: ide.count = 0xFF;_End(0);break;                       // Is its motor on ?
        default: _End(ABORTED);break;
    }
}

static void _EndOfBuffer(void) {
    if (!ide.isWriting) {
        if (ide.left > 0) _ReadNext(); else ide.status = READY | SEEK_DONE;
        return;
    }
    if (ide.next >= sectors) { _End(NOT_FOUND);return; }
    if (FSSeek(file,ide.next * SECTOR) < 0 || FSWrite(file,ide.buffer,SECTOR) != SECTOR) { _End(0x40);return; }
    isUnsaved = true;
    _SetRegisters(ide.next);
    ide.next++;ide.at = 0;
    _End(0);
    if (--ide.left > 0) ide.status |= DRQ; else ide.isWriting = false;
}

static bool _IsHere(void) { return file >= 0 && !(ide.drive & 0x10); }              // There is no second one.

uint32_t KEEPINRAM(IDERead)(uint32_t address,bool isByte) {
    if (ARCHasIDE() || (address & 0x3000) != 0x2000) return isByte ? 0xFF : 0xFFFFFFFF;
    return IDEReadPort(((address >> 2) & 0x7FF) + 0x1F0,isByte);
}

uint32_t KEEPINRAM(IDEReadPort)(int port,bool isByte) {
    if (file < 0 || (port > 0x1F7 && port != 0x3F6)) return isByte ? 0xFF : 0xFFFFFFFF;
    quiet = 0;
    if (port == 0x1F0) {
        if (!(ide.status & DRQ) || ide.isWriting || !_IsHere()) return 0;
        const uint32_t d = ide.buffer[ide.at] | (ide.buffer[ide.at + 1] << 8);
        ide.at += 2;
        if (ide.at == SECTOR) { _EndOfBuffer();_Lines(); }
        return isByte ? d & 0xFF : d * 0x10001;
    }
    uint8_t d = 0;
    switch (port) {
        case 0x1F1: d = ide.error;break;
        case 0x1F2: d = ide.count;break;
        case 0x1F3: d = ide.sector;break;
        case 0x1F4: d = ide.cylinderLow;break;
        case 0x1F5: d = ide.cylinderHigh;break;
        case 0x1F6: d = ide.drive | 0xA0;break;
        case 0x1F7: d = _IsHere() ? ide.status : 0;ide.interrupt = false;_Lines();break;
        case 0x3F6: d = _IsHere() ? ide.status : 0;break;
    }
    return isByte ? d : d * 0x01010101u;
}

void KEEPINRAM(IDEWrite)(uint32_t address,uint32_t data) {
    if (!ARCHasIDE() && (address & 0x3000) == 0x2000) IDEWritePort(((address >> 2) & 0x7FF) + 0x1F0,data);
}

void KEEPINRAM(IDEWritePort)(int port,uint32_t data) {
    const uint8_t d = data >> 16;
    if (file < 0) return;
    quiet = 0;
    switch (port) {
        case 0x1F0:
            if (!(ide.status & DRQ) || !ide.isWriting || !_IsHere()) return;
            ide.buffer[ide.at] = data >> 16;ide.buffer[ide.at + 1] = data >> 24;
            ide.at += 2;
            if (ide.at == SECTOR) { _EndOfBuffer();_Lines(); }
            break;
        case 0x1F2: ide.count = d;break;
        case 0x1F3: ide.sector = d;break;
        case 0x1F4: ide.cylinderLow = d;break;
        case 0x1F5: ide.cylinderHigh = d;break;
        case 0x1F6: ide.drive = d;break;
        case 0x1F7: if (_IsHere()) { _Command(d);_Lines(); } break;
        case 0x3F6:
            if ((ide.control & 4) && !(d & 4)) { ide.control = d;IDEReset(); }      // The end of a reset
            ide.control = d;_Lines();
            break;
    }
}
