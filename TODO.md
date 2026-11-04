# TODO

## Done

- µPD78C11 core from NEC's tables: every documented instruction, skips, stacked MVI A /
  MVI L / LXI H, both 8-bit timers and the timer F/F, the timer/event counter (interval
  modes, CO0/CO1 outputs), the interrupt controller with shared vectors
- SED1520 controllers: commands, read latch, read-modify-write, start line, ADC
- the board: port C device select, 2 KB RAM, cartridge mirroring, buttons on port A,
  sound from TO
- frontend from Casiolator: window, drag and drop, controllers, BIOS lookup, screenshots,
  headless runs with scripted presses, WAV and instruction traces
- docs/hardware.md

## Next

- Settle which of port A bits 4 and 5 is A and which is B (play Kung Fu: A kicks, B punches)
- Play every game through and note anything odd
- LCD response: the real screen is slow; blend frames (an option) if games flicker
- The screen's look: dot gaps, colours from photos of a real unit
- The rest of the BIOS's CALT routines (92h-BAh)
- Pause/resume of the sound with the window (no clicks)
- Tests: the instruction examples from chapter 14 of the 87AD manual as a self-check
- Release: Windows zip with SDL2.dll, Linux build, GitHub repository

## Not emulated (no game uses them)

- serial interface, A/D converter, zero-cross detector, NMI, INT1/INT2
- the BIOS's second start-up (cartridge byte 55h): other hardware at 1000h, 6000h, 6800h
