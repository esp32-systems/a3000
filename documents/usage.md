# Using it

It is an Acorn Archimedes, with RISC OS. It works from its ROM, a disk's file, or both.

| | | |
| --- | --- | --- |
| A3000 | 1989 | An ARM2 at 8MHz. This is what it is until you choose another |
| A3010 | 1992 | An ARM250 at 12MHz, 1.6M disks, and two joystick ports |
| A3020, A4000 | 1992 | The same without the joysticks, and with a hard disk of their own. To a program these two are the same |

Choose one as "Model" in the menu, then Restart. All of them have 1M, 2M or 4M.

The later ones can have a VGA monitor ("Monitor"), for a steadier and taller desktop. Leave it as a television for games : many set the screen up for that, and go twice as fast with VGA.

## On a PC

```
make -C source/a3000 emulator
build/a3000 -load game.adf
```

It needs a C compiler, CMake and SDL3. `build/a3000 --help` lists the options.

| | |
| --- | --- |
| `<file>` | Start this file, from anywhere on the PC. It can be before or after the options |
| `-start <file>` | Start one that is on the storage |
| `-load <file>` | A disk from the PC, in drive 0, and start it (as with SHIFT held) |
| `-0 <path>` `-1 <path>` | A disk on the storage, in that drive |
| `-hard <path>` | A hard disk on the storage : see below |
| `-model <name>` | `a3000`, `a3010`, `a3020` or `a4000` |
| `-vga` | A later model has a VGA monitor, and not a television |
| `-memory <k>` | `1024`, `2048` or `4096` |
| `-riscos <n>` | `3` for 3.11, `2` for 2.01, which is only for the A3000 |
| `-turbo` | The ARM as fast as it will go |
| `-speed <n>` | Times real speed, 1 to 16. 0 is flat out |
| `-type <text>` | Type it when the desktop is there. `\n` is Return, and `\f` is F12 |
| `-frames <n>` `-screenshot <file>` `-dump <file>` | Run for so long, then save the picture, or the memory |
| `-samples <file>` | Save the sound, instead of playing it |
| `-debug` | Start in the debugger |
| `-storage <dir>` `-headless` `-control [port]` | Where the "SD card" is, no window, and `control.py` |

## Starting a game

Most disks have their game as an icon. Click on the drive, at the left of the icon bar, then double-click the game. If it says that it needs `!System`, open a disk that has `!System` first.

Open the disk's window before you start a game from it. Many want RISC OS to have seen their `!System`, or their icon. Some only put an icon at the right of the icon bar : click on it.

Old games may not like RISC OS 3. Try the A3000 with 2.01, or 1M of memory.

RISC OS uses all three of the mouse's buttons : left chooses, the middle one is always for a menu, and right is "adjust".

## The hard disk

It is for RISC OS 3.11. First make an empty one, already formatted, here of 100 megabytes :

```
python3 source/scripts/harddisk.py disk.hdf 100
```

Put it on the SD card, choose it as "Hard disk" in the menu, then Restart. It is on the icon bar, as drive 4. RISC OS needs no settings changed.

Copy things to it by dragging them from a disk's window to its own. What was written is kept when it has been quiet for a second, so wait for that before turning the power off.

Another emulator's `.hdf` works too, if it has only the disk's sectors.

## Keys

They are where they are on the PC, by position. These are different :

| PC | A3000 |
| --- | --- |
| End | Copy |
| Pause | Break. With Ctrl it is a reset |
| `#`, on a British keyboard | The pound sign |

These are the emulator's own. The A3000's Print and Scroll Lock keys are therefore missing.

| | |
| --- | --- |
| Ctrl-F11 | The menu |
| Scroll Lock | The debugger |
| Ctrl-F12 | Turbo |
| Ctrl-Escape | Restart, as if it was turned off and on |

F12 is RISC OS's own : it gives a `*` to type a command at, and Return by itself goes back to the desktop.

A gamepad is keys, and the menu has which. On the A3010 it is a joystick instead, and a second gamepad is the other one. Games written before 1992 don't know of those, so choose keys for them.

## The debugger

| | |
| --- | --- |
| Scroll Lock | Stop, and run again |
| F5, Escape | Run |
| F7, F8 | One instruction, or over a call |
| F9 | A breakpoint at the top line, or none |
| F2 | Back to where it is |
| F1 | Restart |
| 0-9, A-F | The code's address. With Shift, the memory's |
| Up, Down | The memory, a screenful back or on |
| Tab, held | The picture |

## The menu

- **Model**, **Monitor**, **RISC OS** and **Memory** change when you choose Restart, and what was in the memory is lost.
- **RESET button** is the one at the back of the keyboard.
- **ARM** : "Turbo" gives the ARM all the time that there is. The clock, sound and picture stay as they were.

What you choose is kept, with the disks, in `a3000.cfg`. RISC OS keeps its own settings in `a3000.cmos3` (or `2`). The later models' are in `a3000.cmos4`. Delete that and it sets itself up again. On the board they are in `/software/acorn-archimedes`.

## Disks

A disk's file is changed when the A3000 changes the disk, about a second after it stops turning. If the file can't be written to, the disk is protected.

| | |
| --- | --- |
| 800K | ADFS's D and E, which nearly all are |
| 1.6M | ADFS's F, on the later models only |
| 640K | ADFS's L |
| 720K, and others with 512 byte sectors | A PC's or an Atari ST's, which RISC OS 3 reads. 1.44M ones are for the later models |

A new one is a file of 819200 zeros, or 1638400 for 1.6M. RISC OS formats it.

## Controlling it from the PC

`source/scripts/control.py` controls the emulator from a PC while it runs : the board, over its USB-C cable, or with `-r` the PC version, if that was started with `-control`. In the Windows and Linux downloads it is beside the emulator, as `control.py`, and needs Python 3. It copies files, starts programs, presses keys, takes pictures, reads and changes memory, and measures the speed. [control.md](control.md) has all its commands, as `-h` does.

```
control.py shot   save the display, as shot.png
```

## The launcher

On a board with the launcher, which keeps several systems in its flash, **Shift-Pause goes to the launcher's menu**, and so does Ctrl-Alt-AltGr with Shift. The machine is stopped at once, as when the board is reset. Without the launcher it does nothing.
