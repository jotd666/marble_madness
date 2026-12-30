# Marble Madness (Atari Games 1984) - Amiga AGA port

Port of the arcade game to the Amiga 1200/4000 & CD32 (AGA, 68020+), running
the **original 68010 program ROM** (Atari System 1 BIOS + cartridge, rev 6), with an Amiga
layer for video, mice and sound.

## Credits

- Claude A.I: graphics glue, sfx & module conversion
- JOTD: direction, integration, sound glue, ideas and playtesting
- PascalDe73: icon
- TwinGamesSoftware: pfplayer (ptplayer clone)

## Controls

- mouse (port 0): player 1, second mouse (port 1): player 2
- left button: insert coin, right button: start (which mouse: 1 or 2
  players), when no race is played & on the "continue" screen
- high score initials: roll the mouse, both buttons select
- keyboard: 5/6: coins, 1/2: start, P: pause, ESC: game over, F10 (whdload quitkey): quit


## Options

- CUSTOM2: bit 0: 25 Hz rendering, bit 1: 50 Hz game logic (default: 60 Hz),
  bit 2: swap mouse ports
- CUSTOM3: start race (0: practice... 5: ultimate)
- CUSTOM4: mouse speed (0: 400%, 1: 200%, 2: 300%, 3: 500%)
- CUSTOM5: time given for each race, the arcade "Game Difficulty" setting
  (0: operator setting, normal by default, 1: very easy, 2: easy, 3: normal,
  4: hard, 5: very hard)
- NTSC: to get 60 fps

## Build

The game itself doesn't need any ROM file. To build it, put the original ROMs
(MAME `marble.zip` and `atarisy1.zip`, zipped or not) in `assets/roms`, they're
converted once to `data/program.bin` and `data/graphics.bin`. ROMs used:

    136032.104.f5   136032.205.l13  136032.206.l12
    136033.107      136033.108      136033.229
    136033.623 to 136033.628        136033.630
    136033.137 to 136033.146
    136033.149      136033.151      136033.153

    cd src
    make -f ../makefile.am [RELEASE_BUILD=1]

Number of colours: 32, 64 (default) or 128 (5, 6 or 7 bitplanes):

    make -f ../makefile.am palettes NB_PLANES=7

and build again (`data/palettes_7.bin` is then the file needed). 64 colours:
exact colours in 5 screens out of 7, small differences in the beginner &
intermediate races. 128: all exact. 32: visible differences.

## To do

See `technical.md` for the details.
