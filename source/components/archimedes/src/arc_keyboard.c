// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      arc_keyboard.c
//      Purpose :   The keyboard and mouse, as IOC's serial line has them
//      Date :      25th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      The A3000 sends $FF, and the keyboard answers with it, then the same with $FE and $FD : that is a reset. After it :
//
//          $30-$33     From the A3000 : go on. Bit 0 is that it wants keys, and bit 1 the mouse
//          $Cr $Cc     To it : the key in row r and column c has gone down. $Dr $Dc : up
//          $xx $yy     How far the mouse has moved, 7 bits each. Its buttons are keys, in row 7
//          $3F         From it, between the two bytes of either of those
//          $00-$07     From it : the lights
//          $20         From it : which keyboard is it ? $81
//
//      The keys are where the PC has them. The A3000's own pound sign is where a British PC has #.
//

#include <string.h>
#include "arc_module.h"
#include "keyboard_module.h"
#include "hid_module.h"
#include "usb_keycodes.h"

#define RESET           (0xFF)
#define RESET_2         (0xFE)
#define RESET_3         (0xFD)
#define GO_ON           (0x3F)
#define WHICH           (0x20)
#define WHICH_ANSWER    (0x81)
#define MOUSE_NOW       (0x22)
#define BYTE_CYCLES     (ARC_CLOCK / 31250 * 11)
#define QUEUE           (64)
#define BUTTON_KEYS     (0x70)                                                      // Left, middle, right
#define MOST_MOVE       (63)
#define MOUSE_SCALE     (2)                                                         // A PC's mouse says twice as much, for as far.

static const uint8_t keyMap[][2] = {                                                // The PC's, then the row and column
    { KEY_ESC,0x00 },{ KEY_F1,0x01 },{ KEY_F2,0x02 },{ KEY_F3,0x03 },{ KEY_F4,0x04 },
    { KEY_F5,0x05 },{ KEY_F6,0x06 },{ KEY_F7,0x07 },{ KEY_F8,0x08 },{ KEY_F9,0x09 },
    { KEY_F10,0x0A },{ KEY_F11,0x0B },{ KEY_F12,0x0C },
    { KEY_PAUSE,0x0F },
    { KEY_GRAVE,0x10 },{ KEY_1,0x11 },{ KEY_2,0x12 },{ KEY_3,0x13 },{ KEY_4,0x14 },
    { KEY_5,0x15 },{ KEY_6,0x16 },{ KEY_7,0x17 },{ KEY_8,0x18 },{ KEY_9,0x19 },
    { KEY_0,0x1A },{ KEY_MINUS,0x1B },{ KEY_EQUAL,0x1C },{ KEY_BACKSPACE,0x1E },{ KEY_INSERT,0x1F },
    { KEY_HOME,0x20 },{ KEY_PAGEUP,0x21 },{ KEY_NUMLOCK,0x22 },{ KEY_KPSLASH,0x23 },
    { KEY_KPASTERISK,0x24 },{ KEY_KPMINUS,0x25 },{ KEY_TAB,0x26 },{ KEY_Q,0x27 },{ KEY_W,0x28 },
    { KEY_E,0x29 },{ KEY_R,0x2A },{ KEY_T,0x2B },{ KEY_Y,0x2C },{ KEY_U,0x2D },{ KEY_I,0x2E },
    { KEY_O,0x2F },
    { KEY_P,0x30 },{ KEY_LEFTBRACE,0x31 },{ KEY_RIGHTBRACE,0x32 },{ KEY_BACKSLASH,0x33 },
    { KEY_102ND,0x33 },{ KEY_HASHTILDE,0x1D },{ KEY_DELETE,0x34 },{ KEY_END,0x35 },
    { KEY_PAGEDOWN,0x36 },{ KEY_KP7,0x37 },{ KEY_KP8,0x38 },{ KEY_KP9,0x39 },
    { KEY_LEFTCTRL,0x3B },{ KEY_A,0x3C },{ KEY_S,0x3D },{ KEY_D,0x3E },{ KEY_F,0x3F },
    { KEY_G,0x40 },{ KEY_H,0x41 },{ KEY_J,0x42 },{ KEY_K,0x43 },{ KEY_L,0x44 },
    { KEY_SEMICOLON,0x45 },{ KEY_APOSTROPHE,0x46 },{ KEY_ENTER,0x47 },{ KEY_KP4,0x48 },
    { KEY_KP5,0x49 },{ KEY_KP6,0x4A },{ KEY_KPPLUS,0x4B },{ KEY_LEFTSHIFT,0x4C },
    { KEY_Z,0x4E },{ KEY_X,0x4F },
    { KEY_C,0x50 },{ KEY_V,0x51 },{ KEY_B,0x52 },{ KEY_N,0x53 },{ KEY_M,0x54 },
    { KEY_COMMA,0x55 },{ KEY_DOT,0x56 },{ KEY_SLASH,0x57 },{ KEY_RIGHTSHIFT,0x58 },
    { KEY_UP,0x59 },{ KEY_KP1,0x5A },{ KEY_KP2,0x5B },{ KEY_KP3,0x5C },{ KEY_CAPSLOCK,0x5D },
    { KEY_LEFTALT,0x5E },{ KEY_SPACE,0x5F },
    { KEY_RIGHTALT,0x60 },{ KEY_RIGHTCTRL,0x61 },{ KEY_LEFT,0x62 },{ KEY_DOWN,0x63 },
    { KEY_RIGHT,0x64 },{ KEY_KP0,0x65 },{ KEY_KPDOT,0x66 },{ KEY_KPENTER,0x67 },
};

static struct {
    bool isReady,wantsKeys,wantsMouse;
    bool isHalfSent,isWaiting;                                                      // The first byte of two has gone. Or both have.
    uint8_t second;
    uint8_t bytes[QUEUE];int bytesIn,bytesOut;                                      // To be sent
    uint16_t events[QUEUE];int eventsIn,eventsOut;                                  // Keys : bit 8 is up.
    int moveX,moveY;
    int64_t next;                                                                   // When the line is free
    bool isDown[128];
} kbd;

static uint8_t codes[256];                                                          // For each of the PC's keys. $FF for none
static uint8_t held = 0,pads = 0,secondPad = 0,heldPads = 0,typedKey = 0;                         // USB keys, but for the pads
static bool typedShift = false;
static int padKeys = 0;

void KEYReset(void) {
    memset(&kbd,0,sizeof(kbd));
    memset(codes,0xFF,sizeof(codes));
    for (unsigned i = 0;i < sizeof(keyMap) / sizeof(keyMap[0]);i++) codes[keyMap[i][0]] = keyMap[i][1];
}

static void _Send(uint8_t byte) { if (kbd.bytesIn - kbd.bytesOut < QUEUE) kbd.bytes[kbd.bytesIn++ % QUEUE] = byte; }
static void _SendPair(uint8_t first,uint8_t second) { _Send(first);kbd.second = second;kbd.isHalfSent = true; }

static int _Move(int *left) {
    int n = *left / MOUSE_SCALE;
    n = (n < -MOST_MOVE) ? -MOST_MOVE : (n > MOST_MOVE) ? MOST_MOVE : n;
    *left -= n * MOUSE_SCALE;
    return n;
}

/**
 * @brief      Start on the next key or move, if the A3000 is ready for it.
 */
static void _NextPair(void) {
    if (!kbd.isReady || kbd.isHalfSent || kbd.isWaiting) return;
    if (kbd.wantsKeys && kbd.eventsIn != kbd.eventsOut) {
        const uint16_t e = kbd.events[kbd.eventsOut++ % QUEUE];
        const uint8_t kind = (e & 0x100) ? 0xD0 : 0xC0;
        _SendPair(kind | ((e >> 4) & 15),kind | (e & 15));
    } else if (kbd.wantsMouse && (kbd.moveX / MOUSE_SCALE != 0 || kbd.moveY / MOUSE_SCALE != 0)) {
        const int x = _Move(&kbd.moveX),y = _Move(&kbd.moveY);
        _SendPair(x & 0x7F,y & 0x7F);
    }
}

void KEYReceive(uint8_t byte) {
    if (byte == RESET) {
        kbd.isReady = kbd.wantsKeys = kbd.wantsMouse = kbd.isHalfSent = kbd.isWaiting = false;
        kbd.bytesIn = kbd.bytesOut = 0;
        memset(kbd.isDown,0,sizeof(kbd.isDown));kbd.eventsIn = kbd.eventsOut = 0;   // (Keys that are down are sent again.)
        _Send(RESET);
        return;
    }
    if (!kbd.isReady) {
        if (byte != RESET_2 && byte != RESET_3) { _Send(RESET);return; }
        _Send(byte);
        kbd.isReady = byte == RESET_3;
        return;
    }
    if (byte == WHICH) _Send(WHICH_ANSWER);
    else if (byte == MOUSE_NOW) { if (!kbd.isHalfSent && !kbd.isWaiting) { const int x = _Move(&kbd.moveX);_SendPair(x & 0x7F,_Move(&kbd.moveY) & 0x7F); } }
    else if (byte >= 0x30 && byte <= 0x33) { kbd.wantsKeys = (byte & 1) != 0;kbd.wantsMouse = (byte & 2) != 0;kbd.isHalfSent = kbd.isWaiting = false; }
    else if (byte == GO_ON) { if (kbd.isHalfSent) { _Send(kbd.second);kbd.isHalfSent = false;kbd.isWaiting = true; } }
    else if ((byte & 0xF0) == 0x40) _Send(0xE0 | (byte & 15));
    _NextPair();
}

void KEEPINRAM(KEYUpdate)(int64_t now) {
    if (now < kbd.next) return;
    _NextPair();
    if (kbd.bytesIn == kbd.bytesOut) return;
    if (IOCKeyboardByte(kbd.bytes[kbd.bytesOut % QUEUE])) { kbd.bytesOut++;kbd.next = now + BYTE_CYCLES; }
}

// *******************************************************************************************
//
//                                          Typing
//
// *******************************************************************************************

#define DOWN_FRAMES     (2)
#define KEY_FRAMES      (4)
#define LINE_FRAMES     (12)                                                        // After Return, or F12, which is \f

static char typing[2048];
static int typeAt = -1,typeFrame = 0;                                               // -1 : not typing

void KEYType(const char *text) {
    if (typeAt < 0) { typing[0] = '\0';typeAt = typeFrame = 0; }                    // Or else it goes after what is being typed.
    if (typeAt > 0) { memmove(typing,typing + typeAt,strlen(typing + typeAt) + 1);typeAt = 0; }
    strncat(typing,text,sizeof(typing) - 1 - strlen(typing));
}
bool KEYIsTyping(void) { return typeAt >= 0; }

static uint8_t _Key(char c,bool *isShifted) {
    static const char plain[] = "1234567890-=[];'\\,./` \n\f",shifted[] = "!@#$%^&*()_+{}:\"|<>?~";
    static const uint8_t keys[] = {
        KEY_1,KEY_2,KEY_3,KEY_4,KEY_5,KEY_6,KEY_7,KEY_8,KEY_9,KEY_0,KEY_MINUS,KEY_EQUAL,KEY_LEFTBRACE,KEY_RIGHTBRACE,KEY_SEMICOLON,
        KEY_APOSTROPHE,KEY_BACKSLASH,KEY_COMMA,KEY_DOT,KEY_SLASH,KEY_GRAVE,KEY_SPACE,KEY_ENTER,KEY_F12
    };
    *isShifted = c >= 'A' && c <= 'Z';
    if (*isShifted) return KEY_A + c - 'A';
    if (c >= 'a' && c <= 'z') return KEY_A + c - 'a';
    const char *p = strchr(plain,c);
    if (p != NULL && c != '\0') return keys[p - plain];
    p = strchr(shifted,c);
    *isShifted = true;
    return (p != NULL && c != '\0') ? keys[p - shifted] : 0;
}

static void _Type(void) {
    typedKey = 0;typedShift = false;
    if (typeAt < 0) return;
    const char c = typing[typeAt];
    if (c == '\0') { typeAt = -1;return; }
    if (typeFrame < DOWN_FRAMES) typedKey = _Key(c,&typedShift);
    if (++typeFrame >= ((c == '\n' || c == '\f') ? LINE_FRAMES : KEY_FRAMES)) { typeFrame = 0;typeAt++; }
}

// *******************************************************************************************
//
//                                      What is pressed
//
// *******************************************************************************************

static const struct { const char *name;uint8_t keys[6]; } padSets[KEY_PADS] = {     // Left, right, up, down, and two buttons. There is no usual set.
    { "Z X ' / Return",{ KEY_Z,KEY_X,KEY_APOSTROPHE,KEY_SLASH,KEY_ENTER,KEY_SPACE } },
    { "Z X ; . Space",{ KEY_Z,KEY_X,KEY_SEMICOLON,KEY_DOT,KEY_SPACE,KEY_ENTER } },
    { "Z X K M Return",{ KEY_Z,KEY_X,KEY_K,KEY_M,KEY_ENTER,KEY_SPACE } },
    { "Cursors, Space",{ KEY_LEFT,KEY_RIGHT,KEY_UP,KEY_DOWN,KEY_SPACE,KEY_ENTER } },
    { "The A3010's ports",{ 0 } }
};
int KEYGetPad(void) { return padKeys; }
void KEYSetPad(int n) { padKeys = (n + KEY_PADS) % KEY_PADS; }
const char *KEYPadName(void) { return padSets[padKeys].name; }
void KEYSetJoystick(int pad,uint8_t bits) { if (pad == 0) pads = bits; else secondPad = bits; }

/**
 * @brief      The later models' joystick port. Up, down, left, right and fire are 0 when they are pressed, and its top bits are 011.
 */
uint8_t KEYPortJoystick(int port) {
    const uint8_t b = (port == 0) ? (uint8_t)((padKeys == KEY_PAD_PORT ? pads : 0) | heldPads) : (padKeys == KEY_PAD_PORT) ? secondPad : 0;
    return 0x7F & ~(((b & JOY_UP) ? 1 : 0) | ((b & JOY_DOWN) ? 2 : 0) | ((b & JOY_LEFT) ? 4 : 0) | ((b & JOY_RIGHT) ? 8 : 0) | ((b & (JOY_FIRE | JOY_SECOND)) ? 16 : 0));
}
void KEYHoldJoystick(uint8_t bits) { heldPads = bits; }
void KEYHold(uint8_t usbKey) { held = usbKey; }

void KEYScan(void) {
    static int32_t lastX = 0,lastY = 0;
    bool now[128];
    memset(now,0,sizeof(now));
    _Type();
    for (int k = 0;k < 256;k++) if (codes[k] != 0xFF && (KBDIsUSBKeyDown(k) || (k != 0 && (k == held || k == typedKey)))) now[codes[k]] = true;
    if (typedShift) now[codes[KEY_LEFTSHIFT]] = true;
    for (int i = 0;i < 6 && padKeys != KEY_PAD_PORT;i++) if ((pads | heldPads) & (1 << i)) now[codes[padSets[padKeys].keys[i]]] = true;
    int32_t x,y,buttons;
    HIDGetMouseStatus(&x,&y,&buttons);
    if (buttons & 1) now[BUTTON_KEYS] = true;
    if (buttons & 4) now[BUTTON_KEYS + 1] = true;
    if (buttons & 2) now[BUTTON_KEYS + 2] = true;
    for (int k = 0;k < 128 && kbd.wantsKeys;k++) if (now[k] != kbd.isDown[k] && kbd.eventsIn - kbd.eventsOut < QUEUE) {
        kbd.isDown[k] = now[k];
        kbd.events[kbd.eventsIn++ % QUEUE] = k | (now[k] ? 0 : 0x100);
    }
    if (HIDGetMouseMovement(&x,&y)) {
        if (kbd.isReady) { kbd.moveX += x - lastX;kbd.moveY -= y - lastY; }
        lastX = x;lastY = y;
    }
}
