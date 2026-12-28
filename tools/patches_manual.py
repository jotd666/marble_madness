# manual patches & relocs (executed by generate_patches.py)
#
# offsets are ROM offsets. Same conventions as Bad Dudes, Marble Madness 2 & Gauntlet:
# add_ps("name_xxxxx") deduces the offset from the hex suffix of the name
#
# the hardware & RAM are always relocated, the ROM too if rom_base isn't 0
# (fast memory, OPT_ROM_IN_FAST in amiga.68k). The interrupt handlers are untouched: the OSD layer calls them
# through the original vectors (they end with RTE)

###########################################
# sound (BIOS routines, the game has no direct access to the sound CPU):
# commands go to the OSD layer (sound CPU emulated there: responses, then
# samples/tunes)
###########################################
add_ps(0x04C54, "sound_command_hook", "MOVE.W D0,$FE0000.L: command with response")
add_ps(0x04C8A, "sound_command_hook", "MOVE.W D0,$FE0000.L")
add_pss(0x04DAC, "sound_reset_hook", 2, "MOVE.W 10(A7),$FE0000.L: before the sound CPU reset")

###########################################
# slapstic 137412-103: 2 bank switching routines, the second one is the
# copy protection (see marble.68k)
###########################################
add_p(0x2FFB8, "slapstic_direct_hook", "bank switch: bank in the stack")
add_p(0x2BC5C, "slapstic_code_hook", "bank switch: code in the stack")

###########################################
# BIOS ROM checksums (ranges listed in the cartridge header at 0x10080):
# the relocated & patched ROM can't match. The errors aren't reported
###########################################
add_w(0x00698, "0x6004", "ROM checksum (even bytes): BEQ => BRA (no error report)")
add_w(0x006A2, "0x6004", "ROM checksum (odd bytes): BEQ => BRA (no error report)")
add_w(0x005FE, "0x6022", "BIOS checksum: CMPI.B #-1,D0 => BRA lb_00622 (low memory holds the Amiga vectors)")

add_nop(0x00650, 2, "BGE lb_006ae: game entry (relocated) above 0x80000: no cartridge")
add_w(0x04F7A, "0x6004", "same test, before the EEPROM (settings, high scores): BCS lb_04f80 => BRA")
add_l(0x005E2, "0x41FAFA1C", "BIOS checksum: LEA $0.W,A0 => LEA start of ROM(PC),A0 (ROM not at address 0)")

###########################################
# null pointer: an object without animation, or end of the animation (-1:
# addresses 3 to 6): the arcade reads its vectors
# (0x00401F00, 0x00000466) as animation data
###########################################
add_ps(0x1B456, "animation_pointer_hook", "MOVEA.L $3E(A1),A4 / MOVEA.L (A4),A2")
add_ps(0x1B47C, "animation_pointer_hook", "MOVEA.L $3E(A1),A4 / MOVEA.L (A4),A2")
add_ps(0x1B4A2, "animation_pointer_hook", "MOVEA.L $3E(A1),A4 / MOVEA.L (A4),A2")
add_ps(0x1B532, "animation_pointer_hook", "MOVEA.L $3E(A1),A4 / MOVEA.L (A4),A2")

###########################################
# watchdog of the main loop: 20 vertical blanks without lb_28dea: endless
# loop (reset by the hardware watchdog). Loading can be slower here
###########################################
add_nop(0x2885A, 6, "JSR lb_2822e: main loop stuck => endless loop")

###########################################
# hooks for the OSD layer
###########################################
add_ps(0x1051E, "race_screen_hook", "JSR lb_121a6 (clears the palette): race being prepared: palette context")
add_ps(0x26B2A, "palette_set_hook", "MOVE.L A2,-(A7) / MOVE.W 10(A7),D0: palette set loaded: palette context")
add_p(0x28DEA, "wait_frame_hook", "main loop: waits for the vertical blank")
add_ps(0x110C4, "start_race_hook", "MOVE.B $1F1C8,D0: first race of a game")

###########################################
# ROM pointers without a label in the .s (immediates, data tables): needed
# when the ROM isn't at address 0
###########################################
import data_pointers
for _o, _c in data_pointers.data_pointers(rom).items():
	add_rom_reloc(_o, _c)
