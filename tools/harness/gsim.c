/*
 * gsim: test bench of the Marble Madness patch layer (marble.68k)
 *
 * runs the original program (BIOS + cartridge, ROM at address 0) + the patch
 * layer + a minimal OSD layer (harness_osd.68k) on Musashi (68020: 32-bit
 * addresses), with the hardware regions either at their arcade addresses
 * ("-ident") or relocated (default). Any access outside the mapped blocks is
 * logged: in relocated mode, an access to an arcade address is a missed
 * relocation. The interrupts are fired at fixed cycle counts, so both modes
 * execute the same code: their RAM dumps can be compared (cmpdumps.py).
 *
 * like the Amiga layer, the host emulates the sound CPU protocol (coin
 * status...), feeds the inputs into the shadow regions, calls the game
 * interrupt handlers (vertical blank, sound responses). Dumps & screenshots: arcsim format
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "m68k.h"
#include "video.h"

#define MEM_SIZE 0x02000000
#define PAGE_SHIFT 8
#define HOST_BASE 0x01000000
#define RELOC_BASE 0x01800000		/* relocated regions: 64K apart (offsets = arcade offsets) */
#define HOSTCALL 0xFFFFFF00u
#define ROM_SIZE 0x88000
#define LINE_CYCLES 456
#define NB_LINES 262

static uint8_t *mem, *mapped;
static int ident = 0, verbose = 0, rom_ready = 0, host_level = 7;
static long frame = 0, nb_frames = 600;
static int line = 0, race = 0;
static const char *outdir = "gsim", *romdir = "../../assets/roms";
static int dump_every = 0, shot_every = 0;

/* regions: same order as RAM_REGIONS (generate_patches.py) */
#define NREG 16
static const uint32_t reg_start[NREG] = {0x400000, 0xA00000, 0xB00000, 0xF00000, 0x800000, 0x820000, 0x840000,
	0x860000, 0x880000, 0x8A0000, 0x8C0000, 0xF20000, 0xF40000, 0xF60000, 0xFC0000, 0xFE0000};
static const uint32_t reg_size[NREG] = {0x2000, 0x4000, 0x800, 0x400, 2, 2, 2, 2, 2, 2, 2, 8, 0x20, 4, 2, 2};
enum { R_RAM, R_VIDEO, R_PAL, R_EEPROM, R_XSCROLL, R_YSCROLL, R_PRIO, R_BANK, R_WATCHDOG, R_IRQ4ACK, R_EEUNLOCK,
	R_BALL, R_ADC, R_SWITCHES, R_RESPONSE, R_COMMAND };
static uint32_t reg_base[NREG];
/* -packed: one 32K block (64K aligned: the EEPROM code keeps the low word of its pointers), like the Amiga layer */
static const uint32_t pack[NREG] = {0x2000, 0x4000, 0x1000, 0x0000, 0x0800, 0x0900, 0x0A00, 0x0B00, 0x0C00, 0x0D00, 0x0E00, 0x0F00, 0x1800, 0x1900, 0x1A00, 0x1B00};
static int packed = 0;
static uint32_t rombase = 0;		/* -rombase: program ROM elsewhere, low memory unmapped (except the vectors) */
static int reset_line = 0;
static int skip = 0, poke_from = 0; static int npoke = 0; static struct { long f, d; int a, v; } pokes[4096];

static uint32_t PPC(void) { return m68k_get_reg(NULL, M68K_REG_PPC); }
static void map(uint32_t s, uint32_t n) { for (uint32_t a = s >> PAGE_SHIFT; a <= (s + n - 1) >> PAGE_SHIFT; a++) mapped[a] = 1; }
static uint8_t *R(int r, uint32_t o) { return mem + reg_base[r] + o; }
static uint16_t RW(int r, uint32_t o) { uint8_t *p = R(r, o); return p[0] << 8 | p[1]; }
static void RWW(int r, uint32_t o, uint16_t v) { uint8_t *p = R(r, o); p[0] = v >> 8; p[1] = v; }

/* bad accesses ------------------------------------------------------------ */
static struct { uint32_t pc, a; char k; long n; } bad[4096]; static int nbad = 0; static long total_bad = 0;
static void raise_host_irq(void);
static void bad_access(uint32_t a, char k)
{
	total_bad++;
	for (int i = 0; i < nbad; i++) if (bad[i].pc == PPC() && (bad[i].a >> 4) == (a >> 4) && bad[i].k == k) { bad[i].n++; return; }
	if (nbad < 4096) { bad[nbad].pc = PPC(); bad[nbad].a = a; bad[nbad].k = k; bad[nbad++].n = 1; }
	if (verbose && nbad < 50) printf("frame %ld: bad %c %08x pc %05x\n", frame, k, a, PPC());
}
static int ok(uint32_t a, int w)
{
	if (a >= MEM_SIZE || !mapped[a >> PAGE_SHIFT]) return 0;
	if (w && rom_ready && a - rombase < 0x80000 && a - rombase >= 0x400) return 0;		/* the program doesn't write to the ROM (low vectors: OSD) */
	return 1;
}

/* host calls ---------------------------------------------------------------- */
#define EV_VBL 1
#define EV_RESPONSE 4
/* pending interrupt lines (like the arcade: not a queue) */
static int vbl_pending = 0;
static long deferred[5], delivered[5];
static void raise_host_irq(void);
static int responses[64], nresp = 0, resp_delay = 0;	/* the 6502 answers a few lines later */
#define RESPONSE_DELAY 4
static uint8_t coin_status = 0; static long nsound = 0;
static sy1_frame fr; static uint32_t sym_context;
static uint16_t shown_row; static int slow = 1;
static FILE *soundlog = NULL;

static void sound_command(int c, int reset)
{
	nsound++;
	if (soundlog) fprintf(soundlog, "%ld %02x%s\n", frame, c, reset ? " reset" : "");
	int n = nresp;
	if (reset) { if (nresp < 64) responses[nresp++] = 0xFF; }
	else if (c == 0x03 && nresp < 64) responses[nresp++] = coin_status;
	else if (c == 0x07 && nresp < 64) responses[nresp++] = 0;
	if (nresp > n) resp_delay = RESPONSE_DELAY;
}
static void hostcall(int n)
{
	switch (n) {
	case 1: printf("frame %ld: BREAK pc %05x\n", frame, PPC()); break;
	case 2: printf("frame %ld: FATAL pc %05x sp %08x\n", frame, PPC(), m68k_get_reg(NULL, M68K_REG_A7)); exit(1);
	case 3: sound_command(m68k_get_reg(NULL, M68K_REG_D0) & 0xFF, 0); break;
	case 7: sound_command(m68k_get_reg(NULL, M68K_REG_D0) & 0xFF, 1); break;
	case 8: rom_ready = 1; reset_line = 1; m68k_end_timeslice(); printf("ROM ready: 102f2 = %02x%02x%02x%02x, 6c = %02x%02x%02x%02x\n", mem[rombase + 0x102f2], mem[rombase + 0x102f3], mem[rombase + 0x102f4], mem[rombase + 0x102f5], mem[0x6c], mem[0x6d], mem[0x6e], mem[0x6f]); break;
	case 4: {	/* highest pending interrupt the interrupted mask allows */
		int mask = (m68k_get_reg(NULL, M68K_REG_D0) >> 8) & 7, e = 0, p = 0;
		if (nresp && !resp_delay && mask < 6) { e = EV_RESPONSE; p = responses[0]; memmove(responses, responses + 1, --nresp * sizeof(int)); }
		else if (vbl_pending && mask < 4) { e = EV_VBL; vbl_pending = 0; }
		else { if (vbl_pending) deferred[EV_VBL]++; m68k_set_irq(0); }
		delivered[e]++;
		m68k_set_reg(M68K_REG_D0, e); m68k_set_reg(M68K_REG_D1, p);
		break; }
	default: printf("unknown host call %d\n", n);
	}
}

static void raise_host_irq(void) { if (rom_ready && ((nresp && !resp_delay) || vbl_pending)) m68k_set_irq(host_level); }
/* memory -------------------------------------------------------------------- */
unsigned m68k_read_memory_8(unsigned a) { if (!ok(a, 0)) { bad_access(a, 'r'); return 0xFF; } return mem[a]; }
unsigned m68k_read_memory_16(unsigned a) { if (!ok(a, 0)) { bad_access(a, 'r'); return 0xFFFF; } return mem[a] << 8 | mem[a + 1]; }
unsigned m68k_read_memory_32(unsigned a) { return m68k_read_memory_16(a) << 16 | m68k_read_memory_16(a + 2); }
unsigned m68k_read_immediate_16(unsigned a) { return m68k_read_memory_16(a); }
unsigned m68k_read_immediate_32(unsigned a) { return m68k_read_memory_32(a); }
unsigned m68k_read_pcrelative_8(unsigned a) { return m68k_read_memory_8(a); }
unsigned m68k_read_pcrelative_16(unsigned a) { return m68k_read_memory_16(a); }
unsigned m68k_read_pcrelative_32(unsigned a) { return m68k_read_memory_32(a); }
unsigned m68k_read_disassembler_16(unsigned a) { return a + 1 < MEM_SIZE ? mem[a] << 8 | mem[a + 1] : 0; }
unsigned m68k_read_disassembler_32(unsigned a) { return m68k_read_disassembler_16(a) << 16 | m68k_read_disassembler_16(a + 2); }
void m68k_write_memory_8(unsigned a, unsigned v)
{
	if (a == HOSTCALL || a == HOSTCALL + 1) return;
	if (!ok(a, 1)) { bad_access(a, 'w'); return; }
	mem[a] = v;
}
void m68k_write_memory_16(unsigned a, unsigned v)
{
	if (a == HOSTCALL) { hostcall(v); return; }
	if (!ok(a, 1)) { bad_access(a, 'w'); return; }
	mem[a] = v >> 8; mem[a + 1] = v;
}
void m68k_write_memory_32(unsigned a, unsigned v) { m68k_write_memory_16(a, v >> 16); m68k_write_memory_16(a + 2, v); }
static uint8_t executed[ROM_SIZE];
static int nraces = 0;
static uint32_t lastpc[16]; static int lpi = 0; static int first_low = 1;
void your_instruction_hook_function(unsigned pc)
{
	if (pc - rombase < ROM_SIZE) executed[pc - rombase] = 1;
	/* -mapskip: the race starts farther in the map */
	if (skip && pc - rombase == 0x16F50) {
		int demo = !nraces++;		/* the first one: the attract demo, a short part of a map */
		if (verbose) printf("frame %ld: map set up at row %x%s\n", frame, RW(R_RAM, 0x97E), demo ? " (not moved)" : "");
		if (!demo) RWW(R_RAM, 0x97E, RW(R_RAM, 0x97E) + skip);
	}
	if (!rom_ready && pc < HOST_BASE && first_low) {
		first_low = 0; printf("first ROM instruction before ROM ready: %05x, previous:", pc);
		for (int i = 0; i < 16; i++) printf(" %08x", lastpc[(lpi + i) & 15]);
		printf("\n");
	}
	lastpc[lpi++ & 15] = pc;
}

/* inputs: same script format as arcsim ----------------------------------- */
static struct { long f, d; char n[24]; } keys[65536]; static int nkeys = 0;
static int coin_prev[3];
static uint8_t ball[2][2];
static void inputs(void)
{
	uint8_t sw = 0x7F; int coin[3] = {0, 0, 0};
	for (int i = 0; i < nkeys; i++) {
		if (frame < keys[i].f || frame >= keys[i].f + keys[i].d) continue;
		char *n = keys[i].n; int dx, dy;
		if (n[0] == 'c') coin[n[1] - '1'] = 1;
		else if (!strcmp(n, "service")) sw &= ~0x40;
		else if (!strcmp(n, "start1")) sw &= ~1;
		else if (!strcmp(n, "start2")) sw &= ~2;
		else if ((n[0] == 'a' || n[0] == 'b') && sscanf(n + 1, ":%d:%d", &dx, &dy) == 2) { ball[n[0] - 'a'][0] -= dx; ball[n[0] - 'a'][1] += dy; }
	}
	for (int c = 0; c < 3; c++) {		/* 2-bit counters (the 6502 counts the coin edges) */
		if (coin[c] && !coin_prev[c]) coin_status = (coin_status & ~(3 << 2 * c)) | (((coin_status >> 2 * c) + 1) & 3) << 2 * c;
		coin_prev[c] = coin[c];
	}
	sw |= RW(R_SWITCHES, 0) & 0x80;		/* command pending: see sound_reset_hook */
	RWW(R_SWITCHES, 0, sw * 0x101); RWW(R_SWITCHES, 2, sw * 0x101);
	for (int p = 0; p < 2; p++) { RWW(R_BALL, 4 * p, (uint8_t)(ball[p][0] + ball[p][1])); RWW(R_BALL, 4 * p + 2, (uint8_t)(ball[p][0] - ball[p][1])); }
}
static void set_vblank(int on)
{
	for (int o = 0; o < 4; o += 2) { uint16_t v = RW(R_SWITCHES, o); RWW(R_SWITCHES, o, on ? v & ~0x1010 : v | 0x1010); }
}

static void render_frame(void)
{
	memcpy(fr.pf, R(R_VIDEO, 0), 0x2000); memcpy(fr.mo, R(R_VIDEO, 0x2000), 0x1000);
	memcpy(fr.alpha, R(R_VIDEO, 0x3000), 0x1000); memcpy(fr.pal, R(R_PAL, 0), 0x800);
	for (int y = 0; y < 240; y++) {
		fr.prio[y] = RW(R_PRIO, 0); fr.xscroll[y] = RW(R_XSCROLL, 0) & 0x1FF; fr.pfrow[y] = (shown_row + y) & 0x1FF; fr.bank[y] = RW(R_BANK, 0);
	}
}

static void load(const char *n, uint8_t *d, long size)
{
	char fn[512]; snprintf(fn, sizeof fn, "%s/%s", romdir, n);
	FILE *f = fopen(fn, "rb"); if (!f) { perror(fn); exit(1); }
	if (fread(d, 1, size, f) != size) { fprintf(stderr, "short read %s\n", fn); exit(1); }
	fclose(f);
}
static void load_prog(const char *hi, const char *lo, uint32_t addr, int size)
{
	static uint8_t h[0x8000], l[0x8000];
	load(hi, h, size); load(lo, l, size);
	for (int i = 0; i < size; i++) { mem[addr + 2 * i] = h[i]; mem[addr + 2 * i + 1] = l[i]; }
}
static uint32_t sym(const char *name)
{
	FILE *f = fopen("host.sym", "r"); char l[256]; unsigned v; char t, n[200];
	while (f && fgets(l, sizeof l, f)) if (sscanf(l, "%x %c %199s", &v, &t, n) == 3 && !strcmp(n, name)) { fclose(f); return v; }
	fprintf(stderr, "symbol %s not found\n", name); exit(1);
}

int main(int argc, char **argv)
{
	const char *input = NULL, *execfn = NULL;
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-ident")) ident = 1;
		else if (!strcmp(argv[i], "-packed")) packed = 1;
		else if (!strcmp(argv[i], "-rombase")) rombase = strtoul(argv[++i], 0, 16);
		else if (!strcmp(argv[i], "-mapskip")) skip = atoi(argv[++i]);
		else if (!strcmp(argv[i], "-frames")) nb_frames = atol(argv[++i]);
		else if (!strcmp(argv[i], "-v")) verbose++;
		else if (!strcmp(argv[i], "-dump")) dump_every = atoi(argv[++i]);
		else if (!strcmp(argv[i], "-shot")) shot_every = atoi(argv[++i]);
		else if (!strcmp(argv[i], "-out")) outdir = argv[++i];
		else if (!strcmp(argv[i], "-roms")) romdir = argv[++i];
		else if (!strcmp(argv[i], "-input")) input = argv[++i];
		else if (!strcmp(argv[i], "-exec")) execfn = argv[++i];
		else if (!strcmp(argv[i], "-race")) race = atoi(argv[++i]);
		else if (!strcmp(argv[i], "-hostlevel")) host_level = atoi(argv[++i]);
		else if (!strcmp(argv[i], "-soundlog")) soundlog = fopen(argv[++i], "w");
		else { fprintf(stderr, "unknown arg %s\n", argv[i]); return 1; }
	}
	if (input) { FILE *f = fopen(input, "r"); char l[128]; while (f && nkeys < 65535 && fgets(l, sizeof l, f)) if (sscanf(l, "%ld %ld %23s", &keys[nkeys].f, &keys[nkeys].d, keys[nkeys].n) == 3) { if (keys[nkeys].n[0] == '!') { pokes[npoke].f = keys[nkeys].f; pokes[npoke].d = keys[nkeys].d; if (npoke < 4095 && sscanf(keys[nkeys].n, "!%x:%x", &pokes[npoke].a, &pokes[npoke].v) == 2) npoke++; } else nkeys++; } }
	mem = calloc(MEM_SIZE, 1); mapped = calloc(MEM_SIZE >> PAGE_SHIFT, 1);
	video_load(romdir);
	memset(mem + rombase, 0xFF, ROM_SIZE);
	load_prog("136032.205.l13", "136032.206.l12", rombase + 0x00000, 0x4000);
	load_prog("136033.623", "136033.624", rombase + 0x10000, 0x4000);
	load_prog("136033.625", "136033.626", rombase + 0x18000, 0x4000);
	load_prog("136033.627", "136033.628", rombase + 0x20000, 0x4000);
	load_prog("136033.229", "136033.630", rombase + 0x28000, 0x4000);
	load_prog("136033.107", "136033.108", rombase + 0x80000, 0x4000);
	if (rombase) map(0, 0x100);
	map(rombase, 0x8000); map(rombase + 0x10000, 0x20000); map(rombase + 0x80000, 0x8000);
	/* host program */
	FILE *f = fopen("host.bin", "rb"); if (!f) { perror("host.bin"); return 1; }
	long n = fread(mem + HOST_BASE, 1, 0x100000, f); fclose(f);
	map(HOST_BASE, 0x100000);
	for (int r = 0; r < NREG; r++) {
		reg_base[r] = ident ? reg_start[r] : packed ? RELOC_BASE + pack[r] : RELOC_BASE + r * 0x10000 + (reg_start[r] & 0xFFFF);
		map(reg_base[r], reg_size[r]);
	}
	memset(mem + reg_base[R_EEPROM], 0xFF, 0x400);
	uint32_t cfg = sym("harness_config");
	for (int r = 0; r <= NREG; r++) { uint32_t v = r ? reg_base[r - 1] : rombase; uint8_t *p = mem + cfg + 4 * r; p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
	(void)n; sym_context = sym("game_context"); mem[sym("start_race")] = race;
	/* reset: SSP/PC of our own start */
	uint32_t start = sym("harness_start");
	m68k_init(); m68k_set_cpu_type(M68K_CPU_TYPE_68020);
	m68k_pulse_reset();
	m68k_set_reg(M68K_REG_SR, 0x2700); m68k_set_reg(M68K_REG_PC, start); m68k_set_reg(M68K_REG_A7, HOST_BASE + 0x100000 - 16);
	for (frame = 0; frame < nb_frames; frame++) {
		inputs();
		for (int i = 0; i < npoke; i++) if (rom_ready && frame >= pokes[i].f && frame < pokes[i].f + pokes[i].d) *R(R_RAM, pokes[i].a) = pokes[i].v;
		for (line = 0; line < NB_LINES; line++) {
			if (line == 0) { set_vblank(0); shown_row = RW(R_YSCROLL, 0); }
			if (resp_delay) resp_delay--;
			if (line == 240) {
				set_vblank(1);
				if (shot_every && frame % shot_every == 0) {
					char fn[600]; render_frame();
					snprintf(fn, sizeof fn, "%s/f%06ld.ppm", outdir, frame); video_shot(fn, &fr, 7);
				}
				if (dump_every && frame % dump_every == 0) {
					char fn[600]; render_frame();
					snprintf(fn, sizeof fn, "%s/f%06ld.bin", outdir, frame);
					FILE *o = fopen(fn, "wb"); fwrite(R(R_RAM, 0), 1, 0x2000, o); fwrite(&fr, 1, sizeof fr, o); fputc(mem[sym_context + 1], o); fclose(o);
				}
				vbl_pending = 1;
			}
			raise_host_irq();		/* pending game interrupts: (re)try */
			m68k_execute(LINE_CYCLES);
			if (reset_line) { reset_line = 0; frame = 20; line = -1; }
		}
	}
	if (execfn) { FILE *o = fopen(execfn, "w"); for (int i = 0; i < ROM_SIZE; i += 2) if (executed[i]) fprintf(o, "%05x\n", i); fclose(o); }
	printf("%ld frames (%s), %ld bad accesses at %d places, %ld sound commands, pc %08x sr %04x\n", frame, ident ? "ident" : "relocated", total_bad, nbad, nsound, PPC(), m68k_get_reg(NULL, M68K_REG_SR));
	printf("delivered: vbl %ld response %ld\n", delivered[1], delivered[4]);
	printf("deferred (host interrupts with the event blocked by the game mask): vbl %ld response %ld\n", deferred[1], deferred[4]);
	for (int i = 0; i < nbad && i < 60; i++) printf("  %c %08x pc %05x x%ld\n", bad[i].k, bad[i].a, bad[i].pc, bad[i].n);
	return 0;
}
