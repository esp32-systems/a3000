# What was tried

On the PC, 25th and 26th December 2026, unless it says otherwise. Nobody has listened to it.

## The ARM

| | |
| --- | --- |
| Its own checks, assembled by GNU as | 165 of 165, and 168 of 168 with SWP |
| 24 million random instructions, against the slower one that it replaced | All the same : registers, flags, memory and cycles |

## RISC OS

| | |
| --- | --- |
| 3.11 and 2.01 | Both start, to their desktops |
| The mouse | Moves and clicks. The icon bar's Apps opens |
| The time | Right in both, with the year |
| BASIC | Runs, and saves a program to a disk |
| Formatting | A blank file becomes an E format disk, and is read again |
| The hard disk | Of 4, 20, 100, 270 and 500M : mounted, written to, and `*CheckMap` says "Map good", also after a restart. A whole disk was copied to one : all 1255 of its sectors that aren't blank are the same |
| A restart during the very first start, 1 to 8 seconds in | It has its usual settings, and its desktop |
| 1M | Starts |
| The sound | BASIC's `SOUND` : three notes an octave apart are measured at 258.4, 517.2 and 1034.4Hz |

## The later models

| | |
| --- | --- |
| The A3010, A3020 and A4000 | Start RISC OS 3.11 |
| Its picture | As a television has it, and as VGA |
| Disks | A blank file was formatted as 1.6M, a directory and a 512K file were put on it, and they were there after a restart. `*CheckMap` says "Map good". 800K ones are read, and a PC's of 1.44M |
| The hard disk | On the A3020 : mounted and written to, and its map is good |
| The A3010's joystick | BASIC reads each direction and fire. No program that uses it was found |
| 40 disks, on an A3010 beside an A3000 | What ran on one ran on the other : 14 games. The rest weren't started by the script |

A second gamepad wasn't tried.

## Games

131 disks from a collection were started, and a picture of each was looked at. Most show their title or are playing. The rest mostly need a second disk, or `!System` from another. These are some that work :

Star Fighter 3000, Lemmings, Pacmania, Conqueror, Zool, Populous, Cannon Fodder, SWIV and Repton 3.

## On the board

At full speed, 50 frames a second.

| | Core 0 |
| --- | --- |
| The desktop | 50% |
| Pacmania | 47% to 85% |
| Star Fighter 3000 | 51% to 93%. It draws 46 frames or more |
| Star Fighter 3000, flat out | 1.42 times real speed |
| A3010, the desktop | 53% |
| A3010, a 1.6M disk being used | 66% |
| A3010, SWIV | All of it. It draws 47 to 49 frames, and is 0.99 to 1.00 times real speed |
| A3010 with VGA, the desktop | 74%, and it has 57 frames a second |
