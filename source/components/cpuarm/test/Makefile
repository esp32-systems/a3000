# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      Makefile
#       Purpose :   Check the ARM core : assemble tests.s (GNU as, ARMv2a), and run it on
#                   the core with harness.c, on the PC.
#       Date :      15th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************
#
#       make            assemble, build and run the checks : twice, as the ARM2 (the A3000's,
#                       SWP undefined) and as an ARM2aS (CPUARM_SWP 1, SWP works)
#       make trace      the ARM2's run, showing every instruction run
#       make clean      remove the build directory
#
BUILD   = build
AS      = arm-none-eabi-as
OBJCOPY = arm-none-eabi-objcopy
CC      = gcc
CFLAGS  = -O2 -DRUNTIME -Wall -Wextra -Wno-unused-function -I../include -I../../../shared/systems/common/include

.PHONY: all test trace clean

SOURCES = harness.c ../src/cpuarm_state.c ../src/cpuarm_disassemble.c
DEPENDS = $(SOURCES) ../include/cpuarm_execute.h ../include/cpuarm.h

all: $(BUILD)/harness $(BUILD)/tests.bin $(BUILD)/harness-swp $(BUILD)/tests-swp.bin
	@echo "---- ARM2 (the A3000's)"
	$(BUILD)/harness $(BUILD)/tests.bin
	$(BUILD)/harness $(BUILD)/tests.bin 1000
	@echo "---- ARM2aS (with SWP)"
	$(BUILD)/harness-swp $(BUILD)/tests-swp.bin

test: all

trace: $(BUILD)/harness $(BUILD)/tests.bin
	$(BUILD)/harness $(BUILD)/tests.bin -t

$(BUILD)/harness: $(DEPENDS)
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -o $@ $(SOURCES)

$(BUILD)/harness-swp: $(DEPENDS)
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -DCPUARM_SWP=1 -o $@ $(SOURCES)

$(BUILD)/tests.bin: tests.s
	mkdir -p $(BUILD)
	$(AS) -march=armv2a --defsym ARM2=1 -o $(BUILD)/tests.o tests.s
	$(OBJCOPY) -O binary $(BUILD)/tests.o $@

$(BUILD)/tests-swp.bin: tests.s
	mkdir -p $(BUILD)
	$(AS) -march=armv2a -o $(BUILD)/tests-swp.o tests.s
	$(OBJCOPY) -O binary $(BUILD)/tests-swp.o $@

clean:
	rm -rf $(BUILD)
