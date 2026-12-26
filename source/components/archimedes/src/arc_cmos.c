// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      arc_cmos.c
//      Purpose :   The clock and its memory, a PCF8583
//      Date :      25th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      It is on two of IOC's lines, C0 (data) and C1 (its clock), as I2C : a start is the data falling while the clock is high,
//      a stop is it rising then. Each byte has its highest bit first, and whoever got it holds the data low for a ninth clock.
//
//      It is at $A0. The first byte written is an address in its 256, which goes up as they are read or written. 1 to 6 are the
//      time, in BCD : hundredths, seconds, minutes, hours, the day with two bits of the year, and the month with the day of the
//      week. The rest have RISC OS's settings, which are kept in a file.
//

#include <string.h>
#include <time.h>
#include "arc_module.h"
#include "storage_module.h"

#define CMOS_ADDRESS    (0xA0)
#define SIZE            (256)
#define SETTINGS        (0x10)                                                      // Where RISC OS's settings start
#define SETTINGS_SUM    (0x3F)
#define YEAR            (0xC0)                                                      // The year, and then the century
#define ADFS_DISKS      (0xC7)                                                      // How many ADFS has. Bits 6-7 are the IDE ones.
#define SAVE_FRAMES     (50)

typedef enum { IDLE,ADDRESS,RECEIVING,SENDING } CMOSMODE;

static struct {
    uint8_t ram[SIZE];
    uint8_t pointer;
    bool clock,data;                                                                // As IOC has them
    bool dataOut;                                                                   // As the chip does. true : it lets go
    CMOSMODE mode;
    int bits;                                                                       // Of the byte so far
    uint8_t shift;
    bool acking,pointerNext,masterAck;
} cmos;

static char fileName[FS_MAXFILENAMESIZE+1] = "";
static bool isChanged = false;

/**
 * @brief      Is RISC OS 3's sum right ? It is the last byte of its settings.
 *
 * @param[out] sum     What it should be
 */
static bool _IsSumRight(uint8_t *sum) {
    *sum = 1;
    for (int i = SETTINGS;i < SIZE;i++) if (i != SETTINGS_SUM) *sum += cmos.ram[i];
    return *sum == cmos.ram[SETTINGS_SUM];
}

/**
 * @brief      Were they all made ? If RISC OS was stopped before it had, they are nearly all 0, and it wouldn't make them again.
 */
bool CMOSIsMade(void) {
    uint8_t sum;
    int used = 0;
    for (int i = SETTINGS;i < SIZE;i++) used += i != YEAR && i != YEAR + 1 && i != SETTINGS_SUM && cmos.ram[i] != 0;
    return used > 0 && (ARCGetSystem() == 2 || _IsSumRight(&sum));
}

bool CMOSLoad(const char *name) {
    snprintf(fileName,sizeof(fileName),"%s",name);
    memset(cmos.ram,0,SIZE);
    const int32_t h = STGIsAvailable() ? FSOpenMode(fileName,FSMODE_READ) : -1;
    if (h < 0) return false;
    const bool ok = FSRead(h,cmos.ram,SIZE) == SIZE;
    FSClose(h);
    if (ok && CMOSIsMade()) return true;
    memset(cmos.ram,0,SIZE);
    return false;
}

void CMOSSave(void) {
    if (!isChanged || fileName[0] == '\0') return;
    isChanged = false;
    const int32_t h = STGIsAvailable() ? FSOpenMode(fileName,FSMODE_WRITE | FSMODE_CREATE) : -1;
    if (h < 0 || FSWrite(h,cmos.ram,SIZE) != SIZE) LOG("Can't save %s",fileName);
    if (h >= 0) FSClose(h);
}

bool CMOSUpdate(void) {
    static int quiet = 0;
    quiet = (cmos.mode != IDLE) ? 0 : quiet + 1;
    if (quiet == SAVE_FRAMES) CMOSSave();
    return true;
}

/**
 * @brief      A number as BCD.
 */
static uint8_t _BCD(int n) {
    return (uint8_t)(((n / 10) << 4) | (n % 10));
}

/**
 * @brief      Put the time now in the clock's bytes.
 */
static void _CMOSTime(void) {
    uint64_t us = COMClockMicroseconds();
    const time_t now = time(NULL);
    const struct tm copy = *localtime(&now),*t = &copy;                             // (Windows has no localtime_r.)
    cmos.ram[1] = _BCD((int)((us / 10000) % 100));                                  // Hundredths
    cmos.ram[2] = _BCD(t->tm_sec % 60);
    cmos.ram[3] = _BCD(t->tm_min);
    cmos.ram[4] = _BCD(t->tm_hour);                                                 // (24 hour : bits 6-7 clear)
    cmos.ram[5] = (uint8_t)(((t->tm_year % 4) << 6) | _BCD(t->tm_mday));
    cmos.ram[6] = (uint8_t)((t->tm_wday << 5) | _BCD(t->tm_mon + 1));
}

/**
 * @brief      A reset (of the computer : the chip has its own battery, so its RAM stays).
 */
void CMOSReset(void) {
    cmos.mode = IDLE;
    cmos.clock = cmos.data = cmos.dataOut = true;
    cmos.acking = false;
}

/**
 * @brief      RISC OS 3 has to be told how many hard disks there are. It is asking, so say.
 */
static void _CMOSHardDisk(void) {
    uint8_t sum;
    const uint8_t disks = (cmos.ram[ADFS_DISKS] & 0x3F) | (IDEWhere()[0] ? 0x40 : 0);
    if (ARCGetSystem() == 2 || !_IsSumRight(&sum) || disks == cmos.ram[ADFS_DISKS]) return;
    cmos.ram[SETTINGS_SUM] += disks - cmos.ram[ADFS_DISKS];
    cmos.ram[ADFS_DISKS] = disks;isChanged = true;
}

/**
 * @brief      The chip only counts four years, so RISC OS keeps the year in its settings : put this one there. RISC OS 3's have
 *             a sum, in their last byte, which is kept right. RISC OS 2 has nothing there.
 */
static void _CMOSYear(void) {
    const time_t now = time(NULL);
    const struct tm copy = *localtime(&now);
    const uint8_t year = (uint8_t)(copy.tm_year % 100),century = (uint8_t)(19 + copy.tm_year / 100);
    uint8_t sum;
    if (!_IsSumRight(&sum) && cmos.ram[SETTINGS_SUM] != 0) return;       // Being changed, or not set yet.
    const uint8_t change = (uint8_t)(year - cmos.ram[YEAR] + century - cmos.ram[YEAR+1]);
    if (sum == cmos.ram[SETTINGS_SUM]) cmos.ram[SETTINGS_SUM] += change;
    cmos.ram[YEAR] = year;cmos.ram[YEAR+1] = century;
}

/**
 * @brief      The data line as the chip drives it.
 *
 * @return     false if it is holding it low
 */
bool CMOSData(void) {
    return cmos.dataOut;
}

/**
 * @brief      A byte has come in (address or data) : act on it.
 *
 * @return     true to acknowledge it
 */
static bool _CMOSByte(uint8_t byte) {
    if (cmos.mode == ADDRESS) {                                                     // The chip's address : is it us ?
        if ((byte & 0xFE) != CMOS_ADDRESS) { cmos.mode = IDLE;return false; }
        if (byte & 1) {                                                             // A read : send from the pointer
            cmos.mode = SENDING;                                                    // (after this acknowledge).
        } else {
            cmos.mode = RECEIVING;
            cmos.pointerNext = true;
        }
        return true;
    }
    if (cmos.pointerNext) {                                                         // A write's first byte : the address
        cmos.pointer = byte;
        cmos.pointerNext = false;
    } else {
        if (cmos.pointer > 6) isChanged = true;
        cmos.ram[cmos.pointer++] = byte;
    }
    return true;
}

/**
 * @brief      The next byte to send (a read) : the clock is brought up to date first.
 */
static uint8_t _CMOSNextByte(void) {
    if (cmos.pointer >= 1 && cmos.pointer <= 6) _CMOSTime();
    if (cmos.pointer == YEAR || cmos.pointer == YEAR+1) _CMOSYear();
    if (cmos.pointer == ADFS_DISKS) _CMOSHardDisk();
    return cmos.ram[cmos.pointer++];
}

/**
 * @brief      IOC has set the lines (it may not have changed them).
 *
 * @param[in]  clock  C1
 * @param[in]  data   C0
 */
void CMOSLines(bool clock,bool data) {
    bool wasClock = cmos.clock,wasData = cmos.data;
    cmos.clock = clock;cmos.data = data;
    if (clock && wasClock && data != wasData) {                                     // The data line moving, the clock high :
        if (!data) {                                                                // a start,
            cmos.mode = ADDRESS;
            cmos.bits = 0;cmos.shift = 0;cmos.acking = false;
        } else {                                                                    // or a stop.
            cmos.mode = IDLE;
        }
        cmos.dataOut = true;
        return;
    }
    if (clock && !wasClock) {                                                       // Rising : a bit is read.
        if ((cmos.mode == ADDRESS || cmos.mode == RECEIVING) && !cmos.acking && cmos.bits < 8) {
            cmos.shift = (uint8_t)((cmos.shift << 1) | (data ? 1 : 0));
            cmos.bits++;
        }
        if (cmos.mode == SENDING && cmos.bits == 9) {                               // The computer's acknowledge
            cmos.masterAck = !data;
        }
        return;
    }
    if (!clock && wasClock) {                                                       // Falling : the next bit goes out.
        if (cmos.mode == ADDRESS || cmos.mode == RECEIVING) {
            if (cmos.acking) {                                                      // The acknowledge is over.
                cmos.acking = false;
                cmos.dataOut = true;
                cmos.bits = 0;cmos.shift = 0;
            } else if (cmos.bits == 8) {                                            // A byte : take it, and acknowledge.
                CMOSMODE was = cmos.mode;
                if (_CMOSByte(cmos.shift)) {
                    cmos.acking = true;
                    cmos.dataOut = false;
                    if (was == ADDRESS && cmos.mode == SENDING) {                   // A read : the first byte goes out
                        cmos.bits = -1;                                             // after the acknowledge's clock.
                    }
                } else {
                    cmos.dataOut = true;
                }
            }
            return;
        }
        if (cmos.mode == SENDING) {
            if (cmos.bits == -1) {                                                  // The end of the address's acknowledge :
                cmos.acking = false;
                cmos.shift = _CMOSNextByte();                                       // the first byte's first bit.
                cmos.dataOut = (cmos.shift & 0x80) != 0;
                cmos.bits = 1;
            } else if (cmos.bits < 8) {                                             // The next bit.
                cmos.dataOut = ((cmos.shift << cmos.bits) & 0x80) != 0;
                cmos.bits++;
            } else if (cmos.bits == 8) {                                            // Let go, for the computer's acknowledge.
                cmos.dataOut = true;
                cmos.bits = 9;
                cmos.masterAck = false;
            } else {                                                                // After it : the next byte, or stop
                if (cmos.masterAck) {                                               // sending.
                    cmos.shift = _CMOSNextByte();
                    cmos.dataOut = (cmos.shift & 0x80) != 0;
                    cmos.bits = 1;
                } else {
                    cmos.dataOut = true;
                    cmos.mode = IDLE;
                }
            }
        }
    }
}
