# Third-party notices

## Hardware documentation

hgmemu's code is its own; what it knows about the hardware comes from:

- **CPU**: NEC's µPD78C10A/78C11A/78C12A data sheet (the instruction table: opcodes, states,
  skip conditions) and the 87AD series µPD78C18 user's manual (registers, flags, timers,
  timer/event counter, interrupts, instruction descriptions).
- **LCD**: Epson's SED152A series data sheet (commands, display RAM, the read latch).
- **Game names and dumps**: MAME's `gmaster.xml` software list (CC0) for the cartridges'
  names, sizes and CRCs.
- **The rest**: the console's own ROM and cartridges, read with the disassembler in
  `tools/`; see `docs/hardware.md`. No other emulator's code was read.

## Code from Casiolator

The frontend (window, sound, input, settings, zip and PNG support, the small font) comes
from Casiolator, the same author's Casio emulator, under the same MIT licence.

## SDL2

The window frontend links SDL2 (zlib licence), distributed beside the executable as
`SDL2.dll` with its licence.
