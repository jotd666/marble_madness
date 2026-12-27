# test benches (Linux/mingw: gcc + m68k-linux-gnu binutils), see technical.md
#   make fetch      (Musashi & fake6502 sources, once)
#   make dislib.so  (disassembler for tools/disassemble.py)
#   make            (arcsim: arcade reference, gsim: patch layer, amigasim: Amiga build)
CFLAGS = -O2 -w
MSRC = m68kcpu.c m68kops.c m68kdasm.c softfloat/softfloat.c
MUSASHI_URL = https://github.com/kstenerud/Musashi.git
FAKE_URL = https://raw.githubusercontent.com/omarandlorraine/fake6502/master

all: arcsim gsim amigasim

fetch:
	git clone --depth 1 $(MUSASHI_URL) musashi_src
	curl -sO $(FAKE_URL)/fake6502.c
	curl -sO $(FAKE_URL)/fake6502.h
	$(MAKE) musashi

musashi:
	# arcsim/gsim: instruction hook (named your_instruction_hook_function)
	rm -rf musashi && cp -r musashi_src musashi
	sed -i 's/#define M68K_INSTRUCTION_HOOK       M68K_OPT_OFF/#define M68K_INSTRUCTION_HOOK       M68K_OPT_SPECIFY_HANDLER/; s/#define M68K_EMULATE_PMMU           M68K_OPT_ON/#define M68K_EMULATE_PMMU           M68K_OPT_OFF/' musashi/m68kconf.h
	cd musashi && gcc -o m68kmake m68kmake.c && ./m68kmake
	$(MAKE) musashi_a

musashi_a:
	# amigasim: instruction hook, illegal instruction callback (resload)
	rm -rf musashi_a && cp -r musashi_src musashi_a
	sed -i 's/#define M68K_INSTRUCTION_HOOK       M68K_OPT_OFF/#define M68K_INSTRUCTION_HOOK       M68K_OPT_SPECIFY_HANDLER/; s/your_instruction_hook_function(pc)/instr_hook(pc)/; s/#define M68K_ILLG_HAS_CALLBACK      M68K_OPT_OFF/#define M68K_ILLG_HAS_CALLBACK      M68K_OPT_SPECIFY_HANDLER/; s/your_op_illg_handler_function(opcode)/illegal_handler(opcode)/; s/#define M68K_EMULATE_PMMU           M68K_OPT_ON/#define M68K_EMULATE_PMMU           M68K_OPT_OFF/' musashi_a/m68kconf.h
	cd musashi_a && gcc -o m68kmake m68kmake.c && ./m68kmake

arcsim: arcsim.c video.c video.h
	gcc $(CFLAGS) -DNMOS6502 -DDECIMALMODE -Imusashi -I. -o $@ arcsim.c video.c fake6502.c $(addprefix musashi/,$(MSRC)) -lm -lpthread
gsim: gsim.c video.c video.h
	gcc $(CFLAGS) -Imusashi -I. -o $@ gsim.c video.c $(addprefix musashi/,$(MSRC)) -lm -lpthread
amigasim: amigasim.c video.c video.h
	gcc $(CFLAGS) -Imusashi_a -I. -o $@ amigasim.c video.c $(addprefix musashi_a/,$(MSRC)) -lm -lpthread
# surveys of the arcade video (palettes, objects...)
surveys: survey_mm pens_mm gfx_mm
survey_mm pens_mm: %: %.c video.c video.h
	gcc $(CFLAGS) -I. -o $@ $< video.c -lm -lpthread
gfx_mm: gfx_mm.c video.c video.h
	gcc $(CFLAGS) -I. -o $@ gfx_mm.c -lm -lpthread
dislib.so: dislib.c
	gcc $(CFLAGS) -fPIC -shared -Imusashi_src -o $@ dislib.c $(addprefix musashi_src/,$(MSRC)) -lm -lpthread

.PHONY: all fetch musashi musashi_a surveys
