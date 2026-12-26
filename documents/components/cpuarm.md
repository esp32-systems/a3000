# The ARM : `components/cpuarm`

An ARM2, or an ARM2aS (with SWP) if `CPUARM_SWP` is 1. `cpuarm_execute.h` is included once, by `arc_machine.c`, after it has said what to do for memory that isn't plain.

**How it works** : bits 20 to 27 and 4 to 7 of an instruction say what kind it is, and are an index to a table of 4096 labels. Each kind has its own code for each kind of operand, made by macros. An instruction with a condition goes by a table of 16 first.

- The program counter is a pointer to the page it is in. It is only looked up again when it leaves the page, or the map changes.
- The flags are kept as the last result, and only made when they are asked for.
- On the board the code (47K) and the table (16K) are in the chip's own RAM, and **there is little room for more**. Putting the fetch at the end of each instruction, instead of a jump to one, didn't fit.

This was 1.18 times as fast as the first version, which had a `switch`, on the board.

`debugger` is the one that Scroll Lock opens.
