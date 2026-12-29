# hgmemu

An emulator for the **Hartung Game Master** (1990), the German handheld that took on the
Game Boy: a NEC µPD78C11 at 12 MHz, a 61 x 64 dot LCD on two Epson SED1520 controllers,
a one-voice beeper and 18 cartridges. Open it, drop a cartridge on the window, play.

Written from scratch from the chips' data sheets and the console's own code; how the
machine works, as far as we know it, is in [docs/hardware.md](docs/hardware.md).

Status: all 18 known cartridges start and play, with sound (each one tried again in
December 2026). None has been played through to its end yet: see [TODO.md](TODO.md).

hgmemu does not come with any game or BIOS: bring your own dumps.

The Game Master needs the 4 KB ROM inside its CPU, `d78c11agf_e19.u1` (also inside MAME's
`gmaster.zip`). hgmemu looks for it beside the executable and beside the game; otherwise
the first game you open asks for it once.

## Use

On Windows, get the zip from the [releases](https://github.com/vs-sr-dev/hgmemu/releases/latest)
and unpack it anywhere; elsewhere, [build it](#build). Start `hgmemu.exe`. Drop a cartridge image on the window, or click to look for one
(Ctrl+O does the same at any time). A plain `.bin` or a `.zip` with the game in it are both
fine, No-Intro and MAME sets as they come.

From a terminal: `hgmemu game.zip`. `hgmemu --help` lists the options.

### Controls

| Game Master | Keyboard | Controller |
|-|-|-|
| directions | arrows | d-pad, left stick |
| A | Z | A (south) |
| B | X | B (east) |
| START | Enter | Start |
| SELECT | Right Shift, Backspace | Back / Select |

SELECT turns the sound on and off in most games. *Hyper Space* starts silent: press it
once the game has begun.

### Keys

| Key | |
|-|-|
| Ctrl+O | open a cartridge (or drop it on the window) |
| P, Pause | pause |
| F5 | reset |
| F11, Alt+Enter | full screen (Esc leaves it) |
| F12 | screenshot, in `screenshots/` |
| Ctrl+Plus, Ctrl+Minus | window size |
| Esc | quit |

`hgmemu.ini`, next to the executable, keeps the last folder, the BIOS's place, the window
size and the volume.

## Build

C99 and SDL2. On Windows with MSYS2 (mingw64: gcc, cmake, ninja, SDL2):

```
cmake -S . -B build -G Ninja
ninja -C build
```

Without SDL2 the build is headless only (`--headless --frames N --screenshot f.png`).

## Development

- `--headless --frames N` with `--screenshot f.png`, `--wav f.wav`, `--press "T:button,..."`
  (scripted presses) and `--trace f.txt` (every instruction executed, with the registers)
- `tools/dis7810.py`: µPD78C11 disassembler that follows the code from the BIOS's vectors
  and a cartridge's entry point (Python 3, no extra packages)
- `docs/hardware.md`: memory map, ports, screen, sound, interrupts, the BIOS and the
  cartridges

## Licence

MIT (see `LICENSE`). Credits for the hardware knowledge this builds on are in
`THIRD_PARTY_NOTICES.md`.
