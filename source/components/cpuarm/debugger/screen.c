// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      screen.c
//      Purpose :   6809 debugger : what is on its screen.
//      Date :      16th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

//
//      A grid of GRID_WIDTH x GRID_HEIGHT characters (the Neo6502 emulator's 5 x 7 font in
//      6 x 8 cells), which platform.c shows. The rows and columns below are from 0, inside a
//      blank row and column at each edge :
//
//          Rows 0-19, columns 0-46     Disassembly from the code address : address, word, instruction
//          Rows 0-19, columns 50-71    The registers, of the mode it is in
//          Rows 21-22                  The machine's description
//          Rows 24-31                  Memory from the data address, 16 bytes a row
//          Row 33                      The keys
//
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include "common_module.h"
#include "debugger_local.h"

#define CODE_LINES      (20)
#define MEMORY_LINES    (8)

DBGCELL dbgGrid[GRID_HEIGHT][GRID_WIDTH];
const uint16_t dbgColours[DBG_COLOURS] = { 0x004,0x0F0,0x0FF,0xFF0,0xF00 };         // As the Neo6502's.

/**
 * @brief      Put text in the grid. (Not inlined : GCC's array bounds check, -O2, then
 *             wrongly thinks it runs past the end of the strings.)
 *
 * @param[in]  col         Column
 * @param[in]  row         Row
 * @param[in]  text        Text
 * @param[in]  colour      Colour
 * @param[in]  background  Background colour
 */
static __attribute__((noinline)) void _Text(int col,int row,const char *text,int colour,int background) {
    for (col++,row++;*text != '\0' && col < GRID_WIDTH - 1;text++,col++) {
        int c = (uint8_t)*text;
        dbgGrid[row][col].character = (c < 0x20 || c > 0x7F) ? '?' : c;
        dbgGrid[row][col].colours = (colour << 4) | background;
    }
}

/**
 * @brief      Put a hex number in the grid
 */
static void _Hex(int col,int row,uint32_t value,int digits,int colour) {
    char buffer[12];
    snprintf(buffer,sizeof(buffer),"%0*X",digits,(unsigned)value);
    _Text(col,row,buffer,colour,DBG_BACKGROUND);
}

/**
 * @brief      Lower case, but for hex numbers : after $ or &, or ending in h, or a segment before a colon.
 */
static void _LowerCase(char *p) {
    while (*p != '\0') {
        if (!isalnum((unsigned char)*p)) {
            const bool isHex = *p == '$' || *p == '&';
            p++;
            while (isHex && isxdigit((unsigned char)*p)) p++;
            continue;
        }
        char *end = p,*digits = p;
        while (isalnum((unsigned char)*end)) end++;
        while (isxdigit((unsigned char)*digits)) digits++;
        const bool isHex = (digits == end - 1 && *digits == 'h' && end - p > 2) || (digits == end && end - p == 4 && *end == ':');
        for (;p < end;p++) if (!isHex) *p = tolower((unsigned char)*p);
    }
}

/**
 * @brief      The disassembly.
 */
static void _Code(void) {
    uint32_t a = dbg.codeAddress & ~3;
    for (int row = 0;row < CODE_LINES;row++) {
        char buffer[64],text[12];
        const bool isPC = (a == cpuarm.pc);
        const uint32_t op = DBGPeekWord(a);
        snprintf(text,sizeof(text),"%07X",(unsigned)a);
        _Text(0,row,text,isPC ? DBG_HIGHLIGHT : DBG_ADDRESS,(a == dbg.breakpoint) ? DBG_BREAKPOINT : DBG_BACKGROUND);
        _Hex(8,row,op,8,DBG_ADDRESS);
        CPUARMDisassemble(a,op,buffer);
        _LowerCase(buffer);
        buffer[30] = '\0';
        _Text(17,row,buffer,isPC ? DBG_HIGHLIGHT : DBG_DATA,DBG_BACKGROUND);
        a = (a + 4) & 0x3FFFFFF;
    }
}

static void _Registers(int col) {
    static const char *modes[4] = { "User","FIQ","IRQ","Supervisor" };
    char name[8],flags[] = "NZCVIF";
    for (int i = 0;i < 15;i++) {
        snprintf(name,sizeof(name),"R%d",i);
        _Text(col,i,name,DBG_ADDRESS,DBG_BACKGROUND);
        _Hex(col + 4,i,cpuarm.r[i],8,DBG_DATA);
    }
    _Text(col,15,"PC",DBG_ADDRESS,DBG_BACKGROUND);_Hex(col + 4,15,cpuarm.pc,7,DBG_DATA);
    for (int i = 0;i < 6;i++) if (!(cpuarm.psr & (0x80000000u >> i))) flags[i] = '-';
    _Text(col,17,flags,DBG_DATA,DBG_BACKGROUND);
    _Text(col + 7,17,modes[cpuarm.psr & CPUARM_PSR_MODE],DBG_DATA,DBG_BACKGROUND);
    if (cpuarm.lines & CPUARM_LINE_IRQ) _Text(col,18,"IRQ",DBG_HIGHLIGHT,DBG_BACKGROUND);
    if (cpuarm.lines & CPUARM_LINE_FIQ) _Text(col + 4,18,"FIQ",DBG_HIGHLIGHT,DBG_BACKGROUND);
    if (dbg.breakpoint != DBG_NONE) { _Text(col,19,"Break",DBG_ADDRESS,DBG_BACKGROUND);_Hex(col + 6,19,dbg.breakpoint,7,DBG_DATA); }
}

/**
 * @brief      The memory dump.
 */
static void _Memory(int top) {
    for (int row = 0;row < MEMORY_LINES;row++) {
        const uint32_t a = (dbg.dataAddress + row * 16) & 0x3FFFFFF;
        _Hex(0,top + row,a,7,DBG_ADDRESS);
        for (int col = 0;col < 16;col++) {
            const uint8_t d = (*dbg.machine->peek)(a + col);
            _Hex(8 + col * 3,top + row,d,2,DBG_DATA);
            char text[2] = { (char)((d >= 0x20 && d < 0x7F) ? d : '.'),'\0' };
            _Text(56 + col,top + row,text,DBG_DATA,DBG_BACKGROUND);
        }
    }
}

/**
 * @brief      A line about the machine : names and values in turn, with a tab before each change. The spaces between them, that
 *             put them in columns, are in it.
 */
static void _Described(int row,char *text) {
    int col = 0,colour = DBG_ADDRESS;
    while (text != NULL) {
        char *tab = strchr(text,'\t');
        if (tab != NULL) *tab++ = '\0';
        _Text(col,row,text,colour,DBG_BACKGROUND);
        col += strlen(text);text = tab;
        colour = (colour == DBG_ADDRESS) ? DBG_DATA : DBG_ADDRESS;
    }
}

/**
 * @brief      Fill the grid with the debugger screen.
 */
void DBGDrawScreen(void) {
    char buffer[96];
    for (int row = 0;row < GRID_HEIGHT;row++) {
        for (int col = 0;col < GRID_WIDTH;col++) {
            dbgGrid[row][col].character = ' ';
            dbgGrid[row][col].colours = DBG_BACKGROUND;
        }
    }
    _Code();
    _Registers(52);
    for (int line = 0;line < 2;line++) {
        (*dbg.machine->describe)(line,buffer,sizeof(buffer));
        _Described(21 + line,buffer);
    }
    _Memory(24);
    _Text(0,33,"F1 reset 2 PC 5 run 7 step 8 over 9 break",DBG_ADDRESS,DBG_BACKGROUND);
}
