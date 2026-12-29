# The ROMs

They aren't included, as they are copyright.

**Put them in `/systems/roms/acorn-archimedes` on the SD card.** On a PC that is `roms/acorn-archimedes`, in the directory that the program is in, or `build/roms/acorn-archimedes` if you built it yourself.

| File | Size | | SHA-256 of the one that was tried |
| --- | --- | --- | --- |
| `riscos311.rom` | 2M | RISC OS 3.11 | `e916a0b84a2c8d96d43731ec9a02c9dff31312c95bca725b2b60e7eb3bfe7384` |
| `riscos201.rom` | 512K | RISC OS 2.01. You don't need it, but some old games do | `6af241d1d06c317f9796616b9d77a7cd5e77ee0d9c87dd468d4545d9f570f6d2` |

The later models use the same 3.11, and nothing else.

They can be read from the chips of a real A3000. RISC OS 5, which is free, is for newer computers and won't run.

The A3000 has four ROM chips, each with one byte of every word. If yours are four files, they have to be put together : a byte from each in turn, four times over.
