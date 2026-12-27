/* visible pens of arcsim dumps: pens_mm romdir out.bin files...
 * record: map scroll ($40097E), context, phase (words), 128 bytes of visible pens (bit mask,
 * everything), 128 bytes (objects only: all their pens, entry 0 = none), 128 bytes (playfield only), palette (1024 words) */
#include <stdio.h>
#include <string.h>
#include "video.h"
int main(int argc, char **argv)
{
	static uint8_t ram[0x2000]; static sy1_frame f; static uint16_t a[336*240];
	video_load(argv[1]); FILE *o = fopen(argv[2], "wb");
	for (int i = 3; i < argc; i++) {
		FILE *h = fopen(argv[i], "rb"); if (!h) continue;
		fread(ram, 1, sizeof ram, h); fread(&f, 1, sizeof f, h); int ctx = fgetc(h); fclose(h);
		uint8_t m[3][128]; memset(m, 0, sizeof m);
		for (int l = 0; l < 3; l++) { video_render(&f, a, l == 0 ? 7 : l == 1 ? 2 : 1); for (int k = 0; k < 336*240; k++) m[l][a[k] >> 3] |= 1 << (a[k] & 7); }
		fwrite(ram + 0x97E, 1, 2, o); fputc(0, o); fputc(ctx, o); fwrite(ram + 0x392, 1, 2, o);
		fwrite(m, 1, sizeof m, o); fwrite(f.pal, 1, 2048, o);
	}
	return 0;
}
