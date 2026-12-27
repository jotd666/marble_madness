/* hardware & colour survey of arcsim dumps (-dump): survey_mm romdir files... */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "video.h"
static int W(const uint8_t *p, int o) { return p[o] << 8 | p[o + 1]; }
int main(int argc, char **argv)
{
	static uint8_t ram[0x2000]; static sy1_frame f; static uint16_t pf[336*240], all[336*240], nomo[336*240];
	video_load(argv[1]);
	for (int i = 2; i < argc; i++) {
		FILE *h = fopen(argv[i], "rb"); if (!h) continue;
		fread(ram, 1, sizeof ram, h); fread(&f, 1, sizeof f, h); fclose(h);
		int xs = 0, bk = 0, pr = 0, wrap = 0, nmo = 0, nprio = 0, maxh = 0, tr = 0;
		for (int y = 0; y < 240; y++) { xs |= f.xscroll[y]; bk |= f.bank[y] ^ f.bank[0]; pr |= f.prio[y]; if (y && f.pfrow[y] != ((f.pfrow[y-1] + 1) & 511)) wrap++; }
		int base = ((f.bank[0] >> 3) & 7) * 256, link = 0, n = 0; uint8_t seen[64] = {0};
		while (!seen[link] && n++ < 0x38) {
			seen[link] = 1;
			int w0 = W(f.mo, 2*(base+link)), w1 = W(f.mo, 2*(base+64+link)), w2 = W(f.mo, 2*(base+128+link)), w3 = W(f.mo, 2*(base+192+link));
			int hh = (w0 & 15) + 1, top = (256 - ((w0 >> 5) & 0x1FF) - hh * 8) & 511, xp = (w2 >> 5) & 511; if (xp >= 336) xp -= 512;
			if (w1 != 0xFFFF && (top < 240 || top + hh * 8 > 512) && xp > -8 && xp < 336) { nmo++; if (w2 & 0x8000) nprio++; if (hh > maxh) maxh = hh; }
			link = w3 & 63;
		}
		video_render(&f, pf, 1); video_render(&f, nomo, 3); video_render(&f, all, 7);
		uint8_t up[1024] = {0}; int cp = 0, cm = 0, ca = 0, cr = 0; static uint8_t rgb[65536]; memset(rgb, 0, sizeof rgb);
		for (int k = 0; k < 336*240; k++) { up[all[k]] = 1; if (all[k] >= 0x300) tr++; }
		for (int k = 0; k < 1024; k++) if (up[k]) { if (k < 0x100) ca++; else if (k < 0x200) cm++; else if (k < 0x300) cp++; if (k >= 0x40) { int c = W(f.pal, 2*k); if (!(c & 0xF000) || !(c & 0xFFF)) c = 0; if (!rgb[c]) cr++; rgb[c] = 1; } }
		printf("%s lv %d st %d ph %d xs %d bank %02x chg %02x prio %x wrap %d mo %d hi %d maxh %d trans %d pf %d mo %d al %d rgb %d\n", argv[i], W(ram,0x394), W(ram,0x390), W(ram,0x392), xs, f.bank[0], bk, pr, wrap, nmo, nprio, maxh, tr, cp, cm, ca, cr);
	}
	return 0;
}
