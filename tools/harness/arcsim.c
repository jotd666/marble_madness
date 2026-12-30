/*
 * arcsim: reference simulator of the Atari System 1 board running Marble
 * Madness (MAME set marble, rev 6): BIOS + cartridge 68010 program
 * (Musashi), 6502 sound program (fake6502), slapstic 137412-103, EEPROM,
 * trackballs, video renderer.
 * Follows the MAME driver (atari/atarisy1.cpp, atarisy1_v.cpp, slapstic.cpp).
 * Sound chips are not emulated: YM2151 timers only (they clock the 6502 IRQ),
 * TMS5220 always ready, POKEY random.
 *
 * Ground truth the port is compared to: state dumps, screenshots, list of
 * executed instructions, slapstic bank switches, sound commands.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "m68k.h"
#include "fake6502.h"
#include "video.h"

#define PROG_SIZE 0x88000
static uint8_t rom[PROG_SIZE];			/* 0x80000-0x87FFF: the 4 slapstic banks, linear */
static uint8_t ram[0x2000], ext[0x100000], eeprom[0x200];
static sy1_frame fr;				/* video RAM + per line registers */
static uint16_t xscroll, yscroll, prio_pens; static uint8_t bankselect = 0xFF;
static int pf_counter;				/* playfield row of the next line */
static uint8_t srom[0x10000], sram[0x1000];
static int ee_unlocked = 0;
static long frame = 0, nb_frames = 600;
static int line = 0;
static int bank = 3;				/* slapstic 103 starts on bank 3 */
static int verbose = 0;
static const char *romdir = "../../assets/roms", *outdir = "arc";
static int dump_every = 0, shot_every = 0, shot_layers = 7;
static uint8_t executed[PROG_SIZE];
/* long reads in ROM outside the executed code with an address-like value */
static FILE *ptrlog = NULL; static uint8_t ptrseen[PROG_SIZE];
static int irq2 = 0, irq3 = 0, irq4 = 0, irq6 = 0;
static uint8_t soundlatch, mainlatch; static int sl_pending = 0, ml_pending = 0, sreset = 0;
static fake6502_context s65; static int s_nmi = 0; static long s_cycles = 0;
static uint8_t in_f60 = 0xFF, in_coin = 0x07, pedal = 0;
static uint8_t ball[2][2], ball_cur[2][2];	/* trackball counters (x reversed, y), rotated values */
 static int service = 0;
static FILE *chiplog = NULL;
static uint32_t watch_s = 1, watch_e = 0;
static long nsound = 0;

static uint32_t PPC(void) { return m68k_get_reg(NULL, M68K_REG_PPC); }

/* interrupts ------------------------------------------------------------- */
static int adc_irq_en = 0, adc_eoc = 1, adc_ch = 0, adc_count = 0; static uint8_t adc_data;
static void upd_irq(void)
{
	irq2 = adc_irq_en && adc_eoc;
	m68k_set_irq(irq6 ? 6 : irq4 ? 4 : irq3 ? 3 : irq2 ? 2 : 0);
}

/* motion object timers (atarisy1r_state::update_timers) ------------------- */
static int next_timer = -1, t3_line = -1; static long t3_frame = -1; static int t3off = 0;
static long nint3 = 0;
static uint16_t moword(int o) { return fr.mo[2 * o] << 8 | fr.mo[2 * o + 1]; }
static void update_timers(int scanline, int at_line_start)
{
	return;		/* the TTL & LSI cartridges have no IRQ3 hardware (MAME: atarisy1_state) */
	int offset = ((bankselect >> 3) & 7) * 256, link = 0, best = scanline, found = 0;
	uint8_t visit[64] = {0};
	while (!visit[link]) {
		if (moword(offset + link + 0x40) == 0xFFFF) {
			int data = moword(offset + link), vsize = (data & 15) + 1;
			int ypos = (256 - (data >> 5) - vsize * 8 - 1) & 0x1FF;
			found = 1;
			if (best <= scanline) { if ((ypos <= scanline && ypos < best) || ypos > scanline) best = ypos; }
			else if (ypos < best) best = ypos;
		}
		visit[link] = 1;
		link = moword(offset + link + 0xC0) & 0x3F;
	}
	if (!found) best = -1;
	if (best != next_timer) {
		next_timer = best;
		if (best == -1) t3_line = -1;
		else {
			/* screen time_until_pos(best): later in this frame, else next one */
			t3_line = best;
			t3_frame = (best > scanline || (best == scanline && 0 && at_line_start)) ? frame : frame + 1;
			if (scanline >= 262) t3_frame = frame + 1;
		}
	}
}

/* slapstic 110 (103-110 family) ------------------------------------------ */
enum { IDLE, ACTIVE, ALT_VALID, ALT_SELECT, ALT_COMMIT, BIT_LOAD, BIT_ODD, BIT_EVEN };
static int st = IDLE, loaded;
static long nswitch = 0; static struct { uint32_t pc; int bank; long n; } sw[256]; static int nsw = 0;
static void change(int b, const char *how)
{
	int i;
	for (i = 0; i < nsw; i++) if (sw[i].pc == PPC() && sw[i].bank == b) break;
	if (i == nsw && nsw < 256) { sw[nsw].pc = PPC(); sw[nsw].bank = b; sw[nsw++].n = 0; if (verbose) printf("frame %ld: slapstic bank %d (was %d) %s, pc %05x\n", frame, b, bank, how, PPC()); }
	if (i < 256) sw[i].n++;
	nswitch++; bank = b; st = IDLE;
}
static void slapstic(uint32_t a)
{
	int in = (a & ~0x7FFFu) == 0x80000;
	uint32_t o = (a >> 1) & 0x3FFF;
	if (!in && a < 0x30000) return;		/* opcode fetches: see the instruction hook */
	if (in && o == 0) { st = ACTIVE; return; }
	switch (st) {
	case IDLE: return;
	case ACTIVE:
		if (in && o == 0x40) change(0, "direct");
		else if (in && o == 0x50) change(1, "direct");
		else if (in && o == 0x60) change(2, "direct");
		else if (in && o == 0x70) change(3, "direct");
		else if ((o & 0x7F) == 0x2D) st = ALT_VALID;
		else if (in && (o & 0x3FF0) == 0x34C0) st = BIT_LOAD;
		break;
	case ALT_VALID: st = (in && o == 0x3D14) ? ALT_SELECT : ACTIVE; break;
	case ALT_SELECT: if (in && (o & 0x3FFC) == 0x3D24) { loaded = o & 3; st = ALT_COMMIT; } else st = ACTIVE; break;
	case ALT_COMMIT: if (in && (o & 0x3FCF) == 0x40) change(loaded, "alt"); break;
	case BIT_LOAD: if (in && (o & 0x3FCF) == 0x40) { loaded = bank; st = BIT_ODD; } break;
	case BIT_ODD: case BIT_EVEN: {
		int odd = st == BIT_ODD, nx = odd ? BIT_EVEN : BIT_ODD;
		if (!in) break;
		uint32_t m = o & 0x3FF3;
		if (m >= 0x34C0 && m <= 0x34C3) {
			int v = m - 0x34C0;
			if (!odd) v ^= 3;
			switch (v) { case 0: loaded &= ~1; break; case 1: loaded |= 1; break; case 2: loaded &= ~2; break; case 3: loaded |= 2; break; }
			st = nx;
		} else if ((o & 0x3FF8) == 0x34D0) change(loaded, "bitwise");
		break; }
	}
}

/* bank select (0x860001) -------------------------------------------------- */
static void bankselect_w(uint8_t v)
{
	uint8_t diff = bankselect ^ v;
	if (diff & 0x80) {
		int run = v >> 7;
		if (!run) { ml_pending = 0; irq6 = 0; upd_irq(); }
		if (run && !sreset) { fake6502_reset(&s65); s_nmi = 0; }
		sreset = run;
		if (verbose) printf("frame %ld: sound cpu %s pc %05x\n", frame, run ? "running" : "reset", PPC());
	}
	bankselect = v;
	update_timers(line, 0);
}

/* 68010 bus -------------------------------------------------------------- */
static int nbad = 0, fetching = 0;
static void bad(uint32_t a, const char *k) { if (nbad++ < 40) printf("frame %ld: unmapped %s %06x pc %05x\n", frame, k, a, PPC()); }
static uint16_t rd16(uint32_t a)
{
	a &= 0xFFFFFE;
	if (!fetching) slapstic(a);
	if (a < 0x100 && !fetching && frame > 5 && getenv("ROMW")) printf("ROMW r %05x pc %05x\n", a, PPC());
	if (a < 0x80000) return rom[a] << 8 | rom[a + 1];
	if (a >= 0x82000 && a < 0x88000 && a != 0x87a28 && a != 0x86984 && frame > 60 && !fetching) { static int n = 0; if (n++ < 10) printf("frame %ld: slapstic mirror read %05x pc %05x\n", frame, a, PPC()); }
	if (a < 0x88000) { uint8_t *p = rom + 0x80000 + bank * 0x2000 + (a & 0x1FFE); return p[0] << 8 | p[1]; }
	if (a >= 0x400000 && a < 0x402000) { uint8_t *p = ram + (a & 0x1FFE); return p[0] << 8 | p[1]; }
	if (a >= 0x900000 && a < 0xA00000) { uint8_t *p = ext + (a & 0xFFFFE); return p[0] << 8 | p[1]; }
	if (a >= 0xA00000 && a < 0xA02000) { uint8_t *p = fr.pf + (a & 0x1FFE); return p[0] << 8 | p[1]; }
	if (a >= 0xA02000 && a < 0xA03000) { uint8_t *p = fr.mo + (a & 0xFFE); return p[0] << 8 | p[1]; }
	if (a >= 0xA03000 && a < 0xA04000) { uint8_t *p = fr.alpha + (a & 0xFFE); return p[0] << 8 | p[1]; }
	if (a >= 0xB00000 && a < 0xB00800) { uint8_t *p = fr.pal + (a & 0x7FE); return p[0] << 8 | p[1]; }
	if (a >= 0xF00000 && a < 0xF00400) return 0xFF00 | eeprom[(a >> 1) & 0x1FF];
	if (a >= 0xF20000 && a < 0xF20008) {						/* trakball_r, type 1: rotated 45 degrees */
		int p = (a >> 2) & 1, w = (a >> 1) & 1;
		if (!w) { ball_cur[p][0] = ball[p][0] + ball[p][1]; ball_cur[p][1] = ball[p][0] - ball[p][1]; }
		return ball_cur[p][w];
	}
	if (a >= 0xF40000 && a < 0xF40020) {						/* adc_r */
		uint8_t v = adc_data;
		int off = (a >> 1) & 15;
		adc_ch = off & 7; adc_eoc = 0; adc_count = 2; adc_irq_en = !(off & 8); upd_irq();
		return 0xFF00 | v;
	}
	if (a >= 0xF60000 && a < 0xF60004)
		return 0xFF00 | (in_f60 & ~0xD0) | (line >= 240 ? 0 : 0x10) | (service ? 0 : 0x40) | (sl_pending ? 0x80 : 0);
	if (a == 0x2E0000) return t3off ? 0x0080 : 0;
	if (a == 0xFC0000) {
		ml_pending = 0; irq6 = 0; upd_irq();
		if (verbose > 1) printf("frame %ld: response read %02x pc %05x\n", frame, mainlatch, PPC());
		return 0xFF00 | mainlatch;
	}
	bad(a, "read"); return 0xFFFF;
}
static void wr16(uint32_t a, uint16_t v, uint16_t mask)
{
	a &= 0xFFFFFE;
	slapstic(a);
	if (a >= watch_s && a < watch_e) printf("frame %ld line %d: write %06x <- %04x & %04x pc %05x\n", frame, line, a, v, mask, PPC());
	uint8_t *p = NULL;
	if (a >= 0x400000 && a < 0x402000) p = ram + (a & 0x1FFE);
	else if (a >= 0x900000 && a < 0xA00000) p = ext + (a & 0xFFFFE);
	else if (a >= 0xA00000 && a < 0xA02000) p = fr.pf + (a & 0x1FFE);
	else if (a >= 0xA03000 && a < 0xA04000) p = fr.alpha + (a & 0xFFE);
	else if (a >= 0xB00000 && a < 0xB00800) p = fr.pal + (a & 0x7FE);
	if (p) { if (mask & 0xFF00) p[0] = v >> 8; if (mask & 0xFF) p[1] = v; return; }
	if (a >= 0xA02000 && a < 0xA03000) {			/* atarisy1_spriteram_w */
		int off = (a & 0xFFE) >> 1;
		uint16_t old = moword(off), nw = (old & ~mask) | (v & mask);
		p = fr.mo + (a & 0xFFE); p[0] = nw >> 8; p[1] = nw;
		if (old != nw && (off >> 8) == ((bankselect >> 3) & 7)) {
			if (((off & 0xC0) == 0x00 && moword(off | 0x40) == 0xFFFF) ||
			    ((off & 0xC0) == 0x40 && (nw == 0xFFFF || old == 0xFFFF)))
				update_timers(line, 0);
		}
		return;
	}
	if (a >= 0x80000 && a < 0x88000) return;		/* slapstic only */
	if (a < 0x80000 && getenv("ROMW")) printf("ROMW w %05x pc %05x\n", a, PPC());
	if (a >= 0xF00000 && a < 0xF00400) { if (ee_unlocked && (mask & 0xFF)) { eeprom[(a >> 1) & 0x1FF] = v; ee_unlocked = 0; } return; }
	if (a >= 0xF40000 && a < 0xF40020) { int off = (a >> 1) & 15; adc_ch = off & 7; adc_eoc = 0; adc_count = 2; adc_irq_en = !(off & 8); upd_irq(); return; }
	switch (a) {
	case 0x800000: xscroll = ((xscroll & ~mask) | (v & mask)) & 0x1FF; return;
	case 0x820000:
		yscroll = ((yscroll & ~mask) | (v & mask)) & 0x1FF;
		pf_counter = yscroll;		/* latched: shown on the next line */
		return;
	case 0x840000: prio_pens = (prio_pens & ~mask) | (v & mask); return;
	case 0x860000: if (mask & 0xFF) bankselect_w(v); return;
	case 0x880000: return;			/* watchdog */
	case 0x8A0000: irq4 = 0; upd_irq(); return;
	case 0x8C0000: ee_unlocked = 1; return;
	case 0xF80000: case 0xFE0000:
		if (!(mask & 0xFF)) return;
		if (verbose) printf("frame %ld: sound command %02x pc %05x\n", frame, v & 0xFF, PPC());
		nsound++;
		soundlatch = v; sl_pending = 1; s_nmi = 1; return;
	}
	bad(a, "write");
}
unsigned m68k_read_memory_8(unsigned a) { uint16_t v = rd16(a); return a & 1 ? v & 0xFF : v >> 8; }
unsigned m68k_read_memory_16(unsigned a) { return rd16(a); }
unsigned m68k_read_memory_32(unsigned a) {
	unsigned h = rd16(a), v = h << 16 | rd16(a + 2);
	if (ptrlog && a < PROG_SIZE && !executed[a & ~1] && !ptrseen[a] &&
	    ((v >= 0x100 && v < PROG_SIZE) || (v >= 0x400000 && v <= 0x402000) || (v >= 0x900000 && v < 0xB00800) || (v >= 0xF00000 && v < 0x1000000))) {
		ptrseen[a] = 1; fprintf(ptrlog, "%05x %06x %05x\n", a < 0x80000 || a >= 0x88000 ? a : 0x80000 + bank * 0x2000 + (a & 0x1FFF), v, PPC());
	}
	return v; }
unsigned m68k_read_immediate_16(unsigned a) { fetching = 1; uint16_t v = rd16(a); fetching = 0; return v; }
unsigned m68k_read_immediate_32(unsigned a) { unsigned h = m68k_read_immediate_16(a); return h << 16 | m68k_read_immediate_16(a + 2); }
unsigned m68k_read_pcrelative_8(unsigned a) { return m68k_read_memory_8(a); }
unsigned m68k_read_pcrelative_16(unsigned a) { return rd16(a); }
unsigned m68k_read_pcrelative_32(unsigned a) { return m68k_read_memory_32(a); }
unsigned m68k_read_disassembler_16(unsigned a) { return a < PROG_SIZE ? rom[a] << 8 | rom[a + 1] : 0; }
unsigned m68k_read_disassembler_32(unsigned a) { return m68k_read_disassembler_16(a) << 16 | m68k_read_disassembler_16(a + 2); }
void m68k_write_memory_8(unsigned a, unsigned v) { v &= 0xFF; wr16(a, v << 8 | v, a & 1 ? 0xFF : 0xFF00); }
void m68k_write_memory_16(unsigned a, unsigned v) { wr16(a, v, 0xFFFF); }
void m68k_write_memory_32(unsigned a, unsigned v) { wr16(a, v >> 16, 0xFFFF); wr16(a + 2, v, 0xFFFF); }

static long srhist[8]; static long srhist_n = 0;
static uint32_t brkpc = 0xFFFFFFFF; static long brk_n = 10;
/* indirect jumps (JSR/JMP (An), d(An), d(An,Xn)): targets logged for the code trace */
static int context = 6;
static uint32_t prev_pc = 0; static FILE *indlog = NULL;
static struct { uint32_t from, to; } ind[4096]; static int nind = 0;
static void log_indirect(uint32_t from, uint32_t to)
{
	for (int i = 0; i < nind; i++) if (ind[i].from == from && ind[i].to == to) return;
	if (nind < 4096) { ind[nind].from = from; ind[nind++].to = to; }
}

void your_instruction_hook_function(unsigned pc)
{
	if (pc < PROG_SIZE) executed[pc] = 1;
	/* slapstic: the 1st step of the alternate sequence is the prefetch of
	 * 0x2FF5A, while 0x2FF58 (MOVE.W (A1),(A2): 2nd & 3rd steps) is executed */
	if (pc == 0x2FF58 && st == ACTIVE) st = ALT_VALID;
	if (pc == 0x26B2A) context = prev_pc == 0x10730 ? ram[0x395] : 6;	/* palette set loaded: race / other screens */
	if (indlog && prev_pc < PROG_SIZE) {
		uint16_t op = rom[prev_pc] << 8 | rom[prev_pc + 1];
		int mode = (op >> 3) & 7;
		if (((op & 0xFFC0) == 0x4E80 || (op & 0xFFC0) == 0x4EC0) && (mode == 2 || mode == 5 || mode == 6)) log_indirect(prev_pc, pc);
	}
	prev_pc = pc;
	{ static uint32_t h[64]; static int n; h[n++ & 63] = pc; if (pc == brkpc && brk_n > 0 && getenv("HIST")) for (int i = 0; i < 64; i++) printf("%05x ", h[(n + i) & 63]); }
	if (pc == brkpc && brk_n-- > 0) {
		printf("frame %ld line %d break %05x:", frame, line, pc);
		for (int i = 0; i < 16; i++) printf(" %s%d=%x", i < 8 ? "D" : "A", i & 7, m68k_get_reg(NULL, M68K_REG_D0 + i));
		printf("\n");
	}
}

/* 6502 bus (sound_ext_map) ------------------------------------------------ */
static uint32_t lfsr = 0x1234567;
static uint8_t ym_addr, ym_reg[256]; static int ym_flags = 0; static long ym_ta = 0, ym_tb = 0;	/* timers in 6502 cycles */
static uint8_t via[16];
static int ym_irq(void) { return ((ym_flags & 1) && (ym_reg[0x14] & 4)) || ((ym_flags & 2) && (ym_reg[0x14] & 8)); }
static int ta_period(void) { return 32 * (1024 - (ym_reg[0x10] << 2 | (ym_reg[0x11] & 3))); }
static int tb_period(void) { return 512 * (256 - ym_reg[0x12]); }
uint8_t fake6502_mem_read(fake6502_context *c, uint16_t a)
{
	if (a >= 0x4000) return srom[a];
	a &= ~0x2000;
	if (a < 0x1000) return sram[a];
	if (a < 0x1800) {		/* VIA 6522 */
		switch (a & 15) {
		case 0: return (via[0] & via[2]) | (0x08 & ~via[2]);	/* TMS5220 ready, no interrupt */
		case 1: case 15: return (via[1] & via[3]) | (0x00 & ~via[3]);
		default: return via[a & 15];
		}
	}
	switch (a & 0x1870) {
	case 0x1800: return ym_flags;						/* YM2151 status, never busy */
	case 0x1810: sl_pending = 0; return soundlatch;
	case 0x1820: {
		uint8_t v = (in_coin & 7) | (sl_pending ? 8 : 0) | (ml_pending ? 0x10 : 0) | 0x80;
		if (service) v ^= 0x80;
		return v; }
	case 0x1870: if ((a & 15) == 10) { lfsr = lfsr * 1103515245 + 12345; return lfsr >> 16; } return 0xFF;
	}
	return 0xFF;
}
void fake6502_mem_write(fake6502_context *c, uint16_t a, uint8_t v)
{
	if (a >= 0x4000) return;
	a &= ~0x2000;
	if (a < 0x1000) { sram[a] = v; return; }
	if (a < 0x1800) { via[a & 15] = v; return; }
	if (chiplog && (a & 0x1870) != 0x1810) fprintf(chiplog, "%ld %d %04x %02x\n", frame, line, a, v);
	switch (a & 0x1870) {
	case 0x1800:
		if (!(a & 1)) ym_addr = v;
		else {
			ym_reg[ym_addr] = v;
			if (ym_addr == 0x14) {
				if (v & 0x10) ym_flags &= ~1;
				if (v & 0x20) ym_flags &= ~2;
				if ((v & 1) && !ym_ta) ym_ta = ta_period();
				if (!(v & 1)) ym_ta = 0;
				if ((v & 2) && !ym_tb) ym_tb = tb_period();
				if (!(v & 2)) ym_tb = 0;
			}
		}
		break;
	case 0x1810: mainlatch = v; ml_pending = 1; irq6 = 1; upd_irq(); m68k_end_timeslice(); break;
	case 0x1820: break;		/* LS259: YM reset, LEDs, coin counters */
	}
}
static void ym_clock(long n)
{
	if (ym_ta && (ym_ta -= n) <= 0) { ym_flags |= 1; ym_ta += ta_period(); }
	if (ym_tb && (ym_tb -= n) <= 0) { ym_flags |= 2; ym_tb += tb_period(); }
}

/* inputs: script lines "frame duration name" ------------------------------
 * names: c1 c2 c3 (coins), service, start1, start2,
 * a:dx:dy (player 1 ball movement per frame, screen axes), b:dx:dy (player 2) */
static struct { long f, d; char n[24]; } keys[65536]; static int nkeys = 0;
static void inputs(void)
{
	in_coin = 7; in_f60 = 0xFF; service = 0; pedal = 0;
	for (int i = 0; i < nkeys; i++) {
		if (frame < keys[i].f || frame >= keys[i].f + keys[i].d) continue;
		char *n = keys[i].n;
		if (n[0] == 'c') in_coin &= ~(1 << (n[1] - '1'));
		else if (!strcmp(n, "service")) service = 1;
		else if (!strcmp(n, "start1")) in_f60 &= ~1;
		else if (!strcmp(n, "start2")) in_f60 &= ~2;
		else if (n[0] == '!') { unsigned a, v; if (sscanf(n + 1, "%x:%x", &a, &v) == 2) ram[a & 0x1FFF] = v; }	/* !address:byte: program RAM */
		else if (n[0] == 'w') {		/* w:x:y:z : marble 1 put there (hex) */
			int x, y, z;
			if (sscanf(n + 2, "%x:%x:%x", &x, &y, &z) == 3) {
				ram[0x24] = x >> 8; ram[0x25] = x; ram[0x28] = y >> 8; ram[0x29] = y; ram[0x2C] = z >> 8; ram[0x2D] = z; memset(ram + 0x18, 0, 12);
			}
		}
		else if ((n[0] == 'a' || n[0] == 'b') && n[1] == ':') {
			int dx, dy;
			if (sscanf(n + 2, "%d:%d", &dx, &dy) == 2) { ball[n[0] - 'a'][0] -= dx; ball[n[0] - 'a'][1] += dy; }
		}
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
	for (int i = 0; i < size; i++) { rom[addr + 2 * i] = h[i]; rom[addr + 2 * i + 1] = l[i]; }
}

static struct { long f, d; uint32_t a; int v; } pokes[64]; static int npk = 0;

/* auto player (-explore from outprefix [secs per race]): each map cell (8x8
 * units) reached by the marble keeps a paused copy of the process (fork);
 * the least visited cells are restarted with random ball movements until the
 * race is finished, then the same with the next race. Writes the input script
 * of each race. */
#include <unistd.h>
#include <sys/wait.h>
#include <sys/mman.h>
#include <semaphore.h>
#include <signal.h>
#include <time.h>
static long ex_from = -1; static const char *ex_pre;
static int RW(int a) { return ram[a] << 8 | ram[a + 1]; }
#define NC 4096
static struct ex_sh { sem_t done, go[NC]; int used[NC], visits[NC], order[NC], n, stop, goal; long steps; } *sh;
static struct { long f; int d, dx, dy; } hist_in[20000]; static int nhist = 0;
static uint32_t ex_seed = 12345;
static uint32_t rnd(void) { ex_seed ^= ex_seed << 13; ex_seed ^= ex_seed >> 17; ex_seed ^= ex_seed << 5; return ex_seed; }
static int ex_mode = 0, ex_dx, ex_dy, ex_left, ex_chunk, ex_race; static long ex_next;	/* 0 off, 1 wait race, 2 worker */
static int ex_cell(void)
{
	int x = RW(0x24) >> 3, y = RW(0x28) >> 3, z = (int16_t)(RW(0x2C) - 0x3E00) >> 6;
	return ((x * 97 + y * 6151 + z * 389) & 0x7FFFFFFF) % 4093;
}
static void ex_pick(void)
{
	static const int8_t dir[16][2] = {{8,0},{7,3},{6,6},{3,7},{0,8},{-3,7},{-6,6},{-7,3},{-8,0},{-7,-3},{-6,-6},{-3,-7},{0,-8},{3,-7},{6,-6},{7,-3}};
	int k = rnd() & 15, m = 2 + rnd() % 16, d = 4 + rnd() % 24;
	if (rnd() % 6 == 0) m = 0;
	ex_dx = dir[k][0] * m / 8; ex_dy = dir[k][1] * m / 8; ex_next = frame + d;
	if (nhist < 20000) { hist_in[nhist].f = frame; hist_in[nhist].d = d; hist_in[nhist].dx = ex_dx; hist_in[nhist++].dy = ex_dy; }
}
/* the calling process becomes the snapshot of cell c; returns in the workers */
static void ex_snapshot(int c)
{
	for (;;) {
		while (sem_wait(&sh->go[c])) {}
		if (sh->stop) _exit(0);
		int v = sh->visits[c];
		if (!fork()) { ex_seed = (c * 7919 + v * 104729 + 1) * 2654435761u | 1; for (int i = 0; i < 5; i++) rnd(); ex_left = 4 + rnd() % 10; ex_pick(); return; }
	}
}
static void ex_race_start(void)
{
	pid_t root;
	sh = mmap(NULL, sizeof *sh, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	memset(sh, 0, sizeof *sh); sem_init(&sh->done, 1, 0); for (int i = 0; i < NC; i++) sem_init(&sh->go[i], 1, 0);
	ex_race = RW(0x394); signal(SIGCHLD, SIG_IGN);
	int c = ex_cell(); sh->used[c] = 1; sh->order[c] = sh->n++;
	fflush(NULL); root = fork();
	if (!root) { ex_mode = 2; ex_snapshot(c); return; }
	/* master */
	int busy = 0; time_t t0 = time(NULL); uint32_t r = 99 + ex_race;
	while (!sh->goal && time(NULL) - t0 < 400) {
		if (busy < 2) {
			double best = 1e30; int bi = c;
			for (int i = 0; i < NC; i++) if (sh->used[i] == 1) {
				r ^= r << 13; r ^= r >> 17; r ^= r << 5;
				double v = (sh->visits[i] + 0.3 + (r % 1000) / 1000.0) * (1 + (sh->n - sh->order[i]) / 60.0);
				if (v < best) { best = v; bi = i; }
			}
			sh->visits[bi]++; sem_post(&sh->go[bi]); busy++; sh->steps++;
		} else { while (sem_wait(&sh->done)) {} busy--; }
	}
	printf("race %d: %s, %ld runs, %d cells, %ld s\n", ex_race, sh->goal ? "finished" : "NOT finished", sh->steps, sh->n, (long)(time(NULL) - t0)); fflush(stdout);
	sh->stop = 1; for (int i = 0; i < NC; i++) sem_post(&sh->go[i]);
	while (sh->goal == 1) usleep(100000);	/* the winner goes on with the next race */
	_exit(0);
}
static void ex_frame(void)
{
	if (ex_from < 0 || frame < ex_from) return;
	if (ex_mode == 0) ex_mode = 1;
	int st = RW(0x390), al = RW(0x18 + 0x1C) != 0x0400;
	if (ex_mode == 1) {
		if (st == 0 && RW(0x394) != ex_race - 1 && al) ex_race_start();
		else if (st == 1 || st == 4) { sh->goal = 2; _exit(0); }
		return;
	}
	if (st == 2 || st == 3 || RW(0x394) != ex_race) {	/* race finished */
		if (__sync_bool_compare_and_swap(&sh->goal, 0, 1)) {
			char fn[300]; snprintf(fn, sizeof fn, "%s%d.txt", ex_pre, ex_race);
			FILE *f = fopen(fn, "w"); for (int i = 0; i < nhist; i++) fprintf(f, "%ld %d a:%d:%d\n", hist_in[i].f, hist_in[i].d, hist_in[i].dx, hist_in[i].dy); fclose(f);
			printf("race %d done at frame %ld\n", ex_race, frame); fflush(stdout);
			sem_post(&sh->done); struct ex_sh *o = sh;
			if (fork()) _exit(0);
			o->goal = 1; ex_mode = 1; ex_dx = ex_dy = 0; ex_race = RW(0x394) == ex_race ? ex_race + 1 : RW(0x394) + 1; return;
		}
		sem_post(&sh->done); _exit(0);
	}
	if (!al || sh->goal) { sem_post(&sh->done); _exit(0); }
	if (frame >= ex_next) {
		int c = ex_cell();
		if (__sync_bool_compare_and_swap(&sh->used[c], 0, 2)) {
			if (fork()) { sh->order[c] = __sync_fetch_and_add(&sh->n, 1); sh->used[c] = 1; ex_snapshot(c); }
			else { ex_seed ^= c * 31337 + 5; if (!ex_seed) ex_seed = 1; if (++ex_left > 16) ex_left = 16; ex_pick(); }
		} else {
			if (--ex_left <= 0) { sem_post(&sh->done); _exit(0); }
			ex_pick();
		}
	}
	ball[0][0] -= ex_dx; ball[0][1] += ex_dy;
}
int main(int argc, char **argv)
{
	const char *execfn = NULL;
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-frames")) nb_frames = atol(argv[++i]);
		else if (!strcmp(argv[i], "-v")) verbose++;
		else if (!strcmp(argv[i], "-explore")) { ex_from = atol(argv[++i]); ex_pre = argv[++i]; }
		else if (!strcmp(argv[i], "-dump")) dump_every = atoi(argv[++i]);
		else if (!strcmp(argv[i], "-shot")) shot_every = atoi(argv[++i]);
		else if (!strcmp(argv[i], "-layers")) shot_layers = atoi(argv[++i]);
		else if (!strcmp(argv[i], "-out")) outdir = argv[++i];
		else if (!strcmp(argv[i], "-roms")) romdir = argv[++i];
		else if (!strcmp(argv[i], "-exec")) execfn = argv[++i];
		else if (!strcmp(argv[i], "-break")) brkpc = strtoul(argv[++i], 0, 16);
		else if (!strcmp(argv[i], "-breakn")) brk_n = atol(argv[++i]);
		else if (!strcmp(argv[i], "-ptrlog")) ptrlog = fopen(argv[++i], "a");
		else if (!strcmp(argv[i], "-indlog")) indlog = fopen(argv[++i], "a");
		else if (!strcmp(argv[i], "-chiplog")) chiplog = fopen(argv[++i], "w");
		else if (!strcmp(argv[i], "-poke")) { pokes[npk].f = atol(argv[++i]); pokes[npk].d = atol(argv[++i]); pokes[npk].a = strtoul(argv[++i], 0, 16); pokes[npk++].v = strtoul(argv[++i], 0, 16); }	/* frame duration address byte */
		else if (!strcmp(argv[i], "-watch")) { watch_s = strtoul(argv[++i], 0, 16); watch_e = strtoul(argv[++i], 0, 16); }
		else if (!strcmp(argv[i], "-eeprom")) { FILE *f = fopen(argv[++i], "rb"); if (f) { fread(eeprom, 1, 512, f); fclose(f); } else memset(eeprom, 0xFF, 512); }
		else if (!strcmp(argv[i], "-input")) {
			FILE *f = fopen(argv[++i], "r"); char l[128];
			while (f && nkeys < 65535 && fgets(l, sizeof l, f)) if (sscanf(l, "%ld %ld %23s", &keys[nkeys].f, &keys[nkeys].d, keys[nkeys].n) == 3) nkeys++;
		}
		else { fprintf(stderr, "unknown arg %s\n", argv[i]); return 1; }
	}
	if (!memcmp(eeprom, "\0\0\0\0\0\0\0\0", 8)) memset(eeprom, 0xFF, 512);
	memset(rom, 0xFF, sizeof rom);
	load_prog("136032.205.l13", "136032.206.l12", 0x00000, 0x4000);		/* BIOS (TTL rev 2) */
	load_prog("136033.623", "136033.624", 0x10000, 0x4000);
	load_prog("136033.625", "136033.626", 0x18000, 0x4000);
	load_prog("136033.627", "136033.628", 0x20000, 0x4000);
	load_prog("136033.229", "136033.630", 0x28000, 0x4000);
	load_prog("136033.107", "136033.108", 0x80000, 0x4000);	/* slapstic banks */
	load("136033.421", srom + 0x8000, 0x4000);
	load("136033.422", srom + 0xC000, 0x4000);
	if (!video_load(romdir)) printf("no alpha ROM (136032.104.f5): no alphanumerics in the screenshots\n");
	m68k_init(); m68k_set_cpu_type(M68K_CPU_TYPE_68010); m68k_pulse_reset();
	bankselect_w(0);			/* machine_reset: sound CPU in reset */
	for (frame = 0; frame < nb_frames; frame++) {
		inputs();
		ex_frame();
		for (int i = 0; i < npk; i++) if (frame >= pokes[i].f && frame < pokes[i].f + pokes[i].d) { if (pokes[i].a >= 0x400000) ram[pokes[i].a & 0x1FFF] = pokes[i].v; else rom[pokes[i].a] = pokes[i].v; }
		for (line = 0; line < 262; line++) {
			if (getenv("PCS") && frame >= atol(getenv("PCS")) && line % 40 == 0) printf("PCS %ld %d %05x\n", frame, line, PPC());
			/* line start events */
			if (line == 0) pf_counter = yscroll;
			if (t3off) { t3off = 0; irq3 = 0; upd_irq(); }
			if (t3_line == line && t3_frame == frame) {
				t3off = 1; irq3 = 1; upd_irq(); nint3++;
				next_timer = -1; t3_line = -1;
				update_timers(line, 1);
			}
			if (line == 240) { irq4 = 1; upd_irq(); }
			if (adc_count && --adc_count == 0) { adc_data = adc_ch == 2 ? pedal : 0; adc_eoc = 1; upd_irq(); }
			if (line < 240) {
				fr.xscroll[line] = xscroll; fr.pfrow[line] = pf_counter & 511;
				fr.bank[line] = bankselect; fr.prio[line] = prio_pens;
			}
			pf_counter++;
			for (int k = 0; k < 4; k++) {
				if (frame > 400) srhist[(m68k_get_reg(NULL, M68K_REG_SR) >> 8) & 7]++;
				m68k_execute(114);
				if (sreset) {
					s_cycles = s65.emu.clockticks;
					while (s65.emu.clockticks - s_cycles < 28) {
						long t0 = s65.emu.clockticks;
						if (s_nmi) { s_nmi = 0; fake6502_nmi(&s65); }
						else if (ym_irq()) fake6502_irq(&s65);
						fake6502_step(&s65);
						ym_clock(s65.emu.clockticks - t0);
					}
				}
			}
			if (line == 239) {		/* screen update before vblank: video RAM at this point */
				char fn[600];
				if (shot_every && frame % shot_every == 0) {
					snprintf(fn, sizeof fn, "%s/f%06ld.ppm", outdir, frame);
					video_shot(fn, &fr, shot_layers);
					snprintf(fn, sizeof fn, "%s/pf%06ld.ppm", outdir, frame); video_pfmap(fn, &fr);
				}
				if (dump_every && frame % dump_every == 0) {
					snprintf(fn, sizeof fn, "%s/f%06ld.bin", outdir, frame);
					FILE *f = fopen(fn, "wb");
					fwrite(ram, 1, sizeof ram, f); fwrite(&fr, 1, sizeof fr, f); fputc(context, f); fclose(f);
				}
			}
		}
	}
	if (execfn) { FILE *f = fopen(execfn, "ab"); for (int i = 0; i < PROG_SIZE; i += 2) if (executed[i]) fprintf(f, "%05x\n", i); fclose(f); }
	if (indlog) for (int i = 0; i < nind; i++) fprintf(indlog, "%05x %05x\n", ind[i].from, ind[i].to);
	{ char fn[600]; snprintf(fn, sizeof fn, "%s/eeprom.bin", outdir); FILE *f = fopen(fn, "wb"); if (f) { fwrite(eeprom, 1, 512, f); fclose(f); } }
	printf("%ld frames, %d unmapped accesses, %ld bank switches, %ld int3, %ld sound commands, pc %05x\n", frame, nbad, nswitch, nint3, nsound, PPC());
	printf("SR mask histogram:"); for (int i = 0; i < 8; i++) printf(" %d:%ld", i, srhist[i]); printf("\n");
	for (int i = 0; i < nsw; i++) printf("  bank %d at pc %05x x%ld\n", sw[i].bank, sw[i].pc, sw[i].n);
	return 0;
}
