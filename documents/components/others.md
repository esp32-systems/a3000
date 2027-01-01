# The rest

- What all the emulators share (the display, USB, storage, network and so on) is a submodule, `source/shared`, from https://github.com/esp32-systems/components. Clone with `--recurse-submodules`, or the build fetches it. A part in `source/components` is used before one that is there.
- `wd1772` : the disk controller, from `dragon-beta`'s WD1793. It works on whole tracks, a byte at a time.
- `display`, `keyboard`, `hid`, `usb`, `storage`, `sound`, `network`, `roms` and `common` : from `dragon-beta`. `source/runtime` is what stands in for the board on the PC, with SDL3.
- `source/a3000/main.c` has the options and the main loop, `input.c` the special keys and gamepads, `menu.c` the menu, and `settings.c` what is kept.
- `control` answers `scripts/control.py`, by USB or by TCP.
- The board has 256K of its RAM as the second cache (`source/environment/board/sdkconfig.defaults`), which made it about 6% faster. After changing that file, delete `sdkconfig.p4`.
- A new library part goes in both `source/components/CMakeLists.txt` and `source/runtime/CMakeLists.txt`.
