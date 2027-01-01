# Changes, newest first

## 1st January 2027 : version 1.8

- **Ctrl-F11 opens the menu**, and closes it. It was Print Screen, which Windows and Linux use for a picture of the screen. Print Screen is now an ordinary key.
- **The Windows and Linux downloads have `control.py`**, which works the emulator from a script or the command line. It needs Python 3. `control.md` has its commands.
- `install.md` explains the launcher, which keeps several emulators on the board.

## 1st January 2027 : version 1.7

- **On the SD card, everything but the ROMs is in `/software/acorn-archimedes`**, which was `/acorn-archimedes`. Move yours, or it won't find them. That is the games, the disks, and the settings. The ROMs stay in `/systems/roms/acorn-archimedes`.
- **On the PC, a file is started by its name by itself**, as the last thing on the line. `-start` is for one on the storage. `usage.md` has them.
- The parts that the emulators have in common are in one place, https://github.com/esp32-systems/components, as `source/shared`. Nothing is different to use. A `git clone` needs `--recurse-submodules`, or the first `make` fetches it.

## 29th December 2026 : version 1.6

- **On the SD card, the ROMs go in `/systems/roms/acorn-archimedes`**, which were in `/acorn-archimedes/system`. Move yours, or it won't find them.
- **Elite runs.** It writes over an instruction that the ARM has already fetched, to stop copies. The next two are now run as they were when they were fetched.
- **A quick tap of Scroll Lock always stops it for the debugger**, and quick taps of the debugger's own keys work too. One that was let go before the debugger looked was missed.
- **The menu's lists start in `/acorn-archimedes`**, if it is there and nothing has been chosen yet, and not at the top of the card.
- **The lists of files show everything.** What can't be used here is grey, after the rest.
- The menu has no "Start the disk", as it couldn't be relied on. `usage.md` says how to start one.

## 28th December 2026 : version 1.5

- **On the SD card, everything is in `/acorn-archimedes`** : the ROMs in `/acorn-archimedes/system`, which were in `/roms`. It was `/a3000` for the rest. Move yours, or it won't find them.

## 28th December 2026 : version 1.4

- **Shift-Pause goes to the launcher's menu**, and so does Ctrl-Alt-AltGr with Shift, on a board that has the launcher.
- **`control.py` is the same in every one of these emulators.** What is only for this one is in `machine.py`, beside it. All the commands are in `documents/control.md`. Some have changed : `run` takes its frames in decimal. It can `try` a file from the PC, and `shot` takes PNG or PPM.
- **The debugger's keys are the same in every one of these emulators.** Up and Down move its memory, and Escape runs it. F6 and the Windows key do nothing now : Scroll Lock stops it. They are all in `documents/usage.md`.
- **The debugger's names are green and its values cyan**, in columns.

## 26th December 2026 : version 1.3

- **The A3010, A3020 and A4000** : "Model" in the menu, `-model`, or `reset a3010` in `control.py`. They have an ARM250, 1.6M disks, and can have a VGA monitor ("Monitor", or `-vga`). The A3010 has joysticks, and the other two a hard disk of their own. They need no other ROM.
- 2M of memory.
- If its very first start was with a disk (`-load`, or "Start the disk"), its settings were lost, and it stopped at "Supervisor". They are kept now. If you have that, delete `a3000.cmos3`.

## 26th December 2026 : version 1.2

- **A hard disk**, for RISC OS 3.11 : "Hard disk" in the menu, `-hard`, or drive 4 in `control.py`. `source/scripts/harddisk.py` makes an empty one, of 4 to 500 megabytes.
- If it was restarted during its very first start, it could lose its settings for good, and then have no desktop. It makes them again now.
- The sound's DMA takes the ARM's time, as the picture's did already.

## 26th December 2026 : version 1.1

- **The board's green LED flashes while something loads.**
- **In a list of files, a letter goes to the first name that starts with it**, and again to the next.
- **The debugger's disassembly is in lower case**, but for its hex numbers.

## 26th December 2026 : version 1.0

- **Version 1.0 is released.**

## 26th December 2026

- **The first version** : RISC OS 3.11 and 2.01, disks, sound, the mouse and gamepads, on the PC and the board.
