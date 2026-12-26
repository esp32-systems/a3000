# What it doesn't do

## What it hasn't got

- Any expansion card but the hard disk's.
- A hard disk in RISC OS 2, which knows only of an older kind. It is there in 3.11.
- The serial port, the printer and Econet.
- The later models' other monitors : it is a television or a VGA one.
- A hard disk in the A3010 that is its own : it uses the A3000's card.
- A coprocessor. The A3000 has none either, but floating point can be added to some others. RISC OS does it in software.
- 1.6M disks in the A3000, which couldn't read them either. The others can.
- Disks with sectors that aren't as usual, so copy protection. An `.adf` hasn't got it in any case.

## What differs

- **The ARM's time** is counted by what each instruction does : how many sequential and other cycles. It isn't exact. The DMA for the picture and the sound takes its time from it, but all at once at the start of each line.
- Changes to the palette in the middle of a line are seen from the next line. In the middle of a screen they are right.
- Everything on a disk is where it should be on the track, but the whole track is remade from the sectors, so the gaps are only like a real one's.
- The hard disk's card isn't any one that was made. It has its own ROM, and is quicker than a real one : a sector takes no time to find.
- The disk drives make no noise.
- The ARM250 is an ARM2 with half as many cycles again. It has no more instructions than that but SWP.
- An A3020 and an A4000 say the same to RISC OS, as they did.

## On the board

It keeps to full speed. Star Fighter 3000 is the most that it was given : up to 93% of a core, and then it draws 46 of the 50 frames. The later models' processor is half as fast again : SWIV on an A3010 needs all of the core, and only just keeps up.

"Drive empty" was seen once, after a disk was changed and the A3000 was reset. It didn't happen again in about a hundred tries.
