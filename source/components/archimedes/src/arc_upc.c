// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      arc_upc.c
//      Purpose :   The A3010, A3020 and A4000's 82C711 : the floppy disks, IDE, serial and parallel ports in one chip
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      It was made for PCs, so it has a PC's ports. Port p is at $3010000 + p * 4 :
//
//          $1F0-$1F7 $3F6      IDE (arc_ide.c). Not in an A3010
//          $278-$27A           The parallel port. Nothing is connected to it
//          $3F0 $3F1           Setting it up : a register's number, and what is in it, between $55 twice and $AA
//          $3F2-$3F7           The floppy disks : what a PC calls its 765
//          $3F8-$3FF           The serial port. Nothing is connected to it
//
//          $3012000-$3017FFF   A floppy disk's byte. Each is a FIQ
//          $302A000            The same, and it is the last
//
//      The 765 is given a command of up to 9 bytes, then perhaps moves a disk's bytes, then has up to 7 bytes of results. The
//      disks are the tracks that the WD1772 has too (arc_disk.c). One of 500000 bits a second has tracks twice as long, and only
//      this can read it. Sectors come as soon as they are wanted, after a short wait, but at the disk's own speed.
//

#include <string.h>
#include "arc_module.h"

#define US              (ARC_CLOCK / 1000000)
#define TURN            ((int64_t)200000 * US)                                      // Once round
#define PULSE           (4000 * US)                                                 // How long its hole is there
#define FIND_TIME       (1500 * US)                                                 // Until a sector comes
#define NO_TIME         (INT64_MAX)
#define DOUBLE_DENSITY  (6250)

#define MSR_READY       (0x80)                                                      // The status register : a byte can go,
#define MSR_READS       (0x40)                                                      // and this way
#define MSR_NO_DMA      (0x20)
#define MSR_BUSY        (0x10)
#define DOR_RUN         (0x04)                                                      // It isn't being reset
#define DOR_REQUESTS    (0x08)                                                      // It may interrupt

#define ST0_ABNORMAL    (0x40)
#define ST0_INVALID     (0x80)
#define ST0_CHANGED     (0xC0)
#define ST0_SEEK_END    (0x20)
#define ST0_NO_TRACK_0  (0x10)
#define ST0_NOT_READY   (0x08)
#define ST1_NO_MARK     (0x01)
#define ST1_PROTECTED   (0x02)
#define ST1_NO_DATA     (0x04)
#define ST1_BAD_CRC     (0x20)
#define ST1_PAST_END    (0x80)
#define ST2_NO_MARK     (0x01)
#define ST2_WRONG_TRACK (0x10)
#define ST2_BAD_CRC     (0x20)
#define ST2_DELETED     (0x40)

typedef enum { WAITS,TAKING,MOVING,ANSWERING } PHASE;                               // For a command, its bytes, a disk's, or for its results to be read

static struct {
    uint8_t index,config[16];int unlocked;bool isConfig;
    uint8_t dor,rate;
    PHASE phase;
    uint8_t command[9],result[7];int got,wants,at,results;
    uint8_t interrupts[4];int interruptCount;                                       // What "sense interrupt" has yet to say
    uint8_t track[4];                                                               // Where it thinks that each drive is,
    uint8_t head[4];                                                                // and where it is
    int seeking,seekTo;int64_t seekAt;                                              // -1 : none is
    bool interrupt,request,isLast;
    int64_t nextAt;                                                                 // When a byte, or the end, is due
    uint8_t *sector;int size,position;                                              // The sector's place in the track
    uint8_t held;
    bool isWriting,isFormatting,isID;
    int turn;                                                                       // Which of the track's sectors "read ID" says next
    uint8_t ids[64 * 4];int idCount;                                                // To format
    int64_t period;
    uint8_t serial[8],divisor[2],parallel[3];
    bool isPulse;int64_t pulseAt;                                                   // Its hole is there, and when that changes
} upc;

static const uint8_t lengths[32] = { 0,0,9,3,2,9,9,2,1,9,2,0,9,6,0,3,1,9,0,0,0,0,0,0,0,9,0,0,0,9,0,0 };

static FDCDISK *_Disk(void) {                                                       // In the drive that the command is for
    const int drive = upc.command[1] & 3;
    if (drive >= ARC_DRIVES || arc.fdc.disk[drive].data == NULL || !(upc.dor & (0x10 << drive))) return NULL;
    return &arc.fdc.disk[drive];
}

static void _Lines(void) {
    const bool may = (upc.dor & DOR_REQUESTS) != 0;
    IOCSetF(FIQ_DRQ,upc.request && may);
    IOCSetB(IRQB_FLOPPY,upc.interrupt && may);
}

static uint16_t _CRC(const uint8_t *from,int count) {
    uint16_t crc = 0xFFFF;
    while (count-- > 0) { crc ^= *from++ << 8;for (int i = 0;i < 8;i++) crc = (crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1; }
    return crc;
}

// *******************************************************************************************
//
//                                       Finding sectors
//
// *******************************************************************************************

static uint8_t *_Track(FDCDISK *d) {                                                // NULL if this can't be read, at this speed
    const int side = (upc.command[1] >> 2) & 1,track = upc.head[upc.command[1] & 3];
    const bool isHigh = d->trackSize > DOUBLE_DENSITY;
    if (isHigh != ((upc.rate & 3) == 0) || (!isHigh && (upc.rate & 3) != 2)) return NULL;
    if (!(upc.command[0] & 0x40) || side >= d->sides || track >= d->tracks) return NULL;
    return d->data + (side * d->tracks + track) * d->trackSize;
}

static uint8_t *_FindID(uint8_t *track,int size,int from) {                         // The next, from here. It points at the cylinder
    for (int at = from;at + 10 < size;at++)
        if (track[at] == 0xA1 && track[at + 1] == 0xA1 && track[at + 2] == 0xA1 && track[at + 3] == 0xFE) return track + at + 4;
    return NULL;
}

static uint8_t *_FindSector(FDCDISK *d,uint8_t *track,uint8_t *st1,uint8_t *st2) {  // Its data, or NULL and why
    const int end = d->trackSize;
    *st1 = ST1_NO_MARK;*st2 = 0;
    for (uint8_t *id = _FindID(track,end,0);id != NULL;id = _FindID(track,end,(int)(id - track))) {
        *st1 = ST1_NO_DATA;
        if (id[2] != upc.command[4] || id[3] != upc.command[5] || id[1] != upc.command[3]) continue;
        if (id[0] != upc.command[2]) { *st2 = ST2_WRONG_TRACK;continue; }
        const int size = 128 << (id[3] & 7);
        for (uint8_t *p = id + 6;p < id + 60 && p + 6 + size <= track + end;p++) {
            if (p[0] != 0xA1 || p[1] != 0xA1 || p[2] != 0xA1 || (p[3] != 0xFB && p[3] != 0xF8)) continue;
            const uint16_t crc = _CRC(p,size + 4);
            *st1 = 0;*st2 = (p[3] == 0xF8) ? ST2_DELETED : 0;
            if (!upc.isWriting && (p[size + 4] != crc >> 8 || p[size + 5] != (crc & 0xFF))) { *st1 = ST1_BAD_CRC;*st2 |= ST2_BAD_CRC; }
            return p + 4;
        }
        *st1 = ST1_NO_MARK;*st2 = ST2_NO_MARK;
        return NULL;
    }
    return NULL;
}

// *******************************************************************************************
//
//                                         Commands
//
// *******************************************************************************************

static void _Answer(int count) { upc.phase = (count > 0) ? ANSWERING : WAITS;upc.results = count;upc.at = 0;upc.nextAt = NO_TIME;upc.request = false; }

static void _End(uint8_t st0,uint8_t st1,uint8_t st2) {                             // Of one that a disk was needed for
    upc.result[0] = st0 | (upc.command[1] & 7);upc.result[1] = st1;upc.result[2] = st2;
    memcpy(upc.result + 3,upc.command + 2,4);
    upc.interrupt = true;
    _Answer(7);
}

static void _Interrupt(uint8_t st0) {
    if (upc.interruptCount < 4) upc.interrupts[upc.interruptCount++] = st0;
    upc.interrupt = true;
}

static void _StartSector(void) {
    uint8_t st1,st2;
    FDCDISK *d = _Disk();
    uint8_t *track = (d == NULL) ? NULL : _Track(d);
    if (track == NULL) { _End(ST0_ABNORMAL,ST1_NO_MARK,0);return; }
    if (upc.isWriting && d->isProtected) { _End(ST0_ABNORMAL,ST1_PROTECTED,0);return; }
    upc.sector = _FindSector(d,track,&st1,&st2);
    if (upc.sector == NULL || st1 != 0) { _End(ST0_ABNORMAL,st1,st2);return; }
    upc.size = 128 << (upc.command[5] & 7);upc.position = 0;
    if (upc.isWriting) { upc.request = true;upc.nextAt = NO_TIME; }                 // The first byte is asked for at once
}

static void _Finish(void) {                                                         // It was told that the last byte was the last
    if (upc.isWriting) {
        FDCDISK *d = _Disk();
        while (upc.position < upc.size) upc.sector[upc.position++] = 0;
        const uint16_t crc = _CRC(upc.sector - 4,upc.size + 4);
        upc.sector[upc.size] = crc >> 8;upc.sector[upc.size + 1] = crc;
        if (d != NULL) d->isChanged[(upc.command[1] >> 2) & 1][upc.head[upc.command[1] & 3]] = true;
    }
}

static void _NextSector(void) {
    if (upc.isWriting) _Finish();
    if (upc.isLast) { upc.command[4]++;_End(0,0,0);return; }
    if (upc.command[4] == upc.command[6]) {                                         // The last that it was told of, on this side
        if ((upc.command[0] & 0x80) && !(upc.command[1] & 4)) { upc.command[1] |= 4;upc.command[3] = 1;upc.command[4] = 1; }
        else { _End(ST0_ABNORMAL,ST1_PAST_END,0);return; }
    } else upc.command[4]++;
    upc.sector = NULL;upc.nextAt = ARCNow() + FIND_TIME / 4;
}

static void _Format(void) {                                                         // A whole track, from its sectors' four bytes each
    FDCDISK *d = _Disk();
    uint8_t *track = (d == NULL) ? NULL : _Track(d);
    if (track == NULL) { _End(ST0_ABNORMAL,ST1_NO_MARK,0);return; }
    if (d->isProtected) { _End(ST0_ABNORMAL,ST1_PROTECTED,0);return; }
    const int size = 128 << (upc.command[2] & 7),all = upc.command[3];
    int gap = upc.command[4];
    const int room = (d->trackSize - 60) / (all ? all : 1) - size - 62;
    if (gap > room) gap = room;
    if (gap < 0) { _End(ST0_ABNORMAL,ST1_NO_MARK,0);return; }
    memset(track,0x4E,d->trackSize);
    uint8_t *p = track + 40;
    for (int i = 0;i < all;i++) {
        memset(p,0,12);p += 12;
        memset(p,0xA1,3);p[3] = 0xFE;memcpy(p + 4,upc.ids + i * 4,4);
        uint16_t crc = _CRC(p,8);
        p[8] = crc >> 8;p[9] = crc;p += 10 + 22;
        memset(p,0,12);p += 12;
        memset(p,0xA1,3);p[3] = 0xFB;memset(p + 4,upc.command[5],size);
        crc = _CRC(p,size + 4);
        p[size + 4] = crc >> 8;p[size + 5] = crc;p += size + 6 + gap;
    }
    d->isChanged[(upc.command[1] >> 2) & 1][upc.head[upc.command[1] & 3]] = true;
    _End(0,0,0);
}

static void _Seek(int drive,int to) {
    upc.seeking = drive;upc.seekTo = to;
    upc.seekAt = ARCNow() + (int64_t)3000 * US * (1 + abs(to - upc.head[drive]));
}

static void _Do(void) {                                                             // All of a command's bytes are here.
    const int drive = upc.command[1] & 3;
    upc.isLast = upc.isWriting = upc.isFormatting = upc.isID = false;
    upc.period = (((upc.rate & 3) == 0) ? 16 : 32) * US;
    switch (upc.command[0] & 0x1F) {
        case 0x03: _Answer(0);break;                                                // Its step rate
        case 0x04:                                                                  // How is a drive ?
            upc.result[0] = 0x28 | (upc.command[1] & 7) | ((drive < ARC_DRIVES && upc.head[drive] == 0) ? 0x10 : 0) |
                            ((drive < ARC_DRIVES && arc.fdc.disk[drive].isProtected) ? 0x40 : 0);
            _Answer(1);
            break;
        case 0x07: _Answer(0);_Seek(drive,0);upc.track[drive] = 0;break;
        case 0x0F: _Answer(0);_Seek(drive,upc.command[2]);break;
        case 0x08:                                                                  // Why did it interrupt ?
            if (upc.interruptCount == 0) { upc.result[0] = ST0_INVALID;upc.interrupt = false;_Answer(1);break; }
            upc.result[0] = upc.interrupts[0];upc.result[1] = upc.track[upc.interrupts[0] & 3];
            memmove(upc.interrupts,upc.interrupts + 1,3);
            if (--upc.interruptCount == 0) upc.interrupt = false;
            _Answer(2);
            break;
        case 0x05: case 0x09: upc.isWriting = true;                                 // (And on)
        // fall through
        case 0x02: case 0x06: case 0x0C:
            upc.phase = MOVING;upc.sector = NULL;upc.nextAt = ARCNow() + FIND_TIME;
            break;
        case 0x0A: upc.phase = MOVING;upc.isID = true;upc.nextAt = ARCNow() + ((_Disk() == NULL || _Track(_Disk()) == NULL) ? TURN * 2 : FIND_TIME);break;
        case 0x0D: upc.phase = MOVING;upc.isFormatting = upc.isWriting = true;upc.idCount = 0;upc.request = true;upc.nextAt = NO_TIME;break;
        case 0x10: upc.result[0] = 0x80;_Answer(1);break;                           // Which is it ?
        default: upc.result[0] = ST0_INVALID;_Answer(1);break;
    }
}

static void _Reset(void) {
    upc.phase = WAITS;upc.got = 0;upc.request = upc.interrupt = false;upc.nextAt = NO_TIME;
    upc.seeking = -1;upc.seekAt = NO_TIME;upc.interruptCount = 0;
}

// *******************************************************************************************
//
//                                        Its time
//
// *******************************************************************************************

static bool _Turns(void) { const int d = upc.dor & 3; return d < ARC_DRIVES && (upc.dor & (0x10 << d)) && arc.fdc.disk[d].data != NULL; }

int64_t KEEPINRAM(UPCNext)(void) {
    int64_t next = (upc.nextAt < upc.seekAt) ? upc.nextAt : upc.seekAt;
    if (upc.pulseAt < next && _Turns()) next = upc.pulseAt;
    return next;
}

void KEEPINRAM(UPCRun)(int64_t now) {
    if (now >= upc.pulseAt) {
        upc.isPulse = !upc.isPulse && _Turns();
        upc.pulseAt = now - now % TURN + (upc.isPulse ? PULSE : TURN);
        if (upc.isPulse) IOCSetA(IRQA_INDEX,true);
    }
    if (now >= upc.seekAt) {
        const int d = upc.seeking;
        upc.seekAt = NO_TIME;upc.seeking = -1;
        upc.track[d] = upc.seekTo;upc.head[d] = upc.seekTo;
        if (d < ARC_DRIVES) { DSKSeen(d);_Interrupt(ST0_SEEK_END | d); }
        else _Interrupt(ST0_ABNORMAL | ST0_SEEK_END | ST0_NO_TRACK_0 | d);          // There is no such drive
        _Lines();
    }
    if (now < upc.nextAt) return;
    upc.nextAt = NO_TIME;
    if (upc.isID) {
        FDCDISK *d = _Disk();
        uint8_t *track = (d == NULL) ? NULL : _Track(d),*id = NULL;
        if (track != NULL) {
            id = _FindID(track,d->trackSize,upc.turn);
            if (id == NULL) id = _FindID(track,d->trackSize,0);
        }
        if (id == NULL) _End(ST0_ABNORMAL,ST1_NO_MARK,0);
        else { upc.turn = (int)(id - track);memcpy(upc.command + 2,id,4);_End(0,0,0); }
    } else if (upc.isFormatting) { if (upc.idCount < upc.command[3] * 4 && upc.idCount < (int)sizeof(upc.ids)) upc.request = true; else _Format(); }
    else if (upc.sector == NULL && upc.isLast) _End(0,0,0);
    else if (upc.sector == NULL) { _StartSector();if (upc.sector != NULL && upc.phase == MOVING && !upc.isWriting) upc.nextAt = now + upc.period; }
    else if (upc.position >= upc.size || upc.isLast) _NextSector();
    else { if (!upc.isWriting) upc.held = upc.sector[upc.position++];upc.request = true; }
    _Lines();
}

// *******************************************************************************************
//
//                                         Its ports
//
// *******************************************************************************************

static uint8_t _Byte(bool isRead,uint8_t d,bool isLast) {                           // One of a disk's goes
    if (upc.phase != MOVING) return 0xFF;
    if (isLast) upc.isLast = true;                                                  // (RISC OS may say so after the last one, with no other asked for.)
    if (!upc.request) return 0xFF;
    upc.request = false;
    if (isRead) d = upc.held;
    else if (upc.isFormatting) upc.ids[upc.idCount++] = d;
    else if (upc.sector != NULL && upc.position < upc.size) upc.sector[upc.position++] = d;
    upc.nextAt = ARCNow() + upc.period;
    _Lines();
    return d;
}

static uint8_t _Results(void) {
    if (upc.phase != ANSWERING) return 0xFF;
    const uint8_t d = upc.result[upc.at++];
    if (upc.at == 1 && upc.results == 7) { upc.interrupt = false;_Lines(); }
    if (upc.at == upc.results) upc.phase = WAITS;
    return d;
}

static void _CommandByte(uint8_t d) {
    if (upc.phase == WAITS) { upc.phase = TAKING;upc.got = 0;upc.wants = lengths[d & 0x1F];if (upc.wants == 0) upc.wants = 1; }
    if (upc.phase != TAKING) return;
    upc.command[upc.got++] = d;
    if (upc.got == upc.wants) { _Do();_Lines(); }
}

static uint8_t _Read(int port) {
    switch (port) {
        case 0x3F1: return upc.isConfig ? upc.config[upc.index & 15] : 0xFF;
        case 0x3F2: return upc.dor;
        case 0x3F4: {
            uint8_t d = (upc.seeking >= 0) ? 1 << upc.seeking : 0;
            if (!(upc.dor & DOR_RUN)) return 0;
            if (upc.phase != MOVING) d |= MSR_READY;
            if (upc.phase == ANSWERING) d |= MSR_READS;
            return d | ((upc.phase != WAITS) ? MSR_BUSY : 0);
        }
        case 0x3F5: return _Results();
        case 0x3F7: return ((upc.dor & 3) < ARC_DRIVES && DSKHasChanged(upc.dor & 3)) ? 0x80 : 0;
        case 0x278: return upc.parallel[0];
        case 0x279: return 0xDF;                                                    // No printer : it isn't busy, and has said nothing
        case 0x27A: return upc.parallel[2] | 0xE0;
        case 0x3F8: return (upc.serial[3] & 0x80) ? upc.divisor[0] : 0;
        case 0x3F9: return (upc.serial[3] & 0x80) ? upc.divisor[1] : upc.serial[1];
        case 0x3FA: return 0x01;                                                    // It hasn't interrupted
        case 0x3FD: return 0x60;                                                    // All has been sent
        case 0x3FE: return 0;
        case 0x3FB: case 0x3FC: case 0x3FF: return upc.serial[port & 7];
    }
    return 0xFF;
}

static void _Write(int port,uint8_t d) {
    switch (port) {
        case 0x3F0:
            if (upc.isConfig) { if (d == 0xAA) { upc.isConfig = false;upc.unlocked = 0; } else upc.index = d;break; }
            upc.unlocked = (d == 0x55) ? upc.unlocked + 1 : 0;
            if (upc.unlocked == 2) upc.isConfig = true;
            break;
        case 0x3F1: if (upc.isConfig) upc.config[upc.index & 15] = d;break;
        case 0x3F2: {
            const uint8_t was = upc.dor;
            upc.dor = d;
            if (!(d & DOR_RUN)) _Reset();
            else if (!(was & DOR_RUN)) { upc.seekAt = NO_TIME;for (int i = 0;i < 4;i++) _Interrupt(ST0_CHANGED | i); }
            break;
        }
        case 0x3F5: if (upc.dor & DOR_RUN) _CommandByte(d);break;
        case 0x3F7: upc.rate = d & 3;break;
        case 0x278: case 0x27A: upc.parallel[port & 3] = d;break;
        case 0x3F8: case 0x3F9: if (upc.serial[3] & 0x80) upc.divisor[port & 1] = d; else upc.serial[port & 7] = d;break;
        case 0x3FA: case 0x3FB: case 0x3FC: case 0x3FF: upc.serial[port & 7] = d;break;
    }
    _Lines();
}

uint32_t KEEPINRAM(UPCRead)(uint32_t address,bool isByte) {
    uint8_t d;
    if (address >= 0x302A000) d = _Byte(true,0,true);
    else if (address >= 0x3012000) d = _Byte(true,0,false);
    else {
        const int port = (address >> 2) & 0x3FF;
        if (((port & 0x3F8) == 0x1F0 || port == 0x3F6) && ARCHasIDE()) return IDEReadPort(port,isByte);
        d = _Read(port);
    }
    return isByte ? d : d * 0x01010101u;
}

void KEEPINRAM(UPCWrite)(uint32_t address,uint32_t data) {
    if (address >= 0x302A000) _Byte(false,data >> 16,true);
    else if (address >= 0x3012000) _Byte(false,data >> 16,false);
    else {
        const int port = (address >> 2) & 0x3FF;
        if (((port & 0x3F8) == 0x1F0 || port == 0x3F6) && ARCHasIDE()) IDEWritePort(port,data); else _Write(port,data >> 16);
    }
}

bool UPCIsBusy(void) { return upc.phase == MOVING || upc.seeking >= 0; }
bool UPCIsHighDensity(void) { const int d = upc.dor & 3; return d < ARC_DRIVES && arc.fdc.disk[d].data != NULL && arc.fdc.disk[d].trackSize > DOUBLE_DENSITY; }

void UPCReset(void) {
    static const uint8_t usual[5] = { 0x3F,0x9F,0xDC,0x78,0x00 };                   // As its data sheet has them, after a reset
    memset(&upc,0,sizeof(upc));
    memcpy(upc.config,usual,sizeof(usual));
    upc.rate = 2;
    _Reset();
}
