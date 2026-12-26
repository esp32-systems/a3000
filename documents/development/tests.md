# The tests

| | Against | |
| --- | --- | --- |
| `make -C source/components/cpuarm/test` | What the ARM's manual says, as `tests.s` has it | Each kind of instruction. It needs `arm-none-eabi-as`. GitHub runs it |

These need the ROMs, so they are only run here. Each ends by itself, and leaves a picture to look at :

```
build/a3000 -headless -speed 0 -frames 1500 -type '\ftime\n' -screenshot 1.ppm
build/a3000 -headless -speed 0 -frames 2500 -0 /pacmania.adf -type '\frun adfs::0.$.!PacMania\n' -screenshot 2.ppm
```

The first should have the right date.
