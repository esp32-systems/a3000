// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      cpuarm_disassemble.c
//      Purpose :   ARM2 CPU emulation : the disassembler, for the debugger and traces.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      The syntax is BBC BASIC's assembler's (and Acorn's) : hex as &, registers R0-R12,
//      R13, R14 and PC, ^ for the S bit of LDM / STM, P for TEQP and the rest. A branch
//      shows the address it goes to. SWIs are shown by number (their names are the
//      debugger's business, later).
//
// *******************************************************************************************
// *******************************************************************************************

#include "cpuarm.h"

static const char *_conditions[16] = {                                              // The condition suffixes (AL : none)
    "EQ","NE","CS","CC","MI","PL","VS","VC","HI","LS","GE","LT","GT","LE","","NV"
};
static const char *_operations[16] = {                                              // Data processing, by opcode
    "AND","EOR","SUB","RSB","ADD","ADC","SBC","RSC","TST","TEQ","CMP","CMN","ORR","MOV","BIC","MVN"
};
static const char *_shifts[4] = { "LSL","LSR","ASR","ROR" };

/**
 * @brief      A register's name.
 *
 * @param[in]  n     0-15
 *
 * @return     "R0" ... "R14", "PC"
 */
static const char *_Register(int n) {
    static const char *names[16] = {
        "R0","R1","R2","R3","R4","R5","R6","R7","R8","R9","R10","R11","R12","R13","R14","PC"
    };
    return names[n & 15];
}

/**
 * @brief      A number, as BBC BASIC's assembler would show it : small ones in decimal,
 *             the rest in hex.
 *
 * @param      buffer  Where it goes
 * @param[in]  value   The number
 */
static void _Number(char *buffer,uint32_t value) {
    if (value < 10) {
        sprintf(buffer,"%u",(unsigned)value);
    } else {
        sprintf(buffer,"&%X",(unsigned)value);
    }
}

/**
 * @brief      A register shifted by an immediate (as in data processing and LDR / STR
 *             offsets), added to the end of buffer.
 *
 * @param      buffer  The text so far
 * @param[in]  op      The instruction
 */
static void _ShiftImmediate(char *buffer,uint32_t op) {
    int type = (op >> 5) & 3,amount = (op >> 7) & 31;
    strcat(buffer,_Register(op & 15));
    if (amount == 0 && type == 0) return;                                           // LSL #0 : no shift.
    char *end = buffer + strlen(buffer);
    if (amount == 0 && type == 3) {                                                 // ROR #0 : RRX
        strcpy(end,",RRX");
    } else {
        sprintf(end,",%s #%d",_shifts[type],amount == 0 ? 32 : amount);             // LSR / ASR #0 : by 32.
    }
}

/**
 * @brief      Disassemble one instruction.
 *
 * @param[in]  address  Where it is (for branches)
 * @param[in]  op       The instruction
 * @param      buffer   The text (64 bytes)
 */
void CPUARMDisassemble(uint32_t address,uint32_t op,char *buffer) {
    const char *cond = _conditions[op >> 28];
    char number[16];
    int rn = (op >> 16) & 15,rd = (op >> 12) & 15;
    buffer[0] = '\0';
    switch((op >> 25) & 7) {
        case 0:
            if ((op & 0x90) == 0x90) {
                if ((op & 0x0FC000F0) == 0x00000090) {                              // MUL MLA
                    if (op & 0x00200000) {
                        sprintf(buffer,"MLA%s%s %s,%s,%s,%s",cond,(op & 0x00100000) ? "S" : "",
                                _Register(rn),_Register(op),_Register(op >> 8),_Register(op >> 12));
                    } else {
                        sprintf(buffer,"MUL%s%s %s,%s,%s",cond,(op & 0x00100000) ? "S" : "",
                                _Register(rn),_Register(op),_Register(op >> 8));
                    }
                } else if ((op & 0x0FB00FF0) == 0x01000090) {                       // SWP
                    sprintf(buffer,"SWP%s%s %s,%s,[%s]",cond,(op & 0x00400000) ? "B" : "",
                            _Register(rd),_Register(op),_Register(rn));
                } else {
                    sprintf(buffer,"DCD &%08X",(unsigned)op);                                 // Undefined
                }
                return;
            }
            /* fall through */
        case 1: {                                                                   // Data processing
            int opcode = (op >> 21) & 15;
            bool s = (op & 0x00100000) != 0;
            char operand2[40];
            if (op & 0x02000000) {
                int rotate = (op >> 7) & 0x1E;
                uint32_t value = op & 0xFF;
                if (rotate) value = (value >> rotate) | (value << (32 - rotate));
                _Number(number,value);
                sprintf(operand2,"#%s",number);
            } else if (op & 0x10) {
                sprintf(operand2,"%s,%s %s",_Register(op),_shifts[(op >> 5) & 3],_Register(op >> 8));
            } else {
                operand2[0] = '\0';
                _ShiftImmediate(operand2,op);
            }
            if ((opcode & 0xC) == 0x8) {                                            // TST TEQ CMP CMN
                if (!s) { sprintf(buffer,"DCD &%08X",(unsigned)op);return; }
                sprintf(buffer,"%s%s%s %s,%s",_operations[opcode],cond,(rd == 15) ? "P" : "",_Register(rn),operand2);
            } else if (opcode == 0xD || opcode == 0xF) {                            // MOV MVN
                sprintf(buffer,"%s%s%s %s,%s",_operations[opcode],cond,s ? "S" : "",_Register(rd),operand2);
            } else {
                sprintf(buffer,"%s%s%s %s,%s,%s",_operations[opcode],cond,s ? "S" : "",_Register(rd),_Register(rn),operand2);
            }
            return;
        }
        case 3:
            if (op & 0x10) { sprintf(buffer,"DCD &%08X",(unsigned)op);return; }               // Undefined
            /* fall through */
        case 2: {                                                                   // LDR STR
            bool pre = (op & 0x01000000) != 0,up = (op & 0x00800000) != 0;
            bool t = !pre && (op & 0x00200000);
            char offset[40];
            if (op & 0x02000000) {
                strcpy(offset,up ? "" : "-");
                _ShiftImmediate(offset,op);
            } else {
                _Number(number,op & 0xFFF);
                sprintf(offset,"#%s%s",up ? "" : "-",number);
            }
            bool noOffset = !(op & 0x02000000) && (op & 0xFFF) == 0;
            sprintf(buffer,"%s%s%s%s %s,",(op & 0x00100000) ? "LDR" : "STR",cond,
                    (op & 0x00400000) ? "B" : "",t ? "T" : "",_Register(rd));
            char *end = buffer + strlen(buffer);
            if (rn == 15 && pre && !(op & 0x02000000) && !(op & 0x00200000)) {     // PC relative : show the address.
                uint32_t target = address + 8 + (up ? (op & 0xFFF) : -(op & 0xFFF));
                sprintf(end,"&%X",(unsigned)(target & 0x03FFFFFF));
            } else if (pre) {
                sprintf(end,noOffset ? "[%s]%s" : "[%s,%s]%s",_Register(rn),noOffset ? ((op & 0x00200000) ? "!" : "") : offset,
                        noOffset ? "" : ((op & 0x00200000) ? "!" : ""));
            } else {
                sprintf(end,"[%s],%s",_Register(rn),offset);
            }
            return;
        }
        case 4: {                                                                   // LDM STM
            static const char *modes[4] = { "DA","IA","DB","IB" };
            sprintf(buffer,"%s%s%s %s%s,{",(op & 0x00100000) ? "LDM" : "STM",cond,
                    modes[(op >> 23) & 3],_Register(rn),(op & 0x00200000) ? "!" : "");
            int r = 0;
            bool first = true;
            while (r < 16) {                                                        // Runs of three or more as Rn-Rm.
                if ((op & (1 << r)) == 0) { r++;continue; }
                int last = r;
                while (last < 15 && (op & (1 << (last + 1)))) last++;
                if (!first) strcat(buffer,",");
                first = false;
                strcat(buffer,_Register(r));
                if (last >= r + 2) {
                    strcat(buffer,"-");strcat(buffer,_Register(last));
                    r = last + 1;
                } else {
                    r++;
                }
            }
            strcat(buffer,(op & 0x00400000) ? "}^" : "}");
            return;
        }
        case 5: {                                                                   // B BL
            int32_t offset = (int32_t)(op << 8) >> 6;
            sprintf(buffer,"%s%s &%X",(op & 0x01000000) ? "BL" : "B",cond,(unsigned)((address + 8 + offset) & 0x03FFFFFC));
            return;
        }
        case 6:                                                                     // LDC STC
            sprintf(buffer,"%s%s CP%d,C%d,[%s...]",(op & 0x00100000) ? "LDC" : "STC",cond,(int)((op >> 8) & 15),rd,_Register(rn));
            return;
        default:
            if (op & 0x01000000) {                                                  // SWI
                sprintf(buffer,"SWI%s &%X",cond,(unsigned)(op & 0xFFFFFF));
            } else if (op & 0x10) {                                                 // MRC MCR
                sprintf(buffer,"%s%s CP%d,%d,%s,C%d,C%d,%d",(op & 0x00100000) ? "MRC" : "MCR",cond,(int)((op >> 8) & 15),
                        (int)((op >> 21) & 7),_Register(rd),rn,(int)(op & 15),(int)((op >> 5) & 7));
            } else {                                                                // CDP
                sprintf(buffer,"CDP%s CP%d,%d,C%d,C%d,C%d,%d",cond,(int)((op >> 8) & 15),(int)((op >> 20) & 15),rd,rn,(int)(op & 15),(int)((op >> 5) & 7));
            }
            return;
    }
}
