# Sources

| Source | |
| --- | --- |
| MAME's `aa310.cpp`, `acorn_memc.cpp`, `acorn_ioc.cpp`, `acorn_vidc.cpp` | What the chips do. None of it is used |
| Acorn's *A3010, A3020 and A4000 Technical Reference Manual*, from [archive.org](https://archive.org/details/acorn-a-3020-technical-reference-manual) | The later models |
| Arculator | The same, and the keys' numbers. None of it is used |
| RISC OS 2.01 and 3.11, disassembled | How it knows that there is a disk, and that it was changed |

`hardware.md` has what they said.

## Code from the owner's other projects

| | From | |
| --- | --- | --- |
| `environment`, `runtime`, `scripts`, `control`, `roms`, `display`, `usb`, `hid`, `keyboard`, `sound`, `storage`, `network`, `common`, the menu, settings and turbo | `dragon-beta`, v1.0 | Names changed, and the commands are the A3000's |
| `wd1772` | `dragon-beta`'s `wd1793` | The WD1772's stepping rates |
| `cpuarm` | The earlier attempt | How it finds each instruction's code is new |

`archimedes` is new, but for `arc_run.c`, which is from `dragon-beta`.

## Code by others

| | |
| --- | --- |
| `display/src/lt8912b.c`, `esp_lcd_lt8912b.h` | Espressif's HDMI bridge driver, Apache 2.0 |
| `storage/src/usbkey.c` | By Veselin Sladkov and the owner. It has no licence notice |
| TinyUSB, ESP-IDF, esp_codec_dev | Downloaded when building |

**The licence is MIT** (`LICENSE`), with the parts by others in `NOTICE`.
