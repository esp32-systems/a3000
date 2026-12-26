# The machine : `components/archimedes`

`arc_module.h` has everything that is used from outside it. Each file's start says how its part works.

| | |
| --- | --- |
| `arc_machine.c` | What isn't plain memory, resets, and running a frame |
| `arc_run.c` | Frames at the right speed, turbo's share, and pausing |
| `arc_memc.c` | MEMC : the memory map, and the DMA's addresses |
| `arc_ioc.c`, `arc_io.c` | IOC : interrupts and timers. Then what it selects, and the latches |
| `arc_vidc.c`, `arc_video.c` | VIDC's registers, and what each line fetches. Then drawing it, which on the board is on core 1 |
| `arc_sound.c` | VIDC's sound |
| `arc_keyboard.c` | The keyboard's serial line, the mouse, gamepads and typing by itself |
| `arc_cmos.c` | The clock, and RISC OS's settings |
| `arc_disk.c` | The disks' files, and what is wired to the WD1772 |
| `arc_upc.c` | The later models' 82C711 : its floppy disk controller works on the same tracks |
| `arc_ide.c` | The hard disk : the A3000's card, or the A3020's and A4000's own |

**Time** is the A3000's ARM's cycles, at 8MHz, on every model. The ARM250 is given half as many again. `ARCNow()` is right in the middle of a piece as well. Each line is run in pieces, which end when something has to happen.

**The map** : `cpuarmMap[]` has where each 4K is, and who can read or write it. MEMC's entries make it. What isn't in it comes to `arc_machine.c`.

**The picture** : a line that is the same as last time isn't drawn. On the board, `DSPRowOutput()` clears what is outside its width in the first and last 128 bytes, so it is given whole ones, with the border already in them.

**The year** : the clock only counts four, so RISC OS keeps the year in its settings, where `arc_cmos.c` puts the right one.
