# Marble Madness Amiga port - technical notes

## Arcade hardware (MAME atari/atarisy1.cpp, set marble = rev 6)

- 68010 at 7.16MHz, 6502 for the sound (YM2151, POKEY)
- program: BIOS 0-0x7FFF (136032.205/206), cartridge 0x10000-0x2FFFF, slapstic
  137412-103 at 0x80000 (4 banks of 8K, ROMs 107/108, data only)
- RAM 0x400000-0x401FFF, playfield 0xA00000 (64x64), motion objects 0xA02000
  (8 banks x 64 x 4 words), text 0xA03000 (42x30 visible), palette 0xB00000
  (IRGB 4444: text 0x000, objects 0x100, playfield 0x200)
- registers: y scroll 0x820000, bank select 0x860000, trackballs 0xF20000,
  switches 0xF60000, sound 0xFE0000 / 0xFC0000, EEPROM 0xF00000
- trackballs are rotated by 45 degrees: the counters move by x+y and x-y
- not used by this game: x scroll (always 0), priority pens, motion object
  timer interrupts, mid-screen register changes. No raster trick at all: the
  copper only sets the HUD colours and the ring wrap
- playfield: 5 planes (4 palettes of 32), objects: 8 pixels wide, 1-8 tiles
  high, 3 planes (8 palettes of 8). The "high priority" objects are masks:
  they show the playfield in front of the marbles

## Copy protection

`lb_2bc5c` switches the slapstic bank with sequences of accesses chosen by
the bits of a code. The "alternate" sequence counts on the 68010
**prefetch**: the opcode read at 0x2FF5A is one of the accesses. It can't work
with a copy of the ROM in RAM and any other CPU. The hook computes the
resulting bank from the code: bit 7: bits 6-5; else bit 0 without bit 1: no
change; else bit 4: bits 3-2; else bits 6-5. `lb_2ffb8` is a plain direct bank
switch. The 4 banks are kept in memory, the selected one is copied (8K) in the
window at 0x80000 when it changes.

## Relocations

- hardware & RAM addresses are always relocated (2442)
- `OPT_ROM_IN_FAST = 1` (`amiga.68k`, default except on the CD32): the arcade
  program is loaded in `program_rom` (public BSS), `rom_base` = its address and
  `marble.68k` applies `rom_relocs` (4156). 0: program at address 0, in chip
  memory, `rom_relocs` isn't used
- ROM relocations: 1698 from the labels of `marble.s`, the others (immediates,
  data tables, animations, scripts, map headers) from the structures listed in
  `tools/data_pointers.py`
- the BIOS tests the address of the game entry (0x650, 0x4F7A: "no cartridge"
  above 0x80000) and reads the ROM at address 0 (0x5E2): see
  `tools/patches_manual.py`
- not relocated: the RAM/ROM tests of the service mode (never used here) and
  the unused routine 0x28E00
- `src/marble.s` is made by `tools/disassemble.py`: recursive disassembly from
  the vectors + code executed in arcsim (`tools/trace`). Labels = addresses,
  same convention as an IRA source: `generate_patches.py` uses them
- all the relocated regions are in one 32K block, 64K aligned (the EEPROM code
  works on the low word of addresses)
- the interrupt handlers of the game are called with TRAP #15, with VBR = 0

## Contexts

7 palette contexts: races 0-5, and 6: title, scores, initials (`game_context`,
set by `race_screen_hook` & `palette_set_hook`). The display is black while the
picture was drawn for another context.

`make_palettes.py` gives each arcade palette entry a colour register, per
context. The registers follow the arcade palette at each frame (fades,
colour cycling). Entries that always have the same colour share a register.
When there are too many colours, close ones are merged, the least visible first:

| bitplanes | biggest error (/255) | chip memory |
|---|---|---|
| 5 | 65 | -34K |
| 6 | 25 on small details (beginner, intermediate), 0 for the others | |
| 7 | 0 | +34K |

## Renderer (from Gauntlet)

- 1 playfield, 3 interleaved buffers of 352x256: vertical ring, the copper
  reloads the bitplane pointers at the wrap
- the playfield is compared to a copy of the arcade one: only the changed tiles
  are drawn. In the races, without scroll nor change, one half of the rows
  is checked per frame
- objects: bobs, from a cache converted at runtime from the original ROMs.
  Masks: the playfield is copied from the restore buffer
  Shadows (masks with pens 2 & 3, right end of the wave in the intermediate
  race): on the arcade the colour is palette entry 0x300 + playfield pen * 16 +
  object pen. It's always 0x3F2 / 0x3F3 there: a second blit draws fixed colours
- blits are queued and done from the blitter interrupt
- text: 6 sprites of 64 pixels, 3 colours for each block of 8 characters.
  With more than 3 colours in a block, the closest ones are merged
  (outline of the time digits)
- the playfield starts at h 0x71 with a 32-bit fetch: needs a delay of 16 pixels
  (BPLCON1), the fetch is aligned on 32 pixels (0x61, 0x81...)
- NTSC: 238 lines displayed instead of 240

60Hz logic on a PAL display: 6 game interrupts every 5 frames. A game interrupt
which comes during a long step isn't lost: the next step starts at once.

Speed in the test bench (rough: CPU cycles per raster line, 900 = 68020 at
14MHz without any wait state): 900: 50 pictures/s, 450-600: 45-46 pictures/s with
97-100% of the 60Hz steps, 350: 43 pictures/s, 83-93%.

## Sound

Not done. The sound CPU protocol is emulated: coins (command 3), heartbeat (7),
reset (response 0xFF, "command pending" stays set until then, else: "6502 NOT
RESPONDING"). In the development build `sound_log` has the last 64 commands.

CD32: header at the start of the program (first hunk of amiga.o, linked
first), written by the slave: offsets 4: play, 8: stop, 12: status, 16: replay.
Track = 2 + position of the command in `music_commands`.

## Game variables (0x400000 +)

- 0002: scroll, 0016: vertical blank flag
- 0390: state: 0: race, 1: attract mode, 2: race end & initials, 3: next race,
  4: game over, 5: game start
- 0394: race (0-5), 0396: number of players, 0398: continue screen allowed
- players: 0018 & 00FA. +0C: x, +10: y, +14: z, +18: status, +6A: time, +BC: score

## Test benches (tools/harness, Linux)

- `make fetch`, `make dislib.so`, `make`
- `arcsim`: arcade reference (68010 + 6502 + slapstic)
- `gsim` (`build.sh`): patched & relocated game, compared to arcsim
  `-rombase 1900000`: program relocated there, low memory unmapped (each access
  is reported); `cmp_rombase.py`: RAM dumps compared to a run at address 0
- `amigasim` (`build_amiga.sh`, `CHIP_ONLY=1` for the CD32 build): custom chips.
  Each picture is compared to the arcade rendering of the same video RAM
- `run_sessions.sh`: 12 random games, 1 & 2 players, all the races
