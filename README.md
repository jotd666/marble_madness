# Marble Madness (Atari Games 1984) - Amiga AGA port

Port of the arcade game to the Amiga 1200/4000 & CD32 (AGA, 68020+), running
the **original 68010 program ROM** (Atari System 1 BIOS + cartridge, rev 6,
patched, like Marble Madness II, Gauntlet and Road Blasters), with an Amiga
layer for video, mice and sound.

Status: complete game, no sound yet. Tested in the test bench
(`tools/harness/amigasim`), **not yet on WinUAE or a real Amiga**.

## Files needed in `data/`

The original ROMs (MAME sets `marble` and `atarisy1`), unchanged:

    136032.205.l13  136032.206.l12  136032.104.f5          (BIOS, text)
    136033.623  136033.624  136033.625  136033.626
    136033.627  136033.628  136033.229  136033.630         (program)
    136033.107  136033.108                                 (slapstic ROMs)
    136033.137 ... 136033.146  136033.149  136033.151
    136033.153                                             (graphics)

plus `palettes_6.bin` (generated, in the repository) and the program. High
scores & settings: `highscores`, saved in attract mode when they have
changed and when quitting (not saved if a cheat or the start race option
was used).

## Slaves

- `MarbleMadness.slave`: 2MB chip + 1MB fast
- `MarbleMadness_dev.slave`: the same with 2MB fast
- `MarbleMadness_cd32.slave`: chip memory only, below $1E0000 (CD32load), with
  the CD audio routines (same header as Marble Madness II)

## Controls

- mouse (port 0): player 1, second mouse (port 1): player 2
- left button: insert coin, right button: start (which mouse: 1 or 2
  players), when no race is played & on the "continue" screen
- high score initials: roll the mouse, both buttons select
- keyboard: 5/6: coins, 1/2: start, P: pause, F10: quit
- development build only (RELEASE not defined): F1: next race, F2: 60
  seconds, F9: crash (restarts with WHDLoad)

## Options

- CUSTOM2: bit 0: 25 Hz rendering, bit 1: 50 Hz game logic (default: 60 Hz),
  bit 2: swap mouse ports
- CUSTOM3: start race (0: practice... 5: ultimate)
- CUSTOM4: mouse speed (0: 100%, 1: 50%, 2: 150%, 3: 200%, 4: 300%)

## Build

    cd src
    make -f ../makefile.am [RELEASE_BUILD=1]

Number of colours: 32, 64 (default) or 128 (5, 6 or 7 bitplanes):

    make -f ../makefile.am palettes NB_PLANES=7

and build again (`data/palettes_7.bin` is then the file needed). 64 colours:
exact colours in 5 screens out of 7, small differences in the beginner &
intermediate races. 128: all exact. 32: visible differences.

## To do

- sound effects & music. The hooks: `play_sound` in `src/amiga/amiga.68k`
  (receives the arcade sound commands), `music_commands` for the CD tracks

See `technical.md` for the details.
