// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      arc_vidc.c
//      Purpose :   VIDC : its registers, and what each line has in it
//      Date :      25th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      A line is as long as HCR says, at the rate of pixels in the control register, and a frame has VCR's lines. So a mode for
//      a television has 312 lines of 64us, and one for a VGA monitor 525 of 32us.
//
//      The picture's bytes are fetched by MEMC, 16 at a time, from Vinit at the end of the flyback. After Vend it goes on from
//      Vstart. The ARM waits while it does.
//

#include <string.h>
#include "arc_module.h"

#define USUAL_LINE      (512)                                                       // Until it is set up
#define USUAL_LINES     (312)
#define FAST_LINE       (400)                                                       // Shorter than this isn't for a television.
#define DMA_CYCLES      (5)                                                         // For 16 bytes

#define vidc            (arc.vidc)
#define FIELD(r)        ((vidc.timing[r] >> 14) & 0x3FF)

static uint32_t dma,cursorDMA;                                                      // Where they have got to

void VIDCReset(void) { memset(&vidc,0,sizeof(vidc)); }

void VIDCWrite(uint32_t d) {
    const int reg = d >> 26;                                                        // Each is 4 of the top byte.
    if (reg < 0x10) vidc.palette[reg] = d & 0x1FFF;
    else if (reg == 0x10) vidc.border = d & 0x1FFF;
    else if (reg < 0x14) vidc.cursor[reg - 0x11] = d & 0x1FFF;
    else if (reg >= 0x18 && reg < 0x20) vidc.stereo[(reg - 0x19) & 7] = d & 7;      // (Channel 7's is first.)
    else if (reg >= 0x20 && reg < 0x30) vidc.timing[reg - 0x20] = d & 0xFFFFFF;
    else if (reg == 0x30) vidc.soundRate = d;
    else if (reg == 0x38) vidc.control = d & 0xFFFF;
}

int VIDCLineCycles(void) {
    static const int parts[4] = { 2,3,4,6 };                                        // Of 6 : 8, 12, 16 and 24MHz, unless its clock is another
    const int cycles = (int)((int64_t)(FIELD(HCR) * 2 + 2) * (ARC_CLOCK / 1000) * 6 / (arc.videoClock * parts[vidc.control & 3]));
    return (cycles < 128) ? USUAL_LINE : cycles;
}

int VIDCFrameLines(void) { return (FIELD(VCR) < 32) ? USUAL_LINES : (int)FIELD(VCR) + 1; }

/**
 * @brief      Take a line's bytes, in pieces that end where Vend, or 4K of the memory, does.
 */
static void KEEPINRAM(_Fetch)(uint8_t *to,int bytes) {
    const uint32_t end = arc.memc.vend;
    for (int left = (bytes + 15) & ~15;left > 0;) {
        int n = CPUARM_PAGE_SIZE - (dma & (CPUARM_PAGE_SIZE - 1));
        if (dma <= end && n > (int)(end - dma) + 16) n = end - dma + 16;
        if (n > left) n = left;
        if (to != NULL) { memcpy(to,arc.ram + MEMCWhere(dma),n);to += n; }
        left -= n;
        dma = (dma <= end && dma + n > end) ? arc.memc.vstart : (dma + n) & 0x7FFFF;
    }
}

/**
 * @brief      The cycles that the sound's DMA takes in a line : 16 bytes at a time.
 */
int KEEPINRAM(VIDCSoundCycles)(int line) {
    static int since = 0;
    if (!(arc.memc.control & MEMC_SOUND_DMA)) return 0;
    const int period = 16 * (vidc.soundRate + 2) * (ARC_CLOCK / 1000000);
    since += line;
    const int fetches = since / period;
    since -= fetches * period;
    return fetches * DMA_CYCLES;
}

/**
 * @brief      A line begins : draw it, if it is part of the picture.
 *
 * @return     The cycles that the ARM waits for the DMA
 */
int KEEPINRAM(VIDCStartLine)(int line,bool draw) {
    static const uint8_t offsets[4] = { 19,11,7,5 };                                // HDSR's and HDER's, for each depth
    const int first = FIELD(VDSR),end = FIELD(VDER),depth = (vidc.control >> 2) & 3;
    if (end <= first) { if (line <= 1) IOCFlyback(line == 1);return 0; }            // No picture. There is still an interrupt.
    if (line == end) IOCFlyback(true);
    if (line == first) { IOCFlyback(false);dma = arc.memc.vinit; }
    if (line == (int)FIELD(VCSR)) cursorDMA = arc.memc.cinit;
    const bool hasCursor = line >= (int)FIELD(VCSR) && line < (int)FIELD(VCER) && (arc.memc.control & MEMC_VIDEO_DMA);
    const uint32_t cursorAt = cursorDMA;
    if (hasCursor) cursorDMA += 8;
    if (line < first || line >= end) return 0;
    const int left = FIELD(HDSR) * 2 + offsets[depth],width = (int)(FIELD(HDER) - FIELD(HDSR)) * 2;
    int bytes = (width << depth) / 8;
    if (width <= 0 || bytes > ARC_LINE_BYTES || width > ARC_LINE_BYTES) return 0;
    const bool hasDMA = (arc.memc.control & MEMC_VIDEO_DMA) != 0;
    if (!draw) { if (hasDMA) _Fetch(NULL,bytes); }
    else {
        ARCLINE *l = VIDNext();
        l->line = line - first;l->lines = end - first;l->width = width;l->depth = depth;l->rate = vidc.control & 3;l->isFast = VIDCLineCycles() < FAST_LINE;
        l->bytes = hasDMA ? bytes : 0;
        l->hasCursor = hasCursor;l->cursorAt = 0;
        if (hasCursor) {
            l->cursorAt = (int)((vidc.timing[HCSR] >> 13) & 0x7FF) + 6 - left;
            memcpy(l->cursor,arc.ram + MEMCWhere(cursorAt),8);
        } else memset(l->cursor,0,8);
        memcpy(l->palette,vidc.palette,sizeof(l->palette));memcpy(l->colours,vidc.cursor,sizeof(l->colours));
        l->border = vidc.border;
        if (hasDMA) _Fetch(l->data,bytes);
        VIDQueue();
    }
    return hasDMA ? (bytes + 15) / 16 * DMA_CYCLES : 0;
}
