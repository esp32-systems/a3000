// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      arc_disk.c
//      Purpose :   The disks : their files, and what is wired to the WD1772
//      Date :      25th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Latch A has the drives (bits 0 to 3), the side (bit 4) and the motor (bit 5), each on when it is 0. Latch B has the
//      density (bit 1 for single), and resets the controller while bit 3 is 0. Each byte is a FIQ, and so is the end of a command.
//
//      A file has only the sectors, side 0's of each track and then side 1's :
//
//          800K        5 of 1024 bytes on each track, numbered from 0 : ADFS's D and E. The end may be missing, if it is empty
//          640K        16 of 256, also from 0 : its L, which the Master has too
//          Others      Of 512, from 1 : a PC's or an ST's, of 9 or 10, or 18. The first sector says how many
//          1600K       10 of 1024, from 0 : F, which only the later models can use, as they can those of 18. Their tracks are twice
//                      as long
//
//      The later models have an 82C711 for these tracks instead (arc_upc.c).
//

#include <stdlib.h>
#include <string.h>
#include "arc_module.h"
#include "storage_module.h"
#ifndef RUNTIME
#include "esp_heap_caps.h"
#endif

#define TRACK_SIZE      (6250)
#define TRACKS          (80)
#define MOST_TRACKS     (84)
#define SAVE_FRAMES     (50)
#define LARGE_SIZE      (655360)
#define MOST_SIZE       (MOST_TRACKS * 2 * 10 * 1024)
#define F_SIZE          (80 * 2 * 10 * 1024)

#define LATCHA_SIDE     (0x10)
#define LATCHA_MOTOR    (0x20)
#define LATCHB_SINGLE   (0x02)
#define LATCHB_RUN      (0x08)

typedef struct { int sectors,size,code,first; } FORMAT;                             // code : 1 for 256 bytes, 2 for 512, 3 for 1024
static const FORMAT adfs = { 5,1024,3,0 },adfsF = { 10,1024,3,0 },adfsL = { 16,256,1,0 };

static char where[ARC_DRIVES][FS_MAXFILENAMESIZE+1];
static FORMAT format[ARC_DRIVES];
static bool hasChanged[ARC_DRIVES] = { true,true };                                 // Until the head moves with a disk in it

const char *DSKWhere(int drive) { return where[drive]; }
bool DSKIsBusy(void) { return arc.isLater ? UPCIsBusy() : FDCIsBusy(&arc.fdc); }
bool DSKHasChanged(int drive) { return hasChanged[drive]; }
void DSKSeen(int drive) { if (arc.fdc.disk[drive].data != NULL) hasChanged[drive] = false; }

static void *_Allocate(int size) {
    #ifdef RUNTIME
    return calloc(1,size);
    #else
    return heap_caps_calloc(1,size,MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    #endif
}

// *******************************************************************************************
//
//                                          Tracks
//
// *******************************************************************************************

static uint8_t *_Fill(uint8_t *p,uint8_t d,int count) { memset(p,d,count);return p + count; }

static uint8_t *_EndBlock(const uint8_t *from,uint8_t *p) {                         // Its CRC, from its mark
    uint16_t crc = 0xFFFF;
    for (;from < p;from++) {
        crc ^= *from << 8;
        for (int i = 0;i < 8;i++) crc = (crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1;
    }
    *p++ = crc >> 8;*p++ = crc;
    return p;
}

static int _TrackSize(const FORMAT *f) { return (f->sectors * f->size > 5500) ? TRACK_SIZE * 2 : TRACK_SIZE; }

static void _MakeTrack(uint8_t *to,const uint8_t *sectors,const FORMAT *f,int track,int side) {
    uint8_t *p = _Fill(to,0x4E,40),*from;
    const int all = _TrackSize(f),gap = (all - 40) / f->sectors - f->size - 62;
    for (int s = 0;s < f->sectors;s++) {
        p = _Fill(p,0,12);from = p;p = _Fill(p,0xA1,3);
        *p++ = 0xFE;*p++ = track;*p++ = side;*p++ = s + f->first;*p++ = f->code;
        p = _EndBlock(from,p);
        p = _Fill(p,0x4E,22);p = _Fill(p,0,12);from = p;p = _Fill(p,0xA1,3);
        *p++ = 0xFB;memcpy(p,sectors + s * f->size,f->size);
        p = _EndBlock(from,p + f->size);
        p = _Fill(p,0x4E,(gap > 90) ? 90 : gap);
    }
    _Fill(p,0x4E,to + all - p);
}

/**
 * @brief      Get the sectors back.
 *
 * @return     false if any of them aren't there, so it has been given another format.
 */
static bool _TakeTrack(uint8_t *sectors,const uint8_t *b,const FORMAT *f) {
    const int all = _TrackSize(f);
    int sector = -1;
    uint32_t got = 0;
    for (int at = 0;at + 10 < all;at++) {
        if (b[at] != 0xA1 || b[at + 1] != 0xA1 || b[at + 2] != 0xA1) continue;
        const uint8_t *p = b + at + 4;
        if (p[-1] == 0xFE) { sector = (p[3] == f->code) ? p[2] - f->first : -1;at += 9; }
        else if (p[-1] == 0xFB || p[-1] == 0xF8) {
            if (sector >= 0 && sector < f->sectors && p + f->size <= b + all) {
                memcpy(sectors + sector * f->size,p,f->size);
                got |= 1u << sector;at += 3 + f->size;
            }
            sector = -1;
        }
    }
    return got == (1u << f->sectors) - 1;
}

// *******************************************************************************************
//
//                                         The files
//
// *******************************************************************************************

/**
 * @brief      Work out what it is from what is in it, and how big it is.
 *
 * @return     How many sides, or 0 if it can't be used
 */
static int _FindFormat(const uint8_t *data,int size,FORMAT *f,int *tracks) {
    const int sectors = (size >= 512) ? data[0x18] | (data[0x19] << 8) : 0,sides = (size >= 512) ? data[0x1A] : 0;
    *tracks = TRACKS;
    if (size < 4096 || size > MOST_SIZE) return 0;
    if (data[0x0B] == 0 && data[0x0C] == 2 && (sectors == 9 || sectors == 10 || sectors == 18) && (sides == 1 || sides == 2)) {
        *f = (FORMAT){ sectors,512,2,1 };
        *tracks = (size + sectors * sides * 512 - 1) / (sectors * sides * 512);
        return (*tracks <= MOST_TRACKS) ? sides : 0;
    }
    const bool isL = size <= LARGE_SIZE && (size == LARGE_SIZE || memcmp(data + 0x201,"Hugo",4) == 0);
    if (isL && memcmp(data + 0x401,"Hugo",4) != 0 && memcmp(data + 0x401,"Nick",4) != 0) { *f = adfsL;return 2; }
    if (size == F_SIZE) { *f = adfsF;return 2; }
    if (size > MOST_SIZE / 2) return 0;
    *f = adfs;
    if (size / (2 * 5 * 1024) > TRACKS) *tracks = size / (2 * 5 * 1024);            // (Some have a few more.)
    return 2;
}

static void _Save(int drive) {
    FDCDISK *d = &arc.fdc.disk[drive];
    if (d->data == NULL) return;
    const int all = d->tracks * d->sides;
    bool isChanged = false,ok = true;
    for (int i = 0;i < all;i++) isChanged |= d->isChanged[i % d->sides][i / d->sides];
    if (!isChanged) return;
    const FORMAT *f = &format[drive];
    const int size = f->sectors * f->size;
    uint8_t *data = _Allocate(size);
    const int32_t h = (data == NULL) ? -1 : FSOpenMode(where[drive],FSMODE_READ | FSMODE_WRITE);
    int32_t end = (h < 0) ? 0 : FSSize(h);
    for (int i = 0;i < all && h >= 0 && ok;i++) {
        const int side = i % d->sides,track = i / d->sides;
        const bool isMissing = end < i * size;                                      // The file ends before it, so everything up to it is needed.
        bool isLater = false;
        for (int k = i;k < all && isMissing;k++) isLater |= d->isChanged[k % d->sides][k / d->sides];
        if (!d->isChanged[side][track] && !isLater) continue;
        memset(data,0,size);
        if (!_TakeTrack(data,d->data + (side * d->tracks + track) * d->trackSize,f)) LOG("Track %d of %s isn't as it was, so can't all be kept",track,where[drive]);
        ok = FSSeek(h,i * size) >= 0 && FSWrite(h,data,size) == size;
        if (end < (i + 1) * size) end = (i + 1) * size;
    }
    if (h >= 0) FSClose(h);
    free(data);
    if (h < 0 || !ok) { LOG("Can't write to %s",where[drive]);d->isProtected = true; }
    memset(d->isChanged,0,sizeof(d->isChanged));
}

bool DSKInsertData(int drive,const char *name,const uint8_t *data,int size) {
    static FDCDISK new;                                                             // (Too big for the stack)
    FDCDISK *d = &arc.fdc.disk[drive];
    FORMAT f = adfs;
    memset(&new,0,sizeof(new));
    if (name[0] != '\0') {
        new.sides = _FindFormat(data,size,&f,&new.tracks);
        if (new.sides == 0) return false;
        const int each = f.sectors * f.size;
        new.trackSize = _TrackSize(&f);
        new.data = _Allocate(new.sides * new.tracks * new.trackSize);
        uint8_t *sectors = _Allocate(each);
        if (new.data == NULL || sectors == NULL) { free(new.data);free(sectors);return false; }
        for (int i = 0;i < new.tracks * new.sides;i++) {
            const int left = size - i * each,side = i % new.sides,track = i / new.sides;
            memset(sectors,0,each);
            if (left > 0) memcpy(sectors,data + i * each,(left > each) ? each : left);
            _MakeTrack(new.data + (side * new.tracks + track) * new.trackSize,sectors,&f,track,side);
        }
        free(sectors);
    }
    _Save(drive);
    if (FDCIsBusy(&arc.fdc)) FDCReset(&arc.fdc);                                    // (It has a pointer to the old one.)
    free(d->data);
    *d = new;
    format[drive] = f;hasChanged[drive] = true;
    snprintf(where[drive],sizeof(where[drive]),"%s",name);
    DSKLatch();
    return true;
}

bool DSKInsert(int drive,const char *name) {
    if (name[0] == '\0') return DSKInsertData(drive,"",NULL,0);
    const int32_t h = STGIsAvailable() ? FSOpenMode((char *)name,FSMODE_READ) : -1;
    if (h < 0) return false;
    const int32_t size = FSSize(h);
    uint8_t *data = (size > 0 && size <= MOST_SIZE) ? _Allocate(size) : NULL;
    const bool ok = data != NULL && FSRead(h,data,size) == size;
    FSClose(h);
    const bool isIn = ok && DSKInsertData(drive,name,data,size);
    free(data);
    FSOBJECTINFO info;
    if (isIn && FSStatus((char *)name,&info) == 0 && info.isProtected) arc.fdc.disk[drive].isProtected = true;
    return isIn;
}

void DSKUpdate(void) {
    static int quiet = 0;
    quiet = DSKIsBusy() ? 0 : quiet + 1;
    if (quiet == SAVE_FRAMES) DSKSave();
}
void DSKSave(void) { for (int i = 0;i < ARC_DRIVES;i++) _Save(i); }

// *******************************************************************************************
//
//                                       The controller
//
// *******************************************************************************************

#define US              (ARC_CLOCK / 1000000)

static void KEEPINRAM(_Lines)(void) {
    if (arc.isLater) return;
    IOCSetF(FIQ_DRQ,arc.fdc.request);IOCSetF(FIQ_INTRQ,arc.fdc.interrupt);
    IOCSetB(IRQB_CHANGED,arc.fdc.drive < ARC_DRIVES && hasChanged[arc.fdc.drive]);
}

void DSKReset(void) {
    DSKSave();
    arc.fdc.is1770 = true;
    FDCReset(&arc.fdc);
    if (arc.isLater) UPCReset();
}

void DSKLatch(void) {
    static uint8_t lastB = 0;
    FDC *f = &arc.fdc;
    FDCRun(f,ARCNow() / US);
    if (!(arc.latchB & LATCHB_RUN) && (lastB & LATCHB_RUN)) FDCReset(f);
    lastB = arc.latchB;
    f->drive = FDC_DRIVES - 1;                                                      // None, which has nothing in it
    for (int i = ARC_DRIVES - 1;i >= 0;i--) if (!(arc.latchA & (1 << i)) && f->disk[i].trackSize <= TRACK_SIZE) f->drive = i; // (It can't read the others.)
    f->side = (arc.latchA & LATCHA_SIDE) ? 0 : 1;
    f->isSingle = (arc.latchB & LATCHB_SINGLE) != 0;
    _Lines();
}

bool DSKIsReady(void) { return arc.fdc.disk[arc.fdc.drive].data != NULL && !(arc.latchA & LATCHA_MOTOR); }

int64_t KEEPINRAM(DSKNext)(void) {
    if (arc.isLater) return UPCNext();
    const int64_t next = FDCNext(&arc.fdc);
    return (next > INT64_MAX / 16) ? INT64_MAX : next * US;
}

void KEEPINRAM(DSKRun)(int64_t now) {
    if (now < DSKNext()) return;
    if (arc.isLater) { UPCRun(now);return; }
    FDCRun(&arc.fdc,now / US);
    _Lines();
}

uint8_t KEEPINRAM(DSKRead)(int reg) {
    const uint8_t d = FDCRead(&arc.fdc,reg,ARCNow() / US);
    _Lines();
    return d;
}

void KEEPINRAM(DSKWrite)(int reg,uint8_t data) {
    FDC *f = &arc.fdc;
    FDCWrite(f,reg,data,ARCNow() / US);
    if (reg == 0 && data < 0x80 && f->drive < ARC_DRIVES && f->disk[f->drive].data != NULL) hasChanged[f->drive] = false;
    _Lines();
}
