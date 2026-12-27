/* Atari System 1 video (Marble Madness ROM layout): software renderer,
 * same algorithm as the MAME driver (atarisy1_v.cpp + atarimo.cpp) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "video.h"

#define TILES_SIZE 0x100000
static uint8_t tiles[TILES_SIZE];
static uint8_t alpha_rom[0x2000]; static int has_alpha = 0;
static uint8_t prom[0x400];

/* gfx elements, allocated like MAME's get_bank(): index 0 = alphanumerics */
static struct { int bank, bpp; } gfxe[16]; static int ngfx = 1;
static int bank_gfx[3][8];
static uint16_t pflookup[256], molookup[256];

static int W(const uint8_t *p, int o) { return p[o] << 8 | p[o + 1]; }
static int ld(const char *dir, const char *n, uint8_t *d, int size, int must)
{
	char fn[512]; snprintf(fn, sizeof fn, "%s/%s", dir, n);
	FILE *f = fopen(fn, "rb");
	if (!f) { if (must) { perror(fn); exit(1); } return 0; }
	if (fread(d, 1, size, f) != size) { fprintf(stderr, "short read %s\n", fn); exit(1); }
	fclose(f); return 1;
}

static int get_bank(int p1, int p2, int bpp)
{
	int bi;
	if (!(p1 & 0x10)) bi = 1;
	else if (!(p1 & 0x20)) bi = 2;
	else if (!(p1 & 0x40)) bi = 3;
	else if (!(p1 & 0x80)) bi = 4;
	else if (!(p2 & 0x40)) bi = 5;
	else if (!(p2 & 0x80)) bi = (p2 & 0x08) ? 6 : 7;
	else return 0;
	if (bank_gfx[bpp - 4][bi]) return bank_gfx[bpp - 4][bi];
	if (0x80000 * (bi - 1) >= TILES_SIZE) return 0;
	gfxe[ngfx].bank = bi; gfxe[ngfx].bpp = bpp;
	return bank_gfx[bpp - 4][bi] = ngfx++;
}
int video_pf_lookup(int i, int *gfx, int *bpp) { *gfx = (pflookup[i] >> 8) & 15; *bpp = gfxe[*gfx].bpp; return pflookup[i]; }

int video_load(const char *dir)
{
	static const struct { const char *n; int a; } t[] = {
		{"136033.137", 0x00000}, {"136033.138", 0x04000}, {"136033.139", 0x10000}, {"136033.140", 0x14000},
		{"136033.141", 0x20000}, {"136033.142", 0x24000}, {"136033.143", 0x30000}, {"136033.144", 0x34000},
		{"136033.145", 0x40000}, {"136033.146", 0x44000},	/* bank 1: 5 planes */
		{"136033.149", 0x84000}, {"136033.151", 0x94000}, {"136033.153", 0xa4000} };	/* bank 2: 3 planes */
	memset(tiles, 0xFF, sizeof tiles);
	for (int i = 0; i < 13; i++) ld(dir, t[i].n, tiles + t[i].a, 0x4000, 1);
	for (int i = 0; i < TILES_SIZE; i++) tiles[i] ^= 0xFF;		/* ROMREGION_INVERT */
	ld(dir, "136033.118", prom, 0x200, 1);
	ld(dir, "136033.119", prom + 0x200, 0x200, 1);
	has_alpha = ld(dir, "136032.104.f5", alpha_rom, 0x2000, 0);
	/* decode_gfx() */
	for (int obj = 0; obj < 2; obj++) for (int i = 0; i < 256; i++) {
		int p1 = prom[obj * 256 + i], p2 = prom[0x200 + obj * 256 + i];
		int bpp = 4, offset = p1 & 15, color, bank;
		if (p2 & 0x10) { bpp = 5; if (p2 & 0x20) bpp = 6; }
		bank = get_bank(p1, p2, bpp);
		if (obj == 0) {
			color = ((~p2) & 15) >> (bpp - 4);
			if (bank == 0) { bank = 1; offset = color = 0; }
			pflookup[i] = offset | bank << 8 | color << 12;
		} else {
			color = ((~p2) & 7) >> (bpp - 4);
			molookup[i] = offset | bank << 8 | color << 12;
		}
	}
	return has_alpha;
}

/* pixel of a tile in a gfx element (planar, plane 0 = LSB, 0x10000 bytes apart) */
static int pix(int g, int code, int x, int y)
{
	if (g == 0) {	/* alphanumerics layout (only reached by broken lookups) */
		if (!has_alpha) return 0;
		const uint8_t *p = alpha_rom + (code & 511) * 16 + y * 2;
		int bp = (x & 3) + (x & 4) * 2;
		return ((p[bp >> 3] >> (7 - (bp & 7))) & 1) << 1 | ((p[(bp + 4) >> 3] >> (7 - ((bp + 4) & 7))) & 1);
	}
	const uint8_t *p = tiles + 0x80000 * (gfxe[g].bank - 1) + (code & 4095) * 8 + y;
	int v = 0;
	for (int pl = gfxe[g].bpp - 1; pl >= 0; pl--) v = v << 1 | ((p[pl * 0x10000] >> (7 - x)) & 1);
	return v;
}

/* IRGB_4444 (palette_device::IRGB_4444) */
uint32_t video_color(uint16_t v)
{
	static const uint8_t z[16] = {0x0, 0x3, 0x4, 0x5, 0x6, 0x7, 0x8, 0x9, 0xa, 0xb, 0xc, 0xd, 0xe, 0xf, 0x10, 0x11};
	int i = z[v >> 12];
	return (((v >> 8) & 15) * i) << 16 | (((v >> 4) & 15) * i) << 8 | ((v & 15) * i);
}

#define PRIO 0x8000
void video_render(const sy1_frame *f, uint16_t *idx, int layers)
{
	static uint16_t mo[336];
	for (int y = 0; y < 240; y++) {
		uint16_t *pf = idx + y * 336;
		/* playfield */
		int row = f->pfrow[y] & 511, tb = (f->bank[y] >> 2) & 1, sx = f->xscroll[y];
		for (int x = 0; x < 336; x++) {
			int px = (x + sx) & 511;
			int d = W(f->pf, 2 * ((row >> 3) * 64 + (px >> 3)));
			int lk = pflookup[((d >> 8) & 0x7F) | tb << 7], g = (lk >> 8) & 15;
			int code = (lk & 0xFF) << 8 | (d & 0xFF), bpp = gfxe[g].bpp;
			int c = 0x20 + (((lk >> 12) & 15) << (bpp - 3));
			int tx = px & 7; if (d & 0x8000) tx ^= 7;
			pf[x] = layers & 1 ? 0x100 + c * 8 + pix(g, code, tx, row & 7) : 0;
		}
		/* motion objects of the bank selected on this line, link order */
		memset(mo, 0xFF, sizeof mo);
		if (layers & 2) {
			int base = ((f->bank[y] >> 3) & 7) * 256, link = 0, n = 0;
			uint8_t seen[64] = {0};
			while (!seen[link] && n++ < 0x38) {
				seen[link] = 1;
				int w0 = W(f->mo, 2 * (base + link)), w1 = W(f->mo, 2 * (base + 64 + link));
				int w2 = W(f->mo, 2 * (base + 128 + link)), w3 = W(f->mo, 2 * (base + 192 + link));
				int nlink = w3 & 0x3F;
				if (w1 != 0xFFFF) {
					int h = (w0 & 15) + 1, top = (256 - ((w0 >> 5) & 0x1FF) - h * 8) & 511;
					int r = (y - top) & 511;
					if (r < h * 8) {
						int lk = molookup[w1 >> 8], g = (lk >> 8) & 15;
						int code = ((lk & 0xFF) << 8 | (w1 & 0xFF)) + (r >> 3);
						int col = ((lk >> 12) & 15) << 1, xp = (w2 >> 5) & 0x1FF;
						if (xp >= 336) xp -= 512;
						for (int x = 0; x < 8; x++) {
							int X = xp + x; if (X < 0 || X >= 336) continue;
							int v = pix(g, code, (w0 & 0x8000) ? 7 - x : x, r & 7);
							if (v) mo[X] = (0x100 + col * 8 + v) | ((w2 & 0x8000) ? PRIO : 0);
						}
					}
				}
				link = nlink;
			}
		}
		/* merge (screen_update_atarisy1) */
		for (int x = 0; x < 336; x++) if (mo[x] != 0xFFFF) {
			if (mo[x] & PRIO) { if ((mo[x] & 15) != 1) pf[x] = 0x300 + ((pf[x] & 15) << 4) + (mo[x] & 15); }
			else if ((pf[x] & 0xF8) != 0 || !(f->prio[y] & (1 << (pf[x] & 7)))) pf[x] = mo[x] & 0x3FF;
		}
		/* alphanumerics */
		if ((layers & 4) && has_alpha) for (int x = 0; x < 336; x++) {
			int d = W(f->alpha, 2 * ((y >> 3) * 64 + (x >> 3)));
			int v = pix(0, d & 0x3FF, x & 7, y & 7);
			if (v || (d & 0x2000)) pf[x] = ((d >> 10) & 7) * 4 + v;
		}
	}
}
void video_shot(const char *fn, const sy1_frame *f, int layers)
{
	static uint16_t idx[240 * 336]; static uint8_t rgb[240 * 336 * 3];
	video_render(f, idx, layers);
	for (int i = 0; i < 240 * 336; i++) { uint32_t c = video_color(W(f->pal, 2 * (idx[i] & 0x3FF))); rgb[3 * i] = c >> 16; rgb[3 * i + 1] = c >> 8; rgb[3 * i + 2] = c; }
	FILE *o = fopen(fn, "wb"); fprintf(o, "P6 336 240 255\n"); fwrite(rgb, 1, sizeof rgb, o); fclose(o);
}
/* whole 512x512 playfield (tile bank of line 200), for analysis */
void video_pfmap(const char *fn, const sy1_frame *f)
{
	static uint8_t rgb[512 * 512 * 3];
	int tb = (f->bank[200] >> 2) & 1;
	for (int y = 0; y < 512; y++) for (int x = 0; x < 512; x++) {
		int d = W(f->pf, 2 * ((y >> 3) * 64 + (x >> 3)));
		int lk = pflookup[((d >> 8) & 0x7F) | tb << 7], g = (lk >> 8) & 15;
		int code = (lk & 0xFF) << 8 | (d & 0xFF), bpp = gfxe[g].bpp;
		int c = 0x20 + (((lk >> 12) & 15) << (bpp - 3));
		int tx = x & 7; if (d & 0x8000) tx ^= 7;
		int pen = 0x100 + c * 8 + pix(g, code, tx, y & 7);
		uint32_t col = video_color(W(f->pal, 2 * (pen & 0x3FF)));
		uint8_t *o = rgb + 3 * (y * 512 + x); o[0] = col >> 16; o[1] = col >> 8; o[2] = col;
	}
	FILE *o = fopen(fn, "wb"); fprintf(o, "P6 512 512 255\n"); fwrite(rgb, 1, sizeof rgb, o); fclose(o);
}
