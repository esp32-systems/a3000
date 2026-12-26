# The A3000's hardware

What is known of the BBC A3000 (Acorn, 1989), for writing the emulator. It comes from
MAME's driver (`src/mame/acorn/aa310.cpp`, machine `aa3000`, and
`src/devices/machine/acorn_memc.cpp`, `acorn_ioc.cpp`) and Arculator's source
(`src/memc.c`, `mem.c`, `ioc.c`, `vidc.c`, `keyboard.c`, `wd1770.c`, `cmos.c`), read as
references : none of their code is used.
What the ROM itself does was seen by running it. Where the two disagree, or
say nothing, it is noted.

## The machine

| | |
| --- | --- |
| CPU | ARM2 at 8MHz (24MHz / 3). No SWP, no cache, no coprocessor. |
| Chips | MEMC1a, VIDC1a and IOC, each its own chip, at 8MHz (VIDC's pixel clock 24MHz). |
| RAM | 1MB (2MB with the upgrade : MAME offers 1MB and 2MB). |
| ROM | RISC OS 3.11 (29 Sep 1992), 2MB, at &3800000 : four 512K ROMs, a byte lane each. (SHA-1 3487729e87bebc9cb51665838c27beff22f7b3bd. Its byte lanes' CRCs are MAME's `aa3000` "311" set, `0296,041-02` to `0296,044-02` : 84185879, c7584553, ff5acf17, e2a3480e.) The A3000 shipped with RISC OS 2.00 (512K) ; 3.10 and 3.11 were upgrades. |
| Video | VIDC1a, 24MHz pixel clock. |
| Floppy | WD1772 (8MHz) and one 3.5" 800K drive (MAME : "35dd"), on IOC peripheral 1, with two latches. |
| Serial, printer | A 6551 ACIA (1.8432MHz), on peripheral 3 ; the printer port is a latch on peripheral 5. |
| Keyboard | Built in, on the IOC's serial line (KART). Mouse through the keyboard. |
| Clock and CMOS | PCF8583 on the IOC's I2C lines. |
| Expansion | One podule slot (external) and the mini podule slot. Econet (optional, on peripheral 2). |

## The memory map (26 bits)

| Address | Read | Write |
| --- | --- | --- |
| &0000000-&1FFFFFF | Logical RAM, through MEMC's page table (32MB) | the same |
| &2000000-&2FFFFFF | Physical RAM (supervisor modes only), mirrored to fill | the same |
| &3000000-&33FFFFF | I/O : podules (&3000000-&300FFFF), IOC and its peripheral selects (supervisor only) | the same |
| &3400000-&35FFFFF | (low ROM : none fitted) | VIDC registers |
| &3600000-&37FFFFF | (low ROM) | MEMC registers (the address is the data) |
| &3800000-&3FFFFFF | The ROM (2MB, mirrored) | MEMC's page table (the address is the data) |

After a reset, MEMC shows the ROM at 0 (reads of logical memory give the ROM), so that
the vector at 0 is the ROM's. MAME ends this at the first page table write or the first
physical or I/O access. The ROM's first instruction is `B &38001AC`, which runs on in the
ROM at its own address.

## MEMC

### Registers (writes to &3600000-&37FFFFF)

The register is address bits 17-19 ; the value is in the address too. For 0-6 it is
bits 2-16, in units of 16 bytes, an offset into physical RAM.

| Reg | Address | |
| --- | --- | --- |
| 0 | &3600000 | Vinit : the video address at the start of the frame |
| 1 | &3620000 | Vstart : where the video buffer starts (it wraps to here) |
| 2 | &3640000 | Vend : where it ends (wraps after Vend + 16) |
| 3 | &3660000 | Cinit : the cursor's data |
| 4 | &3680000 | Sstart : the next sound buffer's start (MAME : clears the sound interrupt) |
| 5 | &36A0000 | SendN : the next sound buffer's end (+16, MAME) |
| 6 | &36C0000 | Sptr : start sound now (reloads from Sstart and SendN, sets the sound interrupt) |
| 7 | &36E0000 | Control |

Control (register 7), the address's bits :

| Bits | |
| --- | --- |
| 2-3 | Page size : 0 4K, 1 8K, 2 16K, 3 32K |
| 4-5 | Low ROM speed |
| 6-7 | High ROM speed : 0 450ns, 1 325ns, 2 200ns, 3 200ns with 60ns nibble mode (Arculator : N/S cycles 4/4, 3/3, 2/2, 2/1) |
| 8-9 | DRAM refresh (1 only in vertical blank, 3 always) |
| 10 | Video and cursor DMA on |
| 11 | Sound DMA on |
| 12 | OS mode |
| 13 | Test mode |

RISC OS 3.11 first writes &36E000C (32K pages, everything else 0), seen at &38002AC.

### The page table (writes to &3800000-&3FFFFFF)

128 entries, each a physical page with the logical page it shows and its protection.
The bits of the address :

| Page size | Physical page | Logical page | |
| --- | --- | --- | --- |
| 4K | bits 0-6 | bits 12-22, then bits 10-11 as its bits 11-12 | |
| 8K | bits 1-6 as 0-5, bit 0 as 6 | bits 13-22, then bits 10-11 as its bits 10-11 | |
| 16K | bits 2-6 as 0-4, bit 0 as 5, bit 1 as 6 | bits 14-22, then bits 10-11 as 9-10 | bit 13 unused |
| 32K | bits 3-6 as 0-3, bit 0 as 4, bit 2 as 5, bit 1 as 6 | bits 15-22, then bits 10-11 as 8-9 | bits 13-14 unused |

Bits 8-9 are the protection level (PPL). Bit 7 (and bit 12, for 8K pages and larger)
select the MEMC, with more than one for 8MB or more : not needed on the A3000.

A physical page shows at one logical page only : setting it removes any other logical
page that pointed at it (MAME).

### Protection

| | Supervisor | OS mode (control bit 12) | User |
| --- | --- | --- | --- |
| PPL 0 | read, write | read, write | read, write |
| PPL 1 | read, write | read, write | read |
| PPL 2, 3 | read, write | read | none |

A logical page with no physical page aborts, in every mode. Physical RAM, I/O, VIDC and
MEMC (&2000000 up) in user mode abort. (A read gives anything, a write is not made.)
MAME doesn't pass the abort to its ARM ; Arculator does.

### DMA

- **Video** : 16 bytes at a time from Vinit on, wrapping from Vend + 16 to Vstart. The
  cursor : from Cinit, 2 words a line (32 pixels, 2 bits each).
- **Sound** : 16 bytes at each request from VIDC. At the end of the buffer it swaps to the
  next (Sstart, SendN) and raises the sound interrupt (IOC IRQ B bit 1).

## IOC (at &3200000)

Registers are bytes on data bits 16-23 (a word written puts the byte in bits 16-23 ;
RISC OS writes bytes, repeated on all four lanes). The address is IOA[6:2] register,
[18:16] peripheral select, [20:19] cycle speed, [21] IOC itself.

| Offset | Read | Write |
| --- | --- | --- |
| &00 | Control : bits 0-5 the C0-C5 lines, 6 IF (inverted?), 7 IR (flyback, Arculator : set during vertical sync) | Control : C0-C5 |
| &04 | Serial (KART) received byte : clears IRQ B bit 7 | Serial byte to send : clears IRQ B bit 6 |
| &10 | IRQ A status | |
| &14 | IRQ A request (status and mask) | IRQ A clear (bits 2-6) |
| &18 | IRQ A mask | IRQ A mask |
| &20 | IRQ B status | |
| &24 | IRQ B request | |
| &28 | IRQ B mask | IRQ B mask |
| &30 | FIQ status | |
| &34 | FIQ request | |
| &38 | FIQ mask | FIQ mask |
| &40,&44 | Timer 0 count, low and high (as last latched) | Timer 0 reload, low and high |
| &48 | | Timer 0 go (load the count from the reload, and run) |
| &4C | | Timer 0 latch (copy the count, to read) |
| &50-&5C | Timer 1, the same | |
| &60-&6C | Timer 2 (the 6551 serial port's baud rate) | |
| &70-&7C | Timer 3 (the keyboard line's baud rate) | |

The timers count down at 2MHz. At 0 they reload, and timers 0 and 1 raise their
interrupt. RISC OS sets timer 0 to &4E20 (20,000 : 10ms) and timer 3 to 1 (31,250
baud). (Both seen at &38115C8 and &38116D4.)

The interrupt bits :

| Bit | IRQ A | IRQ B | FIQ |
| --- | --- | --- | --- |
| 0 | IL6 : printer busy | IL0 : podule FIQ as IRQ | FH0 : 1772 data request (DRQ) |
| 1 | IL7 : (not connected) | IL1 : sound buffer (MEMC) | FH1 : 1772 interrupt (INTRQ) |
| 2 | IF : printer acknowledge (falling edge) | IL2 : the 6551 serial port | FL : Econet (active low) |
| 3 | IR : vertical flyback (rising edge) | IL3 : (not connected) | C3 (not driven) |
| 4 | POR : power on reset | IL4 : the disk was changed | C4 (not driven) |
| 5 | Timer 0 | IL5 : podule IRQ | C5 (not driven) |
| 6 | Timer 1 | KART transmit empty | IL0 : podule FIQ |
| 7 | 1 (forced) | KART receive full | 1 (forced) |

At reset IRQ A status is &90 (POR and the forced bit), IRQ B &40 (transmit empty), FIQ
&80. (MAME's comments swap the IR and IF labels ; its code is as above.)

The A3000's control lines (MAME) : C0 the I2C data line (PCF8583), C1 the clock line, C2
reads the selected floppy drive's ready line (1 when it is ready), C3 and C4
are not connected (read 1), C5 is sound mute (not done in MAME). The control register's
bits 0-5 read the lines, bit 6 IF and bit 7 IR ; unconnected lines read 1, and a reset
drives them all high.

### Peripherals on the IOC's selects

Peripheral n is at &3200000 + n * &10000. Address bits 19-20 are the cycle speed (slow,
medium, fast, synchronous) and change nothing else, so each is seen at four addresses :
RISC OS uses &3310000 for the 1772 (bits 19-20 = 2) and &3350000 for the latches, for
example. Registers are a word apart (address bits 2 up).

| Peripheral | Address (as RISC OS uses it) | |
| --- | --- | --- |
| 1 | &3310000 | WD1772 floppy controller |
| 2 | &33A0000 | Econet (an MC6854, on the optional module) |
| 3 | &33B0000 | 6551 ACIA serial port |
| 4 | &3240000 | Internal podules (the mini podule) |
| 5 | &3350000 | Printer data and the latches |
| 6 | &3260000 | The backplane's podule interrupt state (+0) and mask (+4) |
| 7 | &3270000 | External expansion |

### The hard disk's card (the emulator's own)

Slot 0. It isn't a card that was made. Its ROM (`card/hardcard.s`) is a byte to each word at &3240000 : an extended
identity, then a module. Its interrupt is bit 0 of the first byte, and IOC's IRQ B bit 5. The registers are at
&3002000 + n * 4, as a PC's port &1F0 + n, with the data's 16 bits on the bus's low half when read and its high when
written. The other status, a PC's &3F6, is at &3002818.

RISC OS 3.11's ADFS (2.67), as its code shows :

- It has its own IDE routines. It uses the A5000's controller (&30107C0, IRQ B bit 3) only if `OS_ReadSysInfo` 2 finds
  that machine's I/O chips. Otherwise it sends out service call &10801.
- To claim that, a module gives R1 = 0, R2 = the registers, R3 = the address of its interrupt's status and R4 = the mask for
  it, R5 and R6 the same to enable it (ADFS doesn't use them), and R7 and R8 = its routines to read and write a sector's
  data, or 0 for ADFS's.
- It asks when it starts, which is before a card's modules do. So this one starts ADFS again at service call &27, the end
  of a reset.
- How many IDE disks there are is bits 6-7 of the clock chip's byte &C7. The emulator sets it as the disk is put in or
  taken out, and the sum with it.

### The WD1772

| Offset | Read | Write |
| --- | --- | --- |
| +0 | Status (clears FIQ bit 1, INTRQ) | Command |
| +4 | Track | Track |
| +8 | Sector | Sector |
| +&C | Data (clears FIQ bit 0, DRQ) | Data (the same) |

Each byte is moved by an FIQ (DRQ is FIQ bit 0) ; the end of a command is FIQ bit 1
(INTRQ). (Arculator : reading the status clears INTRQ ; Force Interrupt, command &D, is
taken even while busy, the others not. MAME runs its 1772 with the motor control
disabled, the latch doing it.)

### The latches and the printer (peripheral 5, &3350000)

| Offset | | |
| --- | --- | --- |
| +&10 | write | Printer data |
| +&18 | write | Latch B |
| +&40 | write | Latch A |

Reads of the latches give 0 in MAME. (MAME's comment at the top of its file has latch A
and B the other way round ; its code, and Arculator's, are as here.)

Latch A :

| Bit | |
| --- | --- |
| 0-3 | Drive select 0-3, active low |
| 4 | Side select : 0 side 1, 1 side 0 |
| 5 | Motor : 0 on |
| 6 | Floppy in use (not done in MAME) |
| 7 | Not used (Arculator : clears disc changed, before RISC OS 2 only) |

Latch B :

| Bit | |
| --- | --- |
| 1 | 1772 DDEN : 0 double density (Arculator : density = bit 1 clear) |
| 3 | 1772 master reset (MAME ; Arculator ignores it) |
| 4 | Printer strobe |
| 0, 2, 5-7 | Not used |

### The 6551

The serial port's chip, its interrupt IOC IRQ B bit 2. MAME clocks it from a 1.8432MHz
crystal, and IOC timer 2 is the baud rate's clock too. Its four registers (data, status,
command, control) a word apart.

## VIDC

A register is the word's top 6 bits ; its data the rest.

| Top byte | | |
| --- | --- | --- |
| &00-&3C | Palette 0-15 | 13 bits : 0-3 red, 4-7 green, 8-11 blue, 12 supremacy |
| &40 | Border | |
| &44-&4C | Cursor colours 1-3 | |
| &60-&7C | Stereo image, channels 0-7 | bits 0-2 : 1 full left ... 4 centre ... 7 full right |
| &80 | HCR | horizontal cycle : (bits 14-23) * 2 + 2 pixels |
| &84 | HSWR | horizontal sync width |
| &88 | HBSR | horizontal border start : value * 2 + 1 |
| &8C | HDSR | horizontal display start : value * 2 + 5, 7, 11 or 19 for 8, 4, 2, 1 bits a pixel |
| &90 | HDER | horizontal display end : the same offsets |
| &94 | HBER | horizontal border end : value * 2 + 1 |
| &98 | HCSR | horizontal cursor start (bits 13-23) + 6 |
| &9C | HIR | interlace |
| &A0 | VCR | vertical cycle : value + 1 lines |
| &A4 | VSWR | vertical sync width |
| &A8 | VBSR | vertical border start, + 1 |
| &AC | VDSR | vertical display start, + 1 |
| &B0 | VDER | vertical display end, + 1 |
| &B4 | VBER | vertical border end, + 1 |
| &B8 | VCSR | cursor start line |
| &BC | VCER | cursor end line |
| &C0 | Sound frequency | each sample is (bits 0-7) + 2 microseconds (at a 24MHz clock) |
| &E0 | Control | bits 0-1 pixel rate (8, 12, 16, 24MHz), 2-3 bits a pixel (1, 2, 4, 8), 4-5 DMA request point, 6 interlace, 7 composite sync |

In 8 bits a pixel, the palette gives the low bits : red 0-2, green 4-5, blue 8-10. The
pixel's bit 4 is red's bit 3, bits 5-6 green's 2-3, bit 7 blue's 3. Pixels run from the
low bits of a word up.

Sound samples are 8 bit logarithmic : bit 0 the sign, bits 1-4 the step in the chord,
bits 5-7 the chord. Eight channels take turns, one a sample : channel n plays samples n,
n + 8 ... in the stereo position of its register.

RISC OS's start-up programs the palette, the timing for a 640 x 256 mode, and control
&B2 (16MHz pixels, 1 bit a pixel, composite sync), seen at &381159C.

## The keyboard (KART, through IOC)

31,250 baud, 8 bits, no parity, 2 stop bits. (Arculator)

| Byte | | |
| --- | --- | --- |
| &FF | HRST | Reset (both ways) |
| &FE | RAK1 | Reset acknowledge 1 |
| &FD | RAK2 | Reset acknowledge 2 |
| &3F | BACK | Byte acknowledge : send the next |
| &00-&07 | LEDs | bit 0 Caps Lock, 1 Num Lock, 2 Scroll Lock |
| &20 | RQID | Ask for the keyboard's ID : reply &81 |
| &30-&33 | | Acknowledge ; bit 0 enables keys, bit 1 the mouse |
| &C0 + row, &C0 + column | KDDA | A key down |
| &D0 + row, &D0 + column | KUDA | A key up |

Reset : the keyboard sends HRST ; the computer sends RAK1, the keyboard echoes it ; RAK2,
echoed ; then it is running. Mouse movement is two bytes, X and Y (-63 to +63, Y
upwards). The mouse buttons are keys in row 7 : (7,0) left, (7,1) middle, (7,2) right.

The key matrix (row, column), from Arculator :

| Key | | Key | | Key | |
| --- | --- | --- | --- | --- | --- |
| Escape | 0,0 | F1-F12 | 0,1-0,12 | Print | (not listed) |
| Scroll Lock | 0,14 | Break | 0,15 | ` | 1,0 |
| 1-9 | 1,1-1,9 | 0 | 1,10 | - = | 1,11 1,12 |
| £ | (not listed) | Backspace | 1,14 | Insert | 1,15 |
| Home | 2,0 | Page Up | 2,1 | Num Lock | 2,2 |
| keypad / * - | 2,3 2,4 2,5 | Tab | 2,6 | Q W E R T Y U I O P | 2,7-3,0 |
| [ ] \ | 3,1 3,2 3,3 | Delete | 3,4 | Copy (End) | 3,5 |
| Page Down | 3,6 | keypad 7 8 9 | 3,7-3,9 | keypad # | (not listed) |
| Ctrl (left) | 3,11 | A S D F G H J K L | 3,12-4,4 | ; ' | 4,5 4,6 |
| Return | 4,7 | keypad 4 5 6 | 4,8-4,10 | keypad + | 4,11 |
| Shift (left) | 4,12 | Z X C V B N M | 4,14-5,4 | , . / | 5,5 5,6 5,7 |
| Shift (right) | 5,8 | Up | 5,9 | keypad 1 2 3 | 5,10-5,12 |
| Caps Lock | 5,13 | Alt (left) | 5,14 | Space | 5,15 |
| Alt (right) | 6,0 | Ctrl (right) | 6,1 | Left Down Right | 6,2 6,3 6,4 |
| keypad 0 . Enter | 6,5 6,6 6,7 | | | | |

(Arculator's table has no Print, £ or keypad #. £ is 1,13. The others are likely to be 0,13 and 3,10.)

## The CMOS RAM and clock (PCF8583)

On the IOC's C0 (data) and C1 (clock) : I2C, address &A0. 256 bytes ; bytes 1-6 the
time in BCD (hundredths, seconds, minutes, hours, day, month ; the PCF8583's data
sheet has the year's low 2 bits in the day byte) ; the rest RISC OS's settings, with a checksum RISC OS 3 keeps.

## Timing

- The ARM2 at 8MHz : an S cycle 1 clock (125ns), an N cycle 2 (MEMC's DRAM page mode).
  Arculator : RAM S 1, N 2 ; I/O 2 ; the ROM as MEMC's control bits 6-7 say. About 4
  million instructions a second.
- Video : a 640 x 256 mode is 1024 x 312 pixel times at 8MHz : 64us a line, 50Hz. That is
  512 CPU cycles a line.
- The IOC's timers : 2MHz.

## How RISC OS uses the disk drive

From disassembling ADFS, and running it.

- C2 is 1 when the drive that is chosen is ready : it has a disk, and its motor is on.
- IRQ B bit 4 is 1 when the disk was changed. A command that moves the head clears it, if there is a disk. RISC OS moves the head, then looks again. If it is still 1, the drive is empty.
- The keyboard's ID, `&81`, is what it expects.
- With 1M of memory, RISC OS works out how much there is from which addresses are the same. That depends on the page size.

## Not known yet

- Which keys Print and the keypad's `#` are. The pound sign is 1,13.
