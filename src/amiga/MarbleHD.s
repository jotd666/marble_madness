;  :Program.	MarbleHD.s
;  :Contents.	Slave for "Marble Madness" (arcade port)
;  :Author.	JOTD
;  :History.	2026 initial version
;  :Requires.	-
;  :Copyright.	Public Domain
;  :Language.	68000 Assembler
;  :Translator.	vasm (devpac syntax)
;
; the program chip hunks start at START_CHIP, after the arcade program ROM
; area (0-$88000, loaded at address 0 if OPT_ROM_IN_FAST = 0 in amiga.68k)
; build configurations (same symbols as the program, see amiga.68k):
; - none: 2MB chip + 1.5MB fast, program "marble"
; - CONFIG_CD32: chip memory only, below $1E0000 (CD32load uses the memory
;   above), CD audio, program "marble_cd32"
; - DEV_MODE: more fast memory

	INCDIR	Include:
	INCLUDE	whdload.i
	INCLUDE	whdmacros.i

	IFD	CONFIG_CD32
CHIP_ONLY = 1
	ENDC

ROM_SIZE = $88000
START_CHIP = ROM_SIZE
	IFD	CHIP_ONLY
FASTMEMSIZE = 0
CHIPMEMSIZE = $1E0000
; program loaded (all hunks) after the ROM
EXE_LOAD_ADDRESS = ROM_SIZE
; temporary stack: end of the hole of the arcade ROM ($30000-$7FFFF, see
; CHIP_ONLY_HOLE_END in amiga.68k)
TEMP_STACK = $80000
	ELSE
CHIPMEMSIZE = $200000
	IFD	DEV_MODE
FASTMEMSIZE = $200000
	ELSE
; the loaded executable + public BSS: about 1.25MB, 544K of it for the
; relocated arcade program (OPT_ROM_IN_FAST in amiga.68k, else $100000 is
; enough)
FASTMEMSIZE = $180000
	ENDC
	ENDC

_base	SLAVE_HEADER					; ws_security + ws_id
	dc.w	17					; ws_version
	dc.w	WHDLF_NoError|WHDLF_ReqAGA|WHDLF_Req68020|WHDLF_EmulTrap
	dc.l	CHIPMEMSIZE					; ws_basememsize
	dc.l	0					; ws_execinstall
	dc.w	start-_base		; ws_gameloader
	dc.w	_data-_base					; ws_currentdir
	dc.w	0					; ws_dontcache
_keydebug
	dc.b	$0					; ws_keydebug
_keyexit
	dc.b	$59					; ws_keyexit
_expmem
	dc.l	FASTMEMSIZE					; ws_expmem
	dc.w	_name-_base				; ws_name
	dc.w	_copy-_base				; ws_copy
	dc.w	_info-_base				; ws_info
    dc.w    0     ; kickstart name
    dc.l    $0         ; kicksize
    dc.w    $0         ; kickcrc
    dc.w    _config-_base
_config
	dc.b	"C1:X:cheat keys:0;"
	dc.b	"C2:X:25 Hz rendering:0;"
	dc.b	"C2:X:50 Hz game logic (slower):1;"
	dc.b	"C2:X:swap mouse ports:2;"
	dc.b	"C3:L:start race:practice,beginner,intermediate,aerial,silly,ultimate;"
	dc.b	"C4:L:mouse speed:400%,200%,300%,500%;"
	dc.b	"C5:L:time (difficulty):operator setting,very easy,easy,normal,hard,very hard;"
	dc.b	0

	IFD BARFLY
	DOSCMD	"WDate  >T:date"
	ENDC

DECL_VERSION:MACRO
	dc.b	"1.0"
	IFD BARFLY
		dc.b	" "
		INCBIN	"T:date"
	ENDC
	IFD	DATETIME
		dc.b	" "
		incbin	datetime
	ENDC
	ENDM
_data   dc.b    "data",0
_name	dc.b	'Marble Madness'
	IFD	CHIP_ONLY
	dc.b	" (CD32)"
	ENDC
	IFD	DEV_MODE
	dc.b	" (dev mode)"
	ENDC
	dc.b	0
_copy	dc.b	'1984 Atari Games',0
_info
	dc.b	"Amiga port by JOTD",10
	dc.b	"Version "
	DECL_VERSION
	dc.b	0
	dc.b	0
	even

start:
	LEA	_resload(PC),A1
	MOVE.L	A0,(A1)
	move.l	a0,a2

	move.l	#WCPUF_Base_WT|WCPUF_Exp_CB|WCPUF_Slave_CB|WCPUF_IC|WCPUF_DC|WCPUF_BC|WCPUF_SS|WCPUF_SB,d0
	move.l	#WCPUF_All,d1
	jsr	(resload_SetCPU,a2)

	IFD	CHIP_ONLY
	; temporary stack, until the game uses its own
	lea	TEMP_STACK,a7
	lea	EXE_LOAD_ADDRESS,a1
	ELSE
	move.l	_expmem(pc),d0
	; temporary stack, until the game uses its own
	move.l	d0,a7
	add.l	#$1000,a7

	; program right after this temporary stack
	move.l	a7,a1
	ENDC
	lea	progstart(pc),a0
	move.l	a1,(a0)
	lea	exe(pc),a0
	jsr	(resload_LoadFileDecrunch,a2)
	move.l	progstart(pc),a0
	bsr	_Relocate

	move.l	_resload(pc),a0
	move.l	#'WHDL',d0
	move.b	_keyexit(pc),d1
	move.l	progstart(pc),-(a7)
	lea	_custom,a1
	move.w	#$1200,bplcon0(a1)
	move.w	#$0024,bplcon2(a1)
	rts

_Relocate
	movem.l	d0-d1/a0-a2,-(sp)
	IFD	CHIP_ONLY
	clr.l	-(a7)			;TAG_DONE
	pea	8			;8 byte alignment
	pea	WHDLTAG_ALIGN
	move.l	a7,a1			;tags
	move.l	_resload(pc),a2
	jsr	resload_Relocate(a2)
	add.w	#3*4,a7
	ELSE
	clr.l	-(a7)			;TAG_DONE
	move.l	#START_CHIP,-(a7)	;chip area
	pea	WHDLTAG_CHIPPTR
	pea	8			;8 byte alignment
	pea	WHDLTAG_ALIGN
	move.l	a7,a1			;tags
	move.l	_resload(pc),a2
	jsr	resload_Relocate(a2)
	add.w	#5*4,a7
	ENDC
	movem.l	(sp)+,d0-d1/a0-a2
	rts

_resload:
	dc.l	0
progstart
	dc.l	0
exe
	IFD	CHIP_ONLY
	dc.b	"marble_cd32",0
	ELSE
	dc.b	"marble",0
	ENDC
	even
