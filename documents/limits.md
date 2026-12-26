# What it doesn't do

## What it hasn't got

- **A hard disk**, or any expansion card.
- The serial port, the printer and Econet.
- A coprocessor. The A3000 has none either, but floating point can be added to some others. RISC OS does it in software.
- 1.6M disks, which the A3000 can't read either.
- Disks with sectors that aren't as usual, so copy protection. An `.adf` hasn't got it in any case.

## What differs

- **The ARM's time** is counted by what each instruction does : how many sequential and other cycles. It isn't exact. DMA for the picture and sound doesn't slow it, but on a real one it does.
- Changes to the palette in the middle of a line are seen from the next line. In the middle of a screen they are right.
- Everything on a disk is where it should be on the track, but the whole track is remade from the sectors, so the gaps are only like a real one's.
- The disk drive makes no noise.
- The memory is 1M or 4M. 2M was sold too.

## On the board

It keeps to full speed. Star Fighter 3000 is the most that it was given : up to 93% of a core, and then it draws 46 of the 50 frames.

"Drive empty" was seen once, after a disk was changed and the A3000 was reset. It didn't happen again in about a hundred tries.
