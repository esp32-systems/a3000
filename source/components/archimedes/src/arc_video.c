// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      arc_video.c
//      Purpose :   Draw the lines
//      Date :      25th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      The machine queues each line's bytes, and what they mean. A task on core 1 makes them the display's. The PC does it at
//      once. A line the same as it was isn't drawn again.
//
//      A television's 320 pixels are 960 of the display's, and its 256 lines are 640 (two of its are five). 640 is as wide, so two
//      of those pixels are three. A VGA monitor's modes are made to be about as big. The border is all round, to the edges.
//

#include <string.h>
#include <stdlib.h>
#include <stddef.h>
#include "display_module.h"
#include "arc_module.h"
#ifndef RUNTIME
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#endif

#define USED(l)         (offsetof(ARCLINE,data) + (l)->bytes)
#define EDGE            ((shape.x < 44) ? shape.x : 44)                             // Pixels, of the border
#define MOST_LINES      (DSP_HEIGHT)
#define HALF            (3)                                                         // Of a scale : each two pixels are three

static volatile bool redraw = true;                                                 // The next frame, all of it
static uint8_t *seen;                                                               // What is on the display, by its line
#define SEEN(n)         ((ARCLINE *)(seen + (n) * ((sizeof(ARCLINE) + 7) & ~7)))

static void *_Allocate(int size) {
    #ifdef RUNTIME
    return calloc(1,size);
    #else
    return heap_caps_calloc(1,size,MALLOC_CAP_8BIT | MALLOC_CAP_SPIRAM);
    #endif
}

static inline uint32_t _Colour(uint32_t c) {                                        // VIDC's has red at the bottom.
    return ((c & 15) * 17) << 16 | (((c >> 4) & 15) * 17) << 8 | (((c >> 8) & 15) * 17);
}

/**
 * @brief      What each pixel's value is. With 8 bits, the top four are some of each colour's, in place of the palette's.
 */
static void KEEPINRAM(_MakeColours)(const ARCLINE *l,uint32_t *colours) {
    static uint16_t last[16];
    static int lastDepth = -1;
    if (l->depth == lastDepth && memcmp(last,l->palette,sizeof(last)) == 0) return;
    lastDepth = l->depth;memcpy(last,l->palette,sizeof(last));
    if (l->depth < 3) { for (int i = 0;i < 16;i++) colours[i] = _Colour(l->palette[i]);return; }
    for (int i = 0;i < 256;i++) {
        const uint32_t c = l->palette[i & 15];
        colours[i] = _Colour((c & 0x737) | ((i & 0x10) >> 1) | ((i & 0x60) << 1) | ((i & 0x80) << 4));
    }
}

/**
 * @brief      Make a line's pixels 0xRRGGBB.
 */
static void KEEPINRAM(_Pixels)(const ARCLINE *l,uint32_t *to) {
    static uint32_t colours[256];
    _MakeColours(l,colours);
    const uint8_t *from = l->data,*end = from + l->bytes;
    uint32_t *p = to;
    switch (l->depth) {
        case 0:     for (;from < end;from++) for (int i = 0;i < 8;i++) *p++ = colours[(*from >> i) & 1];break;
        case 1:     for (;from < end;from++) for (int i = 0;i < 8;i += 2) *p++ = colours[(*from >> i) & 3];break;
        case 2:     for (;from < end;from++) { *p++ = colours[*from & 15];*p++ = colours[*from >> 4]; } break;
        default:    while (from < end) *p++ = colours[*from++];break;
    }
    if (l->bytes == 0) memset(to,0,l->width * 4);
    if (l->hasCursor) for (int i = 0;i < 32;i++) {
        const int c = (l->cursor[i >> 2] >> ((i & 3) * 2)) & 3,x = l->cursorAt + i;
        if (c != 0 && x >= 0 && x < l->width) to[x] = _Colour(l->colours[c - 1]);
    }
}

// *******************************************************************************************
//
//                                      On the display
//
// *******************************************************************************************

typedef struct { int width,lines,scale,quarters,x,y,used; } SHAPE;                  // scale : pixels, or HALF for 1.5. quarters : of rows, for each line. used : pixels

/**
 * @brief      Where a picture goes, and how big.
 */
static void _MakeShape(const ARCLINE *l,SHAPE *s) {
    static const uint8_t scales[2][4] = { { 6,4,HALF,2 },{ 6,6,HALF,HALF } };       // Twice as many, by rate. The VGA's are second.
    static const uint8_t rows[] = { 10,8,6,5,4 };
    s->width = l->width;s->lines = l->lines;
    int twice = scales[l->isFast][l->rate & 3];
    if (l->width * twice / 2 > DSP_WIDTH) twice = (l->width * 3 / 2 <= DSP_WIDTH) ? HALF : 2;
    s->scale = twice;s->used = l->width * twice / 2;
    int i = 0;
    while (i < 4 && l->lines * rows[i] / 4 > DSP_HEIGHT) i++;
    s->quarters = rows[i];
    s->x = (DSP_WIDTH - s->used) / 2 / 4 * 4;
    s->y = (DSP_HEIGHT - l->lines * rows[i] / 4) / 2;
    if (s->y < 0) s->y = 0;
}

static inline void _Put(uint32_t **to,uint32_t a,uint32_t b,uint32_t c,uint32_t d) { // 4 pixels are 3 words.
    uint32_t *t = *to;
    t[0] = a | (b << 24);t[1] = (b >> 8) | (c << 16);t[2] = (c >> 16) | (d << 8);
    *to = t + 3;
}
static inline uint32_t _Between(uint32_t a,uint32_t b) { return (a & b) + (((a ^ b) & 0xFEFEFE) >> 1); }

/**
 * @brief      Pixels, wider, to the row. There are zeros after the last, so that it can be done four at a time.
 */
static void KEEPINRAM(_Widen)(uint32_t *to,const uint32_t *p,int width,int twice) {
    switch (twice) {
        case HALF:
            for (;width > 0;width -= 8,p += 8) {
                _Put(&to,p[0],_Between(p[0],p[1]),p[1],p[2]);
                _Put(&to,_Between(p[2],p[3]),p[3],p[4],_Between(p[4],p[5]));
                _Put(&to,p[5],p[6],_Between(p[6],p[7]),p[7]);
            }
            break;
        case 2:     for (;width > 0;width -= 4,p += 4) _Put(&to,p[0],p[1],p[2],p[3]);break;
        case 4:     for (;width > 0;width -= 2,p += 2) _Put(&to,p[0],p[0],p[1],p[1]);break;
        case 6:
            for (;width > 0;width -= 4,p += 4) { _Put(&to,p[0],p[0],p[0],p[1]);_Put(&to,p[1],p[1],p[2],p[2]);_Put(&to,p[2],p[3],p[3],p[3]); }
            break;
    }
}

static void _Fill(int x,int y,int w,int h,uint32_t c) { if (w > 0 && h > 0) DSPFillRect(x,y,w,h,c); }

/**
 * @brief      Draw a line, if it isn't what is there already.
 */
static void KEEPINRAM(_Do)(const ARCLINE *l) {
    static bool all = false,starts = false;
    static SHAPE shape;
    static int border = -1;
    static uint32_t pixels[ARC_LINE_BYTES + 16];
    if (l->line == ARC_LINE_START) { all = redraw;redraw = false;starts = true;return; }
    if (starts) {                                                                   // The first of a frame
        starts = false;
        if (all || l->width != shape.width || l->lines != shape.lines || l->border != border) {
            SHAPE s;
            _MakeShape(l,&s);
            if (memcmp(&s,&shape,sizeof(s)) != 0) all = true;
            shape = s;border = l->border;
            const uint32_t c = _Colour(border);
            const int h = shape.lines * shape.quarters / 4;
            _Fill(0,0,DSP_WIDTH,shape.y,c);_Fill(0,shape.y + h,DSP_WIDTH,DSP_HEIGHT - shape.y - h,c);
            _Fill(0,shape.y,shape.x,h,c);_Fill(shape.x + shape.used,shape.y,DSP_WIDTH - shape.x - shape.used,h,c);
            DSPFlush(0,DSP_HEIGHT);
        }
    }
    if (l->width != shape.width || l->lines != shape.lines || l->line >= shape.lines || l->line >= MOST_LINES) return; // (It changed half way down.)
    ARCLINE *was = SEEN(l->line);
    if (!all && memcmp(was,l,USED(l)) == 0) return;
    memcpy(was,l,USED(l));
    const int y = shape.y + l->line * shape.quarters / 4,rows = shape.y + (l->line + 1) * shape.quarters / 4 - y;
    if (y + rows > DSP_HEIGHT) return;
    _Pixels(l,pixels);
    memset(pixels + l->width,0,16 * 4);
    uint8_t *buffer = DSPRowBuffer();
    _Widen((uint32_t *)(buffer + shape.x * DSP_BYTES_PER_PIXEL),pixels,l->width,shape.scale);
    int first = shape.x * DSP_BYTES_PER_PIXEL,end = first + shape.used * DSP_BYTES_PER_PIXEL;
    if (shape.x > 0) {                                                              // The board copies pieces of 128 bytes, so give it whole ones.
        const uint32_t c = _Colour(border);
        for (int side = 0;side < 2;side++) {
            uint8_t *p = buffer + ((side == 0) ? shape.x - EDGE : shape.x + shape.used) * DSP_BYTES_PER_PIXEL;
            for (int i = 0;i < EDGE;i++) { *p++ = c;*p++ = c >> 8;*p++ = c >> 16; }
        }
    }
    first &= ~127;end = (end + 127) & ~127;
    if (end > DSP_STRIDE) end = DSP_STRIDE;
    DSPRowOutput(buffer,first,end - first,y,rows);
}

// *******************************************************************************************
//
//                                          The queue
//
// *******************************************************************************************

#ifdef RUNTIME

static bool _QueueInitialise(void) { return true; }
static ARCLINE job;
ARCLINE *VIDNext(void) { return &job; }
void VIDQueue(void) { _Do(&job); }
bool VIDReady(void) { return true; }
void VIDFlush(void) { }
void VIDEnd(void) { }

#else
#define JOBS            (64)                                                        // In internal RAM, which is quicker to fill. A power of 2
#define WAKE_AT         (8)                                                         // Waking the task costs more than queueing.
#define VIDEO_CORE      (1)
#define VIDEO_PRIORITY  (3)                                                         // Below the sound's and USB's

static ARCLINE *jobs;
static uint32_t added = 0,taken = 0;                                                // Ever
static bool sleeping = false;
static TaskHandle_t task = NULL;

#define GET(v)      __atomic_load_n(&(v),__ATOMIC_SEQ_CST)
#define SET(v,n)    __atomic_store_n(&(v),n,__ATOMIC_SEQ_CST)

static void KEEPINRAM(_Task)(void *arg) {
    while (true) {
        while (taken != GET(added)) { _Do(&jobs[taken % JOBS]);SET(taken,taken + 1); }
        SET(sleeping,true);                                                         // None : sleep, unless one came just now
        if (taken == GET(added)) ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        SET(sleeping,false);
    }
}

static void KEEPINRAM(_Wake)(void) { if (GET(sleeping)) xTaskNotifyGive(task); }

ARCLINE *KEEPINRAM(VIDNext)(void) {
    if (added - GET(taken) >= JOBS) { _Wake();while (added - GET(taken) >= JOBS) { } }
    return &jobs[added % JOBS];
}

void KEEPINRAM(VIDQueue)(void) {
    SET(added,added + 1);
    if (added - GET(taken) >= WAKE_AT) _Wake();
}

void VIDEnd(void) { _Wake(); }
bool KEEPINRAM(VIDReady)(void) { return GET(taken) == GET(added); }

/**
 * @brief      Wait until everything queued is drawn, as the frame buffer is wanted.
 */
void VIDFlush(void) {
    if (xTaskGetCurrentTaskHandle() == task) return;                                // (It is the drawing that wants it.)
    _Wake();
    while (!VIDReady()) vTaskDelay(1);
}

static bool _QueueInitialise(void) {
    jobs = heap_caps_calloc(JOBS,sizeof(ARCLINE),MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (jobs == NULL) jobs = _Allocate(JOBS * sizeof(ARCLINE));
    if (jobs == NULL) return false;
    xTaskCreatePinnedToCore(_Task,"video",4096,NULL,VIDEO_PRIORITY,&task,VIDEO_CORE);
    DSPSetWait(VIDFlush);
    return true;
}

#endif

bool VIDInitialise(void) {
    seen = _Allocate(MOST_LINES * ((sizeof(ARCLINE) + 7) & ~7));
    return seen != NULL && _QueueInitialise();
}

void VIDRedraw(void) { redraw = true; }
