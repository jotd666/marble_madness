* Marble Madness - shared definitions between the game patch layer
* (marble.68k) and the OS dependent layer (amiga.68k, or the
* test harness)

	.ifdef	RELEASE
	.macro	BREAKPOINT comment
	.endm
	.else
	.macro	BREAKPOINT comment
	move.l	a0,-(a7)
	lea		comment\@(pc),a0
	jbsr	osd_break
	move.l	(a7)+,a0
	jra		next\@
comment\@:
	.asciz	"\comment"
	.align	2
next\@:
	.endm
	.endc

* REGION_xxx, xxx_START, REGION_xxx_SIZE, NB_RAM_REGIONS
* (generated: tools/generate_patches.py, same order as the relocations)
	.include	"marble_regions.inc"

ROM_SIZE = 0x88000				| holes: 0x8000-0xFFFF, 0x30000-0x7FFFF
SLAPSTIC_START = 0x80000		| 4 banks of 8K, linear (data only)
SLAPSTIC_BANK_SIZE = 0x2000
BIOS_RESET_ENTRY = 0x466		| initial PC (vector 1)
STACK_TOP_OFFSET = 0x1F00		| initial SSP, in the RAM region

* the interrupt vectors of the BIOS (in the ROM): the handlers are called
* through them, with a TRAP (they end with RTE)
VECTOR_IRQ4 = 0x70				| vertical blank (BIOS lb_0034a -> lb_10116)
VECTOR_IRQ6 = 0x78				| sound CPU response (BIOS lb_0036c)
* TRAP used to call the game interrupt handlers (the game uses no TRAP):
* the OSD layer installs game_irq_trap at 0x80 + GAME_IRQ_TRAP * 4
GAME_IRQ_TRAP = 15

* inputs (switches region, word at offset 0, both bytes the same)
SWITCHES_IDLE = 0x7F			| nothing pressed, no command pending, not in vblank
BIT_START1 = 0					| active low
BIT_START2 = 1					| active low
BIT_VBLANK = 4					| active low (0 during the vertical blank)
BIT_SERVICE = 6					| active low
BIT_COMMAND_PENDING = 7			| active high: set by the patch layer after a sound reset, to preserve
* trackball region: 4 words, low byte = 8-bit counter: player p at p*4:
* rotated 45 degrees by the board: x+y, then x-y (x: right to left, y: down)

* program RAM (offsets in the RAM region)
RAM_SCROLL = 0x0002				| .w y scroll shown (copied from 0x0000 when the map rows are drawn)
RAM_VBL_FLAG = 0x0016			| .b set by the vertical blank handler, polled by the main loop
RAM_GAME_STATE = 0x0390			| .w 0: race, 1: attract mode, 2: race end & initials, 3: next race, 4: game over, 5: game start
RAM_ATTRACT_PHASE = 0x0392		| .w 0: demo race, 1-2: title & scores
RAM_RACE = 0x0394				| .w 0-5: practice, beginner, intermediate, aerial, silly, ultimate
RAM_NB_PLAYERS = 0x0396			| .w
RAM_PLAYER1 = 0x0018			| player structures (0xE2 bytes)
RAM_PLAYER_SIZE = 0xE2
PLAYER_SPEED = 0x0000			| .l x, .l y
PLAYER_STATUS = 0x0018			| .b 0: not playing, 1: in the race, 2: out of time, 3: goal reached
PLAYER_ACTION = 0x001A			| .b 0: rolling ... 6: reaching the goal
PLAYER_TIME = 0x006A			| .w seconds left
ROM_START_RACE = 0x1F1C8		| .b first race of a game (0 in the original)
* palette contexts
NB_CONTEXTS = 7					| races 0-5, 6: title, scores, initials...
CONTEXT_TITLE = 6

* video region offsets
PLAYFIELD_OFFSET = 0			| 64x64 words, index = row*64+col
MO_OFFSET = 0x2000				| 8 banks x 4 words x 64 (word k of entry e: bank*0x200+k*0x80+e*2)
ALPHA_OFFSET = 0x3000			| 64x32 words, 42x30 visible

* sound CPU commands
SOUND_CMD_RESET = 0x00			| response 0xFF (sound CPU restarted)
SOUND_CMD_COIN_STATUS = 0x03	| response: 2-bit coin counters (coin 1: bits 0-1, 2: 2-3, 3: 4-5)
SOUND_CMD_HEARTBEAT = 0x07		| response 0
