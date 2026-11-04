# The Hartung Game Master, as the software sees it

Everything here was worked out from the CPU's data sheet and user's manual, the LCD
controller's data sheet, and the code itself: the 4 KB ROM inside the CPU and the 18
known cartridges. Where something is inferred rather than read off the code, it says so.

## Parts

| | |
|-|-|
| CPU | NEC µPD78C11 (87AD series, a CMOS µPD7810 with 4 KB mask ROM and 256 bytes of RAM) |
| Clock | 12 MHz crystal: 1 state = 3 clocks, 4 million states per second |
| RAM | 256 bytes in the CPU (FF00h-FFFFh) and 2 KB outside (4000h-47FFh) |
| Screen | 61 x 64 dots, two Epson SED1520 controllers, one per half |
| Sound | one square wave, from the CPU's timer output TO |
| Controls | 4 directions, A, B, SELECT, START |

The 12 MHz is confirmed twice: the games set the timer/event counter to 50000 counts of
clock/12 for a round 50 ms tick, and the notes in the music tables land on the equal-tempered
scale (A = 440 Hz) at 12 MHz, off only by the rounding of the 8-bit timer values (16 cents on
average over Bubble Boy's songs).

## Memory

| Address | What |
|-|-|
| 0000h-0FFFh | the CPU's ROM (`d78c11agf_e19.u1`) |
| 4000h-7FFFh | one of three devices, chosen by port C (below) |
| 8000h-FEFFh | the cartridge; 8 KB and 16 KB ones repeat |
| FF00h-FFFFh | the CPU's RAM (MM = 0Fh: external memory plus RAE) |

Port C bits 0-2 select what answers at 4000h-7FFFh:

| PC | Device | Addresses |
|-|-|-|
| bit 0 | the 2 KB RAM | 4000h-47FFh |
| bit 1 | SED1520 #1, top half (lines 0-31) | A0 = address bit 0: 4000h command/status, 4001h data |
| bit 2 | SED1520 #2, bottom half (lines 32-63) | same |

PC = 06h writes to both controllers at once (the BIOS sends the start-up commands that way);
PC = 00h deselects everything. Games switch PC around constantly, for instance reading a
byte from the RAM with PC = 01h and writing it to the LCD with PC = 02h in the same loop.

## The screen

Each SED1520 holds 4 pages x 80 columns of display RAM; a byte is 8 vertical dots, bit 0 on
top. Only columns 0-60 are wired (the chip has 61 segment outputs), so the screen is 61 dots
wide; the BIOS and the games clear and copy exactly 61 columns (C = 3Ch with a
decrement-until-borrow loop). Bubble Boy's "save the screen" routine copies pages 1-7, which
places the second controller's four pages under the first one's.

The BIOS sets both controllers up with E2h (reset), AFh (display on), A4h (static drive
off), A0h (column n on segment n), A9h (1/32 duty), then clears them.

Reading display data goes through the controller's output latch, so each read returns the
previous access: code sets the address, reads once to discard, then reads for real. The
BIOS's read routine does exactly that.

## Controls

Port A, all inputs (MA = FFh), active low:

| Bit | 7 | 6 | 5 | 4 | 3 | 2 | 1 | 0 |
|-|-|-|-|-|-|-|-|-|
| | START | SELECT | A | B | UP | DOWN | LEFT | RIGHT |

Settled by playing Kung Fu, whose instructions screen says what each control does (up
jumps, down kneels, A kicks, B punches). The code agrees: Tennis moves its player with
bits 3/2 on one coordinate and 1/0 on the other, the latter held to 03h-1Ah or 22h-35h,
one half of a court seen side on. Bit 7 starts Tennis and Bubble Boy from their title
screens; bit 6 toggles the sound in Tennis (it flips port C bit 4 between TO and plain
output).

A first guess read Tennis's court as vertical and swapped the axes: the bounds alone say
which coordinate stays in one half, not which way the court lies.

## Sound

The speaker hangs off PC4/TO. Games put PC4 in control mode (MCC = 10h) to let the timer
drive it, and back to port mode to silence it. A note is played with the two 8-bit timers:

    TMM = F4h          stop both, timer F/F reset
    TM1 = length, TM0 = pitch
    TMM = 64h          TIMER0 at clock/384 toggling the timer F/F (the TO pin);
                       TIMER1 counting TIMER0's matches, INTT1 when the note is over

so the pitch is 12 MHz / 384 / (2 x TM0) = 15625 / TM0 Hz. The INTT1 handler fetches the
next (TM1, TM0, flag) triple of the song.

## Interrupts

The BIOS's vectors jump into the CPU's RAM, where each game installs a `JMP`:

| Vector | Source | Goes to |
|-|-|-|
| 0008h | INTT0/INTT1 (timers) | FF2Ah |
| 0018h | INTE0/INTE1 (timer/event counter) | FF2Dh |
| 0060h | SOFTI | FF30h |
| others | NMI, INT1/INT2, INTEIN/INTAD, serial | the reset code |

All 18 games use the timer vector for the music and the event counter (ETMM = 0Ch: clock/12,
cleared on a match with ETM1) as a periodic tick, e.g. every 1 ms in Tennis.

## The BIOS

At reset it masks every interrupt, sets the port modes (MA = FFh, MB = 02h, MCC = F0h,
MC = 00h, MM = 0Fh), points the stack at FFFFh and looks at the cartridge's first byte:

- AAh: set up and clear both LCD controllers, clear the 2 KB RAM, jump to 8001h
- 55h: a second start-up that writes to 1000h-1007h and fills 6000h-...  and 6800h-...
  while polling PB1, then jumps to 8001h: other hardware (a development or test board?),
  not used by any known cartridge
- anything else: wait

It also offers routines through the CALT table (one-byte calls), mostly for the LCD:

| CALT | Routine | Does |
|-|-|-|
| 80h | 01C0h | set the LCD address from D/E, dummy read, read a byte into A |
| 82h | 01C8h | read a byte into A |
| 84h | 01CDh | set the LCD address from D/E, write A |
| 86h | 01D1h | write A |
| 88h | 01D6h | set the LCD address: D bits 0-1 page, bit 2 the lower controller; E column |
| 8Ah | 01F0h | PC = 00h: deselect everything |
| 8Ch | 01F4h | both controllers: read-modify-write on |
| 8Eh | 01FEh | both controllers: read-modify-write off |
| 90h | 0208h | clear the screen |
| 92h-BAh | 024Fh-06B6h | more (not yet looked at) |

12 games use them (CALT 80h-90h); Continental Galaxy, Falling Block, Hyper Space, Space
Castle, Soccer and Tennis drive the LCD themselves.

## The cartridges

| Game | Size | Used | Start | Notes |
|-|-|-|-|-|
| Bubble Boy | 16 KB | 75% | common | |
| Car Racing | 32 KB | 85% | common | title screen says Super F-1 |
| Continental Galaxy | 16 KB | 56% | own | |
| Dungeon Adventure | 32 KB | 63% | common | |
| Falling Block | 8 KB | 100% | own | |
| Finite Zone | 16 KB | 71% | common | |
| Go Bang | 16 KB | 76% | common, shorter | |
| Hyper Space | 32 KB | 62% | own | no event counter tick |
| Kung Fu | 32 KB | 50% | common | |
| Move It | 32 KB | 59% | common | Bon Treasure, 1992 |
| Pin Ball | 32 KB | 99% | common | |
| Space Castle | 16 KB | 62% | own | |
| Soccer | 32 KB | 82% | common | |
| Space Invader | 32 KB | 65% | common | Bon Treasure, 1992 |
| Space Warrior | 32 KB | 55% | common | |
| Tank War | 32 KB | 58% | common | after four MVI A |
| Tennis | 32 KB | 60% | common | |
| Urban Champion | 32 KB | 88% | common | |

A cartridge is a plain ROM at 8000h: byte 0 is AAh, code starts at 8001h. There is no
header, title, checksum or bank switching. "Common" is the start-up 14 games share,
`LXI SP,FFFFh / MVI V,FFh / EXA / MVI V,FFh` followed by a string of CALLs (Go Bang leaves
out the EXA part). All 18 install their interrupt handlers and play their music the same
way, Bon Treasure's 1992 games included, which points at a library or development kit that
came with the hardware rather than at one developer. Text is
stored as `$`-terminated strings ("LEVEL$READY$GAME$"), and Bubble Boy and Urban Champion
share their menu words.

Tank War starts with `MVI A,14h` four times: on the µPD7810 a run of MVI A is "stacked",
only the first one executes, the others take time doing nothing.
