// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      arc_sound.c
//      Purpose :   VIDC's sound
//      Date :      25th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      MEMC gives VIDC 16 bytes at a time from a buffer, then goes on to the next, and interrupts for another. VIDC plays a byte
//      each few microseconds. The eight channels take turns, so each eight bytes are a sample of them all, and each channel has
//      a place between left and right.
//
//      A byte is its sign (bit 0), where it is in its chord (bits 1 to 4), and the chord (bits 5 to 7), each twice as steep as
//      the last.
//
//      Core 0 queues each eight bytes, and core 1 mixes them, a little behind, making each of its samples the average over its
//      time. That time is changed a little to stay as far behind, as the two clocks aren't quite the same.
//

#include <stdlib.h>
#include <string.h>
#include "arc_module.h"
#ifndef RUNTIME
#include "esp_heap_caps.h"
#endif

#define ENTRIES         (8192)                                                      // A power of 2
#define BEHIND_US       (40000.0f)                                                  // More than a frame and a block
#define MOST_US         (120000.0f)                                                 // Any more, and miss some out
#define LEVEL           (0.45f / 18)                                                // Of the eight channels' total
#define BUFFER_MASK     (0x7FFFF)

typedef struct { uint8_t bytes[8];uint32_t places;uint16_t us; } ENTRY;             // places : 4 bits for each channel. us : how long it is

static ENTRY *entries;
static uint32_t in = 0,out = 0,queuedUs = 0,playedUs = 0;                           // Ever
static int16_t levels[256];

#define GET(v)          __atomic_load_n(&(v),__ATOMIC_ACQUIRE)
#define SET(v,n)        __atomic_store_n(&(v),n,__ATOMIC_RELEASE)

// *******************************************************************************************
//
//                                      Core 0 : MEMC's buffers
//
// *******************************************************************************************

/**
 * @brief      Go on to the next buffer. If there isn't one, it plays the same again.
 */
static void KEEPINRAM(_NextBuffer)(void) {
    MEMC *m = &arc.memc;
    if (m->isNextReady) { m->sstartNow = m->sstart;m->sendNow = m->send;m->isNextReady = false; }
    m->sptr = m->sstartNow;
    IOCSetB(IRQB_SOUND,true);
}

void AUDStart(void) { arc.memc.isNextReady = true;_NextBuffer(); }

void KEEPINRAM(AUDAdvance)(int64_t now) {
    static int64_t next = 0;                                                        // When the next eight bytes are wanted
    MEMC *m = &arc.memc;
    const int us = (arc.vidc.soundRate + 2) * 8;
    if (!(m->control & MEMC_SOUND_DMA) || arc.vidc.soundRate == 0) { next = now;return; }
    if (now - next > ARC_CLOCK / 10) next = now;
    for (;next <= now;next += us * (ARC_CLOCK / 1000000)) {
        if (entries != NULL && in - GET(out) < ENTRIES) {
            ENTRY *e = &entries[in % ENTRIES];
            memcpy(e->bytes,arc.ram + MEMCWhere(m->sptr),8);
            uint32_t places = 0;
            for (int i = 0;i < 8;i++) places |= (arc.ioc.control & 0x20) ? 0 : arc.vidc.stereo[i] << (i * 4);
            e->places = places;e->us = us;
            SET(in,in + 1);SET(queuedUs,queuedUs + us);
        }
        m->sptr = (m->sptr + 8) & BUFFER_MASK;
        if ((m->sptr & 15) == 0 && ((m->sptr - 16) & BUFFER_MASK) == m->sendNow) _NextBuffer();
    }
}

// *******************************************************************************************
//
//                                          Core 1
//
// *******************************************************************************************

static float outUs = 0;                                                             // How long each of our samples is

bool AUDInitialise(int sampleRate) {
    #ifdef RUNTIME
    entries = malloc(sizeof(ENTRY) * ENTRIES);
    #else
    entries = heap_caps_malloc(sizeof(ENTRY) * ENTRIES,MALLOC_CAP_SPIRAM);
    #endif
    outUs = 1000000.0f / sampleRate;
    for (int i = 0;i < 256;i++) {
        const int size = ((((i >> 1) & 15) * 2 + 33) << (i >> 5)) - 33;
        levels[i] = (i & 1) ? -size : size;
    }
    return entries != NULL;
}

static float left = 0,right = 0,remains = 0;                                        // The sample being played, and how much of it is left

static bool KEEPINRAM(_Take)(void) {
    static const uint8_t lefts[8] = { 9,18,15,12,9,6,3,0 };                         // Of 18, for each place
    if (out == GET(in)) return false;
    const ENTRY *e = &entries[out % ENTRIES];
    int l = 0,r = 0;
    for (int i = 0;i < 8;i++) {
        const int level = levels[e->bytes[i]],share = lefts[(e->places >> (i * 4)) & 7];
        l += level * share;r += level * (18 - share);
    }
    left = l * LEVEL;right = r * LEVEL;remains = e->us;
    SET(playedUs,playedUs + e->us);
    SET(out,out + 1);
    return true;
}

static inline int16_t _Sample(float y,float *steady) {
    *steady += (y - *steady) * 0.0005f;                                             // Nothing below about 4Hz
    const float x = y - *steady;
    return (x > 32767.0f) ? 32767 : (x < -32768.0f) ? -32768 : (int16_t)x;
}

void KEEPINRAM(AUDFill)(int16_t *stereo,int frames) {
    static float average = BEHIND_US,steadyLeft = 0,steadyRight = 0;
    static bool isWaiting = true;                                                   // Until there is enough to start
    float behind = (float)(int32_t)(GET(queuedUs) - playedUs);
    if (isWaiting && behind >= BEHIND_US) { isWaiting = false;average = behind; }
    while (behind > MOST_US && _Take()) behind = average = (float)(int32_t)(GET(queuedUs) - playedUs);
    average += (behind - average) * 0.02f;
    float change = (average - BEHIND_US) * (0.015f / (BEHIND_US / 2));
    change = (change > 0.015f) ? 0.015f : (change < -0.015f) ? -0.015f : change;
    const float length = outUs * (1.0f + change);
    for (;frames > 0;frames--) {
        float need = length,l = 0,r = 0;
        while (!isWaiting && need > remains) {
            l += left * remains;r += right * remains;need -= remains;remains = 0;
            if (!_Take()) { isWaiting = true;left = right = 0; }
        }
        if (!isWaiting) { l += left * need;r += right * need;remains -= need; }
        *stereo++ = _Sample(l / length,&steadyLeft);*stereo++ = _Sample(r / length,&steadyRight);
    }
}
