/*
 * amigasim: functional test bench for the Marble Madness Amiga build
 *
 * NOT an Amiga emulator: just enough of the custom chips to run the real
 * program (amiga.68k + marble.68k, linked as an ELF by link_amiga.ld)
 * on Musashi (68020) and look at the result:
 * - WHDLoad resload: table of ILLEGAL+RTS slots, handled by the C side
 * - blitter: functional (ascending mode), done instantly when BLTSIZE is
 *   written, then the blitter interrupt is raised
 * - copper: MOVE/WAIT, run twice per line (before the line: waits up to
 *   h=0x10, after the line: up to h=0xE2), intreq writes raise interrupts
 * - bitplanes: DDFSTRT/DDFSTOP, FMODE (fetch width), BPLCON1 (AGA delay),
 *   modulos, 1-8 planes, AGA colors (24 bit with LOCT, banks), EHB
 * - sprites: AGA 64 pixel wide (FMODE bits 2-3 = 3), ESPRM/OSPRM, sprites
 *   lost to an early bitplane fetch (DDFSTRT 0x30: 7, 0x28: 5-7)
 * - inputs: same scripts as arcsim (-input): mouse counters, keyboard table
 * frames are written as PPM files (336x240): aNNNNN.ppm: Amiga display,
 * rNNNNN.ppm: reference picture (video.c, same as MAME) of the arcade state
 * that was drawn, and the number of different pixels is printed
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "m68k.h"
#include "video.h"

#define CHIP_SIZE 0x200000
#define CHIP_LOAD 0x88000
#define FAST_BASE 0x01000000
#define FAST_SIZE 0x01000000
#define RESLOAD 0x01F00000
#define W_OUT 336
#define H_OUT 240
static uint8_t *chip, *fast;
static uint16_t custom[256];
static uint16_t intena, intreq, dmacon;
static int line = 0;
static long frame = 0, nb_frames = 100;
static int stop_request = 0;
static const char *romdir, *datadir, *outdir = "aframes";
static int save_every = 10, first_line = 0x34, nb_lines = 312;	/* env NTSC=1: 262 lines, 60 Hz */
static uint32_t last_pcs[32];
static int lpi = 0;
static long blits = 0;
static int mouse[2][2], lmb = 0, rmb = 0;

static uint8_t *ptr(uint32_t a, int *ok)
{
	*ok = 1;
	if (a < CHIP_SIZE) return chip + a;
	if (a >= FAST_BASE && a < FAST_BASE + FAST_SIZE) return fast + (a - FAST_BASE);
	*ok = 0;
	return NULL;
}

static void update_irq(void)
{
	int level = 0;
	uint16_t act = intena & intreq;
	if (intena & 0x4000) {
		if (act & 0x0007) level = 1;
		if (act & 0x0008) level = 2;
		if (act & 0x0070) level = 3;
		if (act & 0x0780) level = 4;
		if (act & 0x1800) level = 5;
		if (act & 0x2000) level = 6;
	}
	m68k_set_irq(level);
	m68k_end_timeslice();
}

/* CIA-B: timers (A: continuous, B: one shot), interrupt level 6 */
static uint16_t cb_latch[2]; static double cb_cnt[2]; static uint8_t cb_cr[2], cb_icr, cb_mask; static long cb_irqs = 0;
static void ciab_write(uint32_t a, uint8_t v)
{
	switch ((a >> 8) & 15) {
	case 4: cb_latch[0] = (cb_latch[0] & 0xFF00) | v; break;
	case 5: cb_latch[0] = (cb_latch[0] & 0xFF) | v << 8; if (!(cb_cr[0] & 1)) cb_cnt[0] = cb_latch[0]; break;
	case 6: cb_latch[1] = (cb_latch[1] & 0xFF00) | v; break;
	case 7: cb_latch[1] = (cb_latch[1] & 0xFF) | v << 8; if (!(cb_cr[1] & 1)) cb_cnt[1] = cb_latch[1]; break;
	case 13: if (v & 0x80) cb_mask |= v & 0x1F; else cb_mask &= ~v; break;
	case 14: case 15: { int t = ((a >> 8) & 15) - 14; if (v & 0x10) cb_cnt[t] = cb_latch[t]; cb_cr[t] = v & ~0x10; break; }
	}
}
static uint8_t ciab_read(uint32_t a)
{
	if (((a >> 8) & 15) == 13) { uint8_t v = cb_icr; if (v & cb_mask) v |= 0x80; cb_icr = 0; return v; }
	return 0;
}
static void ciab_line(void)
{
	for (int t = 0; t < 2; t++) if (cb_cr[t] & 1) {
		cb_cnt[t] -= 45.4;
		if (cb_cnt[t] <= 0) {
			cb_icr |= 1 << t;
			if (cb_cr[t] & 8) cb_cr[t] &= ~1; else cb_cnt[t] += cb_latch[t] ? cb_latch[t] : 1;
			if (cb_mask & (1 << t)) { cb_irqs++; intreq |= 0x2000; update_irq(); }
		}
	}
}
static uint32_t creg32(int r);
/* Paula: 2 samples per line (31250 Hz), written to the file AUDIO=... (16 bits, mono) */
static struct { int on; uint32_t p; int left, vol, half; double ph; int8_t cur; } au[4];
static FILE *au_f; static long au_bad = 0;
static void au_fetch(int c)
{
	if (au[c].half) { au[c].cur = chip[(au[c].p + 1) & (CHIP_SIZE - 1)]; au[c].half = 0; au[c].p += 2; au[c].left--; return; }
	if (au[c].left <= 0) { au[c].p = creg32(0xA0 + 16 * c); au[c].left = custom[(0xA4 + 16 * c) >> 1]; if (!au[c].left) au[c].left = 65536; if (au[c].p >= CHIP_SIZE) au_bad++; intreq |= 0x80 << c; }
	au[c].cur = chip[au[c].p & (CHIP_SIZE - 1)]; au[c].half = 1;
}
static void paula_line(void)
{
	for (int k = 0; k < 2; k++) {
		int m = 0;
		for (int c = 0; c < 4; c++) {
			int on = (dmacon & 0x200) && (dmacon & (1 << c));
			if (on && !au[c].on) { au[c].left = 0; au[c].half = 0; au[c].ph = 0; au_fetch(c); }
			au[c].on = on; if (!on) continue;
			int per = custom[(0xA6 + 16 * c) >> 1], vol = custom[(0xA8 + 16 * c) >> 1] & 127; if (vol > 64) vol = 64; if (per < 113) per = 113;
			au[c].ph += 113.75; while (au[c].ph >= per) { au[c].ph -= per; au_fetch(c); }
			m += au[c].cur * vol;
		}
		if (au_f) { int16_t o = m; fwrite(&o, 2, 1, au_f); }
	}
}
static uint16_t cread16(uint32_t a)
{
	switch (a & 0x1FE) {
	case 0x002: return dmacon & 0x7FFF;			/* dmaconr (never busy) */
	case 0x004: return (line >> 8) & 1;			/* vposr */
	case 0x006: return ((line & 0xFF) << 8);		/* vhposr */
	case 0x00A: case 0x00C: { int p = ((a & 0x1FE) - 0xA) >> 1; return (mouse[p][1] & 0xFF) << 8 | (mouse[p][0] & 0xFF); }	/* joy0dat, joy1dat */
	case 0x016: return rmb ? 0xFBFF : 0xFFFF;			/* potinp */
	case 0x01C: return intena;
	case 0x01E: return intreq;
	default: return custom[(a & 0x1FE) >> 1];
	}
}

static void do_blit(void);

static void cwrite16(uint32_t a, uint16_t v)
{
	int r = (a & 0x1FE);
	custom[r >> 1] = v;
	switch (r) {
	case 0x096: if (v & 0x8000) dmacon |= v & 0x7FFF; else dmacon &= ~v; break;
	case 0x09A: if (v & 0x8000) intena |= v & 0x7FFF; else intena &= ~v; update_irq(); break;
	case 0x09C: if (v & 0x8000) intreq |= v & 0x7FFF; else intreq &= ~v; update_irq(); break;
	case 0x058: do_blit(); break;
	}
}

static uint32_t creg32(int r) { return ((uint32_t)custom[r >> 1] << 16) | custom[(r >> 1) + 1]; }

static uint16_t rd16(uint32_t a)
{
	int ok; uint8_t *p = ptr(a & ~1u, &ok);
	return ok ? (p[0] << 8) | p[1] : 0;
}
static void wr16(uint32_t a, uint16_t v)
{
	int ok; uint8_t *p = ptr(a & ~1u, &ok);
	if (ok) { p[0] = v >> 8; p[1] = v; }
}

/* functional blitter, ascending mode */
static long blit_words = 0;
static void do_blit(void)
{
	uint16_t con0 = custom[0x40 >> 1], con1 = custom[0x42 >> 1];
	uint16_t size = custom[0x58 >> 1];
	int h = size >> 6, w = size & 63;
	if (!h) h = 1024;
	if (!w) w = 64;
	if (con1 & 1) { printf("line mode not supported\n"); return; }
	if (con1 & 2) { printf("descending mode not supported\n"); return; }
	int ash = con0 >> 12, bsh = con1 >> 12, mt = con0 & 0xFF;
	int usea = con0 & 0x800, useb = con0 & 0x400, usec = con0 & 0x200, used = con0 & 0x100;
	uint32_t apt = creg32(0x50) & ~1u, bpt = creg32(0x4C) & ~1u, cpt = creg32(0x48) & ~1u, dpt = creg32(0x54) & ~1u;
	int16_t amod = custom[0x64 >> 1], bmod = custom[0x62 >> 1], cmod = custom[0x60 >> 1], dmod = custom[0x66 >> 1];
	uint16_t afwm = custom[0x44 >> 1], alwm = custom[0x46 >> 1];
	uint16_t adat = custom[0x74 >> 1], bdat = custom[0x72 >> 1], cdat = custom[0x70 >> 1];
	uint16_t aprev = 0, bprev = 0;
	if ((usea && apt >= CHIP_SIZE) || (useb && bpt >= CHIP_SIZE) || (usec && cpt >= CHIP_SIZE) || (used && dpt >= CHIP_SIZE))
		printf("frame %ld: blit outside chip memory A %x B %x C %x D %x\n", frame, apt, bpt, cpt, dpt);
	blits++;
	blit_words += h * w;
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			uint16_t a = usea ? rd16(apt) : adat;
			if (usea) apt += 2;
			uint16_t b = useb ? rd16(bpt) : bdat;
			if (useb) bpt += 2;
			uint16_t c = usec ? rd16(cpt) : cdat;
			if (usec) cpt += 2;
			uint16_t am = a;
			if (x == 0) am &= afwm;
			if (x == w - 1) am &= alwm;
			uint16_t as = (uint16_t)((((uint32_t)aprev << 16) | am) >> ash);
			uint16_t bs = (uint16_t)((((uint32_t)bprev << 16) | b) >> bsh);
			aprev = am; bprev = b;
			uint16_t d = 0;
			for (int bit = 0; bit < 8; bit++) {
				if (!(mt & (1 << bit))) continue;
				uint16_t t = 0xFFFF;
				t &= (bit & 4) ? as : ~as;
				t &= (bit & 2) ? bs : ~bs;
				t &= (bit & 1) ? c : ~c;
				d |= t;
			}
			if (used) { wr16(dpt, d); dpt += 2; }
		}
		if (usea) apt += amod;
		if (useb) bpt += bmod;
		if (usec) cpt += cmod;
		if (used) dpt += dmod;
	}
	custom[0x50 >> 1] = apt >> 16; custom[0x52 >> 1] = apt;
	custom[0x4C >> 1] = bpt >> 16; custom[0x4E >> 1] = bpt;
	custom[0x48 >> 1] = cpt >> 16; custom[0x4A >> 1] = cpt;
	custom[0x54 >> 1] = dpt >> 16; custom[0x56 >> 1] = dpt;
	intreq |= 0x40;
	update_irq();
}

/* memory interface */
static int bad = 0;
/* resload_Protectxxx: like the MMU, CPU only. Reported, then the program stops */
static struct { uint32_t s, e; int w; } prot[8]; static int nprot = 0;
static void check_protected(uint32_t a, int sz, int write)
{
	for (int i = 0; i < nprot; i++) if (a + sz > prot[i].s && a < prot[i].e && (write || !prot[i].w)) {
		printf("frame %ld: bad %s, PROTECTED %08x pc=%08x\n", frame, write ? "write" : "read", a, m68k_get_reg(NULL, M68K_REG_PPC));
		stop_request = 1; m68k_end_timeslice(); return;
	}
}
static int lowtrap = 0;	/* env LOWTRAP=1: the CPU can't use the chip memory below the program (ROM in fast memory) */
static uint32_t rd(uint32_t a, int sz)
{
	if (a >= 0xDFF000 && a < 0xE00000) {
		if (sz == 4) return ((uint32_t)cread16(a) << 16) | cread16(a + 2);
		if (sz == 2) return cread16(a);
		uint16_t v = cread16(a & ~1u);
		return (a & 1) ? v & 0xFF : v >> 8;
	}
	if (a >= 0xBFD000 && a < 0xBFE000 && !(a & 1)) return ciab_read(a);
	if (a >= 0xBF0000 && a < 0xC00000) return (a & 0xFFF) == 0xD01 ? 0 : a == 0xBFE001 && lmb ? 0xBF : 0xFF;	/* CIA */
	int ok; uint8_t *p = ptr(a, &ok);
	if (nprot) check_protected(a, sz, 0);
	if (lowtrap && a >= 0x100 && a < CHIP_LOAD) ok = 0;
	if (!ok) { if (bad++ < 20) printf("bad read %08x pc=%08x\n", a, m68k_get_reg(NULL, M68K_REG_PPC)); return 0; }
	if (sz == 1) return p[0];
	if (sz == 2) return (p[0] << 8) | p[1];
	return ((uint32_t)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
}
static uint32_t wwatch_lo = 0, wwatch_hi = 0;
static void wr(uint32_t a, uint32_t v, int sz)
{
	if (a + sz > wwatch_lo && a < wwatch_hi) printf("frame %ld: write %08x = %x (size %d) pc=%08x\n", frame, a, v, sz, m68k_get_reg(NULL, M68K_REG_PPC));
	if (a >= 0xDFF000 && a < 0xE00000) {
		if (sz == 4) { cwrite16(a, v >> 16); cwrite16(a + 2, v); }
		else if (sz == 2) cwrite16(a, v);
		return;
	}
	if (a >= 0xBFD000 && a < 0xBFE000 && !(a & 1)) { ciab_write(a, v); return; }
	if (a >= 0xBF0000 && a < 0xC00000) return;
	if (a == 0xF0FF60) return;		/* WinUAE debugger call */
	int ok; uint8_t *p = ptr(a, &ok);
	if (nprot) check_protected(a, sz, 1);
	if (lowtrap && a >= 0x100 && a < CHIP_LOAD) ok = 0;
	if (!ok) { if (bad++ < 20) printf("bad write %08x pc=%08x\n", a, m68k_get_reg(NULL, M68K_REG_PPC)); return; }
	if (sz == 1) p[0] = v;
	else if (sz == 2) { p[0] = v >> 8; p[1] = v; }
	else { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
}
unsigned int m68k_read_memory_8(unsigned int a) { return rd(a, 1); }
unsigned int m68k_read_memory_16(unsigned int a) { return rd(a, 2); }
unsigned int m68k_read_memory_32(unsigned int a) { return rd(a, 4); }
unsigned int m68k_read_disassembler_16(unsigned int a) { return rd(a, 2); }
unsigned int m68k_read_disassembler_32(unsigned int a) { return rd(a, 4); }
void m68k_write_memory_8(unsigned int a, unsigned int v) { wr(a, v, 1); }
void m68k_write_memory_16(unsigned int a, unsigned int v) { wr(a, v, 2); }
void m68k_write_memory_32(unsigned int a, unsigned int v) { wr(a, v, 4); }

static uint32_t sym_break = 0;
/* arcade state drawn by the renderer: taken when the objects are read, shown
 * when the copper list is pointed on the buffer */
static uint32_t s_ram = 0, s_build = 0, s_show = 0, s_hud = 0, s_ctx = 0, s_scroll = 0, s_updpal = 0, s_bank = 0;
static sy1_frame drawn, shown; static int drawn_ctx, shown_ctx, shown_black;
static uint32_t rd(uint32_t a, int sz);
static void copy_mem(uint8_t *d, uint32_t a, int n) { int ok; uint8_t *p = ptr(a, &ok); if (ok) memcpy(d, p, n); }
static void snapshots(uint32_t pc)
{
	if (pc == s_build) {
		uint32_t v = rd(s_ram + 4, 4); uint16_t row = rd(s_scroll, 2), bank = rd(s_bank, 2);
		copy_mem(drawn.pf, v, 0x2000); copy_mem(drawn.mo, v + 0x2000, 0x1000);
		for (int y = 0; y < 240; y++) { drawn.pfrow[y] = (row + y) & 0x1FF; drawn.bank[y] = bank; drawn.xscroll[y] = 0; drawn.prio[y] = 0; }
		drawn_ctx = rd(s_ctx, 2);
	} else if (pc == s_show) {
		/* (the palette is updated just after: maybe in the next frame) */
		memcpy(drawn.pal, shown.pal, sizeof shown.pal); shown = drawn; shown_ctx = drawn_ctx;
	} else if (pc == s_updpal) {
		copy_mem(shown.pal, rd(s_ram + 8, 4), 0x800);
		if (shown_ctx != rd(s_ctx, 2)) memset(shown.pal + 0x200, 0, 0x600);
	} else if (pc == s_hud) copy_mem(drawn.alpha, rd(s_ram + 4, 4) + 0x3000, 0x1000);
}
static uint32_t pchist_base = 0x01100000; static uint32_t pchist[0x28000]; static int pchist_on = 0; static long pchist_from = -1, pchist_to = -1;
/* cycles per address (all the memory), for -pchist */
static uint32_t *cychist; static uint32_t cyc_pc; static int cyc_last;
static uint64_t instr_total = 0, instr_prof = 0; static uint32_t prof_lo = 0, prof_hi = 0;
static uint32_t watch_pc[8]; static long watch_count[8]; static int nwatch = 0;
void instr_hook(unsigned int pc)
{
	for (int i = 0; i < nwatch; i++) if (pc == watch_pc[i]) watch_count[i]++;
	instr_total++;
	if (pc >= prof_lo && pc < prof_hi) instr_prof++;
	if (pchist_on) {		/* cycles of the previous instruction */
		if (!cychist) cychist = calloc((CHIP_SIZE + FAST_SIZE) / 2, 4);
		int c = m68k_cycles_remaining(), n = cyc_last - c; if (n < 0 || n > 500) n = 8;
		uint32_t i = cyc_pc < CHIP_SIZE ? cyc_pc : cyc_pc - FAST_BASE + CHIP_SIZE; if (i < CHIP_SIZE + FAST_SIZE) cychist[i >> 1] += n;
		cyc_pc = pc; cyc_last = c;
	}
	if (pc == s_updpal || pc == s_build || pc == s_show || pc == s_hud) snapshots(pc);
	last_pcs[lpi++ & 31] = pc;
	if (pc == sym_break) {
		printf("frame %ld: osd_break, A0 = %s\n", frame, "");
		uint32_t a0 = m68k_get_reg(NULL, M68K_REG_A0);
		char s[128]; int i; for (i = 0; i < 127; i++) { s[i] = rd(a0 + i, 1); if (!s[i]) break; } s[i] = 0;
		printf("  \"%s\" D0=%08x D1=%08x D2=%08x D3=%08x\n", s, m68k_get_reg(NULL, M68K_REG_D0), m68k_get_reg(NULL, M68K_REG_D1), m68k_get_reg(NULL, M68K_REG_D2), m68k_get_reg(NULL, M68K_REG_D3));
	}
}

static const char *savedir = NULL;
/* files */
static long load_file(const char *name, uint8_t *dest, long max)
{
	char fn[512];
	const char *dirs[2] = {datadir, romdir};
	for (int d = 0; d < 2; d++) {
		snprintf(fn, sizeof(fn), "%s/%s", dirs[d], name);
		FILE *f = fopen(fn, "rb");
		if (!f) continue;
		long n = 0;
		if (dest) n = fread(dest, 1, max, f);
		else { fseek(f, 0, SEEK_END); n = ftell(f); }
		fclose(f);
		return n;
	}
	printf("file not found: %s\n", name);
	return 0;
}

static char *cstr(uint32_t a)
{
	static char s[256];
	int i;
	for (i = 0; i < 255; i++) { s[i] = rd(a + i, 1); if (!s[i]) break; }
	s[i] = 0;
	return s;
}

/* resload slot = ILLEGAL + RTS (4 bytes) */
int illegal_handler(int opcode)
{
	uint32_t pc = m68k_get_reg(NULL, M68K_REG_PPC);
	if (pc >= RESLOAD && pc < RESLOAD + 0x200) {
		int off = pc - RESLOAD;
		uint32_t a0 = m68k_get_reg(NULL, M68K_REG_A0), a1 = m68k_get_reg(NULL, M68K_REG_A1);
		switch (off) {
		case 4: printf("resload_Abort\n"); stop_request = 1; m68k_end_timeslice(); break;
		case 28: { /* LoadFileDecrunch */
			int ok; uint8_t *p = ptr(a1, &ok);
			long n = load_file(cstr(a0), p, 0x400000); if (getenv("LOADLOG")) printf("frame %ld: load %s at %08x\n", frame, cstr(a0), a1);
			m68k_set_reg(M68K_REG_D0, n); m68k_set_reg(M68K_REG_D1, 0); break; }
		case 12: { /* SaveFile: D0 size, A0 name, A1 buffer */
			uint32_t size = m68k_get_reg(NULL, M68K_REG_D0);
			char fn[600];
			snprintf(fn, sizeof(fn), "%s/%s", savedir ? savedir : outdir, cstr(a0));
			FILE *o = fopen(fn, "wb");
			for (uint32_t i = 0; o && i < size; i++) fputc(rd(a1 + i, 1), o);
			if (o) fclose(o);
			printf("frame %ld: saved %s (%u bytes)\n", frame, fn, size);
			m68k_set_reg(M68K_REG_D0, -1);
			break; }
		case 32: break;		/* FlushCache */
		case 64: case 68:	/* ProtectReadWrite, ProtectWrite: A0 address, D0 length */
			prot[nprot].s = a0; prot[nprot].e = a0 + m68k_get_reg(NULL, M68K_REG_D0); prot[nprot].w = off == 68; 
			printf("protected (%s): %08x-%08x\n", off == 68 ? "write" : "read/write", prot[nprot].s, prot[nprot].e); if (nprot < 7) nprot++;
			break;
		case 52: { /* Control: tags */
			uint32_t t = a0;
			for (;;) {
				uint32_t tag = rd(t, 4);
				if (!tag) break;
				uint32_t val = 0;
				if (tag == 0x88000002) val = getenv("NTSC") ? 0x00011000 : 0x00021000;
				if (tag >= 0x88000008 && tag <= 0x8800000B) { char e[16]; sprintf(e, "CUSTOM%d", tag - 0x88000006); if (getenv(e)) val = strtol(getenv(e), 0, 0); }
				wr(t + 4, val, 4);
				t += 8;
			}
			break; }
		case 112: m68k_set_reg(M68K_REG_D0, load_file(cstr(a0), NULL, 0)); break;	/* GetFileSizeDec */
		default: printf("resload offset %d not emulated\n", off); break;
		}
		m68k_set_reg(M68K_REG_PC, pc + 2);	/* RTS follows */
		return 1;
	}
	printf("frame %ld: ILLEGAL at %08x\n", frame, pc);
	printf("last PCs:"); for (int i = 0; i < 32; i++) printf(" %x", last_pcs[(lpi - 32 + i) & 31]); printf("\n");
	stop_request = 1;
	m68k_end_timeslice();
	return 1;
}

/* copper */
static uint32_t cop_pc;
static int cop_wv, cop_wh, cop_waiting, cop_done;
static uint32_t pal[256];
static uint32_t bplpt[8], sprpt[8];
static void copper_start(void) { cop_pc = creg32(0x080); cop_waiting = 0; cop_done = 0; }

static void color_write(int idx, uint16_t v)
{
	uint16_t c3 = custom[0x106 >> 1];
	int bank = c3 >> 13, loct = c3 & 0x200;
	int i = bank * 32 + idx;
	uint32_t old = pal[i];
	int r = (v >> 8) & 15, g = (v >> 4) & 15, b = v & 15;
	if (!loct) pal[i] = ((r * 17) << 16) | ((g * 17) << 8) | (b * 17);
	else pal[i] = (old & 0xF0F0F0) | (r << 16) | (g << 8) | b;
}

/* runs the copper until a wait that isn't satisfied at (line l, h) */
static void copper_run(int l, int h)
{
	if ((dmacon & 0x280) != 0x280) return;	/* DMAEN + COPEN */
	int bv = l & 0xFF;
	while (!cop_done) {
		if (cop_waiting) {
			if (bv < cop_wv || (bv == cop_wv && h < cop_wh)) return;
			cop_waiting = 0;
			/* $FFDF,$FFFE: the next instructions are read on line 256 */
			if (cop_wv == 0xFF && cop_wh >= 0xDE) return;
		}
		uint16_t w1 = rd16(cop_pc), w2 = rd16(cop_pc + 2);
		cop_pc += 4;
		if (w1 == 0xFFFF && w2 == 0xFFFE) { cop_done = 1; return; }
		if (!(w1 & 1)) {
			int r = w1 & 0x1FE;
			if (r >= 0x180 && r < 0x1C0) color_write((r - 0x180) >> 1, w2);
			else if (r >= 0xE0 && r < 0x100) {
				custom[r >> 1] = w2;
				int p = (r - 0xE0) >> 2;
				bplpt[p] = ((uint32_t)custom[(0xE0 >> 1) + 2 * p] << 16) | custom[(0xE2 >> 1) + 2 * p];
			} else if (r >= 0x120 && r < 0x140) {
				custom[r >> 1] = w2;
				int p = (r - 0x120) >> 2;
				sprpt[p] = ((uint32_t)custom[(0x120 >> 1) + 2 * p] << 16) | custom[(0x122 >> 1) + 2 * p];
			} else if (r == 0x1FE) ;
			else cwrite16(0xDFF000 + r, w2);
		} else if (!(w2 & 1)) {
			cop_wv = w1 >> 8; cop_wh = w1 & 0xFE; cop_waiting = 1;
		}
	}
}

/* sprites: state latched at the start of the frame */
static struct { int on, vstart, vstop, hstart; uint32_t data; } spr[8];
static void sprites_start(void)
{
	int ddf = custom[0x092 >> 1];
	for (int n = 0; n < 8; n++) {
		uint32_t p = sprpt[n];
		uint16_t pos = rd16(p), ctl = rd16(p + 8);
		spr[n].vstart = (pos >> 8) | ((ctl & 4) << 6);
		spr[n].vstop = (ctl >> 8) | ((ctl & 2) << 7);
		spr[n].hstart = ((pos & 0xFF) << 1) | (ctl & 1);
		spr[n].data = p + 16;
		/* DMA slots taken by an early bitplane fetch */
		int lost = ddf <= 0x28 ? n >= 5 : ddf <= 0x30 ? n >= 7 : 0;
		spr[n].on = (dmacon & 0x220) == 0x220 && !lost && spr[n].vstop > spr[n].vstart;
		if (getenv("SPRDBG") && frame == 100) printf("spr %d ptr %08x pos %04x ctl %04x v %d-%d h %x on %d\n", n, p, pos, ctl, spr[n].vstart, spr[n].vstop, spr[n].hstart, spr[n].on);
	}
}

int main(int argc, char **argv)
{
	romdir = getenv("MARBLE_ROMDIR") ? getenv("MARBLE_ROMDIR") : "../../assets/roms";
	datadir = getenv("MARBLE_DATA") ? getenv("MARBLE_DATA") : "../../data";
	const char *chipbin = "achip.bin", *fastbin = "afast.bin", *symfile = "amiga.sym";
	static struct { long frame; const char *sym; int off, value; uint32_t addr; } pokes[256];
	int npokes = 0;
	const char *input = NULL; static struct { long f, d; char n[24]; } keys[65536]; int nkeys = 0; uint32_t s_keys = 0; double total_diff = 0; long nshots = 0;
	static const char *peek_sym[16]; static uint32_t peek_addr[16]; int npeek = 0;
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-frames")) nb_frames = atol(argv[++i]);
		else if (!strcmp(argv[i], "-save")) save_every = atoi(argv[++i]);
		else if (!strcmp(argv[i], "-input")) input = argv[++i];
		else if (!strcmp(argv[i], "-out")) outdir = argv[++i];
		else if (!strcmp(argv[i], "-savedir")) savedir = argv[++i];
		else if (!strcmp(argv[i], "-pchist")) { pchist_from = atol(argv[++i]); pchist_to = atol(argv[++i]); if (getenv("PCBASE")) pchist_base = strtoul(getenv("PCBASE"), 0, 16); }
		else if (!strcmp(argv[i], "-peek") && npeek < 16) peek_sym[npeek++] = argv[++i];
		else if (!strcmp(argv[i], "-count") && nwatch < 8) watch_pc[nwatch++] = strtoul(argv[++i], NULL, 16);
		/* -poke frame symbol offset value (byte) */
		else if (!strcmp(argv[i], "-poke") && npokes < 256) {
			pokes[npokes].frame = atol(argv[++i]); pokes[npokes].sym = argv[++i];
			pokes[npokes].off = strtol(argv[++i], NULL, 0);
			pokes[npokes].value = strtol(argv[++i], NULL, 0); npokes++; }
	}
	if (getenv("WWATCH")) { wwatch_lo = strtoul(getenv("WWATCH"), 0, 16); wwatch_hi = wwatch_lo + (getenv("WWATCHN") ? strtoul(getenv("WWATCHN"), 0, 0) : 2); }
	chip = calloc(CHIP_SIZE, 1);
	fast = calloc(FAST_SIZE, 1);
	lowtrap = getenv("LOWTRAP") != NULL;
	if (lowtrap) memset(chip, 0xA5, CHIP_LOAD);
	FILE *f = fopen(chipbin, "rb"); fread(chip + CHIP_LOAD, 1, CHIP_SIZE - CHIP_LOAD, f); fclose(f);
	f = fopen(fastbin, "rb"); fread(fast, 1, FAST_SIZE, f); fclose(f);
	uint32_t user = 0, s_flush = 0, s_drawn = 0, s_tiles = 0;
	f = fopen(symfile, "r");
	char l[256];
	while (fgets(l, sizeof(l), f)) {
		unsigned v; char t; char n[200];
		if (sscanf(l, "%x %c %199s", &v, &t, n) == 3) {
			if (!strcmp(n, "_user")) user = v;
			if (!strcmp(n, "init_renderer")) prof_lo = v;
			if (!strcmp(n, "build_objects")) s_build = v;
			if (!strcmp(n, "show_built_buffer")) s_show = v;
			if (!strcmp(n, "update_hud")) s_hud = v;
			if (!strcmp(n, "game_context")) s_ctx = v;
			if (!strcmp(n, "r_scroll_y")) s_scroll = v;
			if (!strcmp(n, "r_bank")) s_bank = v;
			if (!strcmp(n, "update_palette")) s_updpal = v;
			if (!strcmp(n, "keyboard_table")) s_keys = v;
			if (!strcmp(n, "component_table")) prof_hi = v;
			if (!strcmp(n, "osd_break")) sym_break = v;
			if (!strcmp(n, "ram_region_bases")) s_ram = v;
			if (!strcmp(n, "nb_bob_cache_flushes")) s_flush = v;
			if (!strcmp(n, "nb_objects_drawn")) s_drawn = v;
			if (!strcmp(n, "nb_tiles_drawn")) s_tiles = v;
			for (int k = 0; k < npokes; k++) if (!strcmp(n, pokes[k].sym)) pokes[k].addr = v;
			for (int k = 0; k < npeek; k++) if (!strcmp(n, peek_sym[k])) peek_addr[k] = v;
		}
	}
	fclose(f);
	for (int k = 0; k < npokes; k++) if (!pokes[k].addr) printf("unknown symbol %s\n", pokes[k].sym);
	for (int i = 0; i < 0x200; i += 4) { wr16(RESLOAD + i, 0x4AFC); wr16(RESLOAD + i + 2, 0x4E75); }
	wr(0, FAST_BASE + FAST_SIZE - 0x10000, 4);
	wr(4, user, 4);
	if (getenv("AUDIO")) au_f = fopen(getenv("AUDIO"), "wb");
	m68k_init();
	m68k_set_cpu_type(M68K_CPU_TYPE_68020);
	m68k_pulse_reset();
	m68k_set_reg(M68K_REG_D0, 0x5748444C);
	m68k_set_reg(M68K_REG_A0, RESLOAD);
	m68k_set_reg(M68K_REG_D1, 0x59);
	static uint8_t img[H_OUT][W_OUT][3];
	char fn[512];
	long cycles = getenv("CYCLES") ? atol(getenv("CYCLES")) : 900;
	video_load(romdir);
	if (getenv("NTSC")) { nb_lines = 262; first_line = 0x15; }
	if (input) { FILE *f = fopen(input, "r"); char l[128]; while (f && nkeys < 65535 && fgets(l, sizeof l, f)) if (sscanf(l, "%ld %ld %23s", &keys[nkeys].f, &keys[nkeys].d, keys[nkeys].n) == 3) nkeys++; }
	for (frame = 0; frame < nb_frames && !stop_request; frame++) {
		if (input) { int kb[8] = {0}; lmb = rmb = 0;
			for (int i = 0; i < nkeys; i++) if (frame >= keys[i].f && frame < keys[i].f + keys[i].d) {
				char *n = keys[i].n; int dx, dy;
				if (n[0] == 'c') kb[4 + n[1] - '0'] = 1; else if (!strncmp(n, "start", 5)) kb[n[5] - '0'] = 1;
				else if (!strcmp(n, "lmb")) lmb = 1; else if (!strcmp(n, "rmb")) rmb = 1;
				else if (n[0] == '@') { unsigned a, v; if (sscanf(n + 1, "%x:%x", &a, &v) == 2) chip[a & 0x1FFFFF] = v; }	/* @address:byte: program ROM */
				else if (n[0] == '!') { unsigned a, v; if (sscanf(n + 1, "%x:%x", &a, &v) == 2) wr(rd(s_ram, 4) + (a & 0x1FFF), v, 1); }	/* !address:byte: program RAM */
				else if ((n[0] == 'a' || n[0] == 'b') && sscanf(n + 1, ":%d:%d", &dx, &dy) == 2) { mouse[n[0] - 'a'][0] += dx; mouse[n[0] - 'a'][1] += dy; }
			}
			for (int k = 1; k < 7; k++) wr(s_keys + k, kb[k] ? 0xFF : 0, 1);
		}
		copper_start();
		pchist_on = frame >= pchist_from && frame < pchist_to;
		for (int k = 0; k < npokes; k++)
			if (pokes[k].frame == frame && pokes[k].addr) wr(pokes[k].addr + pokes[k].off, pokes[k].value, 1);
		int sprites_latched = 0;
		static sy1_frame disp; static int disp_ctx; disp = shown; disp_ctx = shown_ctx;	/* displayed during this frame */
		for (line = 0; line < nb_lines && !stop_request; line++) {
			if (line == 0) { intreq |= 0x20; update_irq(); }
			copper_run(line, 0x10);
			if (line == (nb_lines == 262 ? 0x14 : 0x19)) { sprites_start(); sprites_latched = 1; }
			int y = line - first_line;
			uint16_t con0 = custom[0x100 >> 1];
			int np = ((con0 >> 12) & 7) | ((con0 & 0x10) >> 1);
			if (y >= 0 && y < H_OUT && (dmacon & 0x300) == 0x300) {
				int ddfstrt = custom[0x092 >> 1], ddfstop = custom[0x094 >> 1];
				int fm = custom[0x1FC >> 1] & 3, blk = fm == 0 ? 8 : fm == 3 ? 32 : 16;
				/* a fetch unit is done if it starts before DDFSTOP + unit - 8
				 * (AGA 4x: 0x38/0xA0 = 320 pixels, 1x: 0x38/0xD0 = 320) */
				int nblk = (ddfstop + blk - 8 - ddfstrt) / blk + 1;
				int bytes = nblk * blk / 4;		/* lores: 2 pixels per color clock */
				uint16_t con1 = custom[0x102 >> 1];
				int delay1 = (con1 & 15) | (((con1 >> 10) & 3) << 4);
				int delay2 = ((con1 >> 4) & 15) | (((con1 >> 14) & 3) << 4);
				/* the first pixels come out when they're fetched (h = 2*DDFSTRT+0x11)
				 * AND h-1 = delay modulo the fetch width (16, 32, 64 pixels) */
				int align = fm == 0 ? 16 : fm == 3 ? 64 : 32, h0 = ddfstrt * 2 + 0x11;
				int start1 = h0 + (((delay1 + 1 - h0) % align) + align) % align - 0x71;	/* x = 0: h 0x71 */
				int start2 = h0 + (((delay2 + 1 - h0) % align) + align) % align - 0x71;
				int dpf = con0 & 0x400, pf2pri = custom[0x104 >> 1] & 0x40;
				static const int pf2of_tab[8] = {0, 2, 4, 8, 16, 32, 64, 128};
				int pf2of = pf2of_tab[(custom[0x106 >> 1] >> 10) & 7];
				for (int x = 0; x < W_OUT; x++) {
					int idx = 0, i1 = x - start1, i2 = x - start2;
					for (int p = 0; p < np; p++) {
						int i = (p & 1) ? i2 : i1;
						if (i < 0 || i >= bytes * 8) continue;
						uint8_t b = chip[(bplpt[p] + (i >> 3)) & (CHIP_SIZE - 1)];
						idx |= ((b >> (7 - (i & 7))) & 1) << p;
					}
					if (dpf) {
						int c1 = 0, c2 = 0;
						for (int k = 0; k < 4; k++) { c1 |= ((idx >> (2 * k)) & 1) << k; c2 |= ((idx >> (2 * k + 1)) & 1) << k; }
						if (pf2pri) idx = c2 ? c2 + pf2of : c1;
						else idx = c1 ? c1 : c2 ? c2 + pf2of : 0;
					}
					uint32_t c = pal[idx];
					if (np == 6 && !(con0 & 0x0C10) && !(custom[0x104 >> 1] & 0x200) && (idx & 32))
						c = (pal[idx & 31] >> 1) & 0x7F7F7F;
					img[y][x][0] = c >> 16; img[y][x][1] = c >> 8; img[y][x][2] = c;
				}
				for (int p = 0; p < np; p++)
					bplpt[p] += bytes + (int16_t)custom[(p & 1 ? 0x10A : 0x108) >> 1];
				/* sprites, sprite 0 in front */
				uint16_t con4 = custom[0x10C >> 1];
				for (int n = 7; n >= 0 && sprites_latched; n--) {
					if (!spr[n].on || line < spr[n].vstart || line >= spr[n].vstop) continue;
					uint32_t d = spr[n].data + (line - spr[n].vstart) * 16;
					int base = (n & 1 ? (con4 & 15) : (con4 >> 4) & 15) * 16 + (n >> 1) * 4;
					for (int j = 0; j < 64; j++) {
						int x = spr[n].hstart - 0x70 + j;
						if (x < 0 || x >= W_OUT) continue;
						int pen = ((chip[(d + (j >> 3)) & (CHIP_SIZE - 1)] >> (7 - (j & 7))) & 1) |
							(((chip[(d + 8 + (j >> 3)) & (CHIP_SIZE - 1)] >> (7 - (j & 7))) & 1) << 1);
						if (!pen) continue;
						uint32_t c = pal[base + pen];
						img[y][x][0] = c >> 16; img[y][x][1] = c >> 8; img[y][x][2] = c;
					}
				}
			} else if (y >= 0 && y < H_OUT) memset(img[y], 0, sizeof img[y]);
			ciab_line(); paula_line();
			m68k_execute(cycles);
			copper_run(line, 0xE2);
		}
		if (save_every && frame % save_every == 0) {
			snprintf(fn, sizeof(fn), "%s/a%05ld.ppm", outdir, frame);
			f = fopen(fn, "wb");
			fprintf(f, "P6 %d %d 255\n", W_OUT, H_OUT);
			fwrite(img, 1, sizeof(img), f);
			fclose(f);
			snprintf(fn, sizeof fn, "%s/r%05ld.ppm", outdir, frame);
			if (video_shot(fn, &disp, 7), 1) {
				static uint8_t ref[H_OUT][W_OUT][3]; f = fopen(fn, "rb"); char l[64]; fgets(l, 64, f); fread(ref, 1, sizeof ref, f); fclose(f);
				long d = 0; int tol = getenv("TOL") ? atoi(getenv("TOL")) : 34;
				for (int y = 0; y < H_OUT; y++) for (int x = 0; x < W_OUT; x++) if (abs(ref[y][x][0] - img[y][x][0]) > tol || abs(ref[y][x][1] - img[y][x][1]) > tol || abs(ref[y][x][2] - img[y][x][2]) > tol) d++;
				printf("frame %ld: %ld different pixels, context %d, scroll %d\n", frame, d, disp_ctx, disp.pfrow[0]); total_diff += d; nshots++;
			}
			static uint64_t lt = 0, lp = 0; static long lw = 0, lf = 0;
			if (prof_hi && frame > lf) printf("frame %ld: per frame: %llu instructions, %llu in the renderer, %ld blitter words\n", frame,
				(unsigned long long)(instr_total - lt) / (frame - lf), (unsigned long long)(instr_prof - lp) / (frame - lf), (blit_words - lw) / (frame - lf));
			lt = instr_total; lp = instr_prof; lw = blit_words; lf = frame;
			printf("frame %ld: blits %ld (%ld words), objects drawn %d, tiles drawn %d, bob cache flushes %d\n", frame, blits, blit_words,
				s_drawn ? rd(s_drawn, 2) : -1, s_tiles ? rd(s_tiles, 2) : -1, s_flush ? rd(s_flush, 2) : -1);
		}
	}
	if (pchist_from >= 0) {
		FILE *hf = fopen("pchist.txt", "w");
		for (uint32_t k = 0; cychist && k < (CHIP_SIZE + FAST_SIZE) / 2; k++) if (cychist[k]) fprintf(hf, "%08x %u\n", 2 * k < CHIP_SIZE ? 2 * k : 2 * k - CHIP_SIZE + FAST_BASE, cychist[k]);
		fclose(hf);
	}
	if (getenv("RAMDUMP")) { FILE *o = fopen(getenv("RAMDUMP"), "wb"); for (int k = 0; k < 0x2000; k++) fputc(rd(rd(s_ram, 4) + k, 1), o); fclose(o); }
	for (int k = 0; k < npeek; k++) printf("%s = %08x\n", peek_sym[k], rd(peek_addr[k], 4));
	if (getenv("PEEKDUMP")) {		/* PEEKDUMP=symbol,size: hex dump at the end */
		char nm[64]; int sz = 0; uint32_t a = 0;
		sscanf(getenv("PEEKDUMP"), "%63[^,],%d", nm, &sz);
		FILE *sf = fopen("amiga.sym", "r"); char line[256];
		while (sf && fgets(line, sizeof line, sf)) { unsigned v; char t, n[200]; if (sscanf(line, "%x %c %199s", &v, &t, n) == 3 && !strcmp(n, nm)) a = v; }
		if (sf) fclose(sf);
		for (int k = 0; k < sz; k++) printf("%02x%s", rd(a + k, 1), (k & 31) == 31 ? "\n" : " ");
	}
	if (cb_irqs) printf("CIA-B interrupts %ld, audio pointers outside chip memory %ld\n", cb_irqs, au_bad);
	if (nshots) printf("%ld pictures compared, %.2f%% different pixels\n", nshots, 100 * total_diff / nshots / (W_OUT * H_OUT));
	printf("copper pc %08x waiting %d (%02x,%02x) done %d dmacon %04x\n", cop_pc, cop_waiting, cop_wv, cop_wh, cop_done, dmacon);
	for (int i = 0; i < nwatch; i++) printf("%08x executed %ld times\n", watch_pc[i], watch_count[i]);
	if (getenv("CHIPDUMP")) { FILE *o = fopen(getenv("CHIPDUMP"), "wb"); fwrite(chip, 1, CHIP_SIZE, o); fclose(o); }
	printf("%ld frames, %ld blits, PC=%08x SR=%04x intena %04x intreq %04x\n", frame, blits, m68k_get_reg(NULL, M68K_REG_PC), m68k_get_reg(NULL, M68K_REG_SR), intena, intreq);
	return 0;
}
