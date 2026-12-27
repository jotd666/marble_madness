/* Atari System 1 (Marble Madness) video: software renderer, follows the MAME
 * driver (atari/atarisy1_v.cpp, atarimo.cpp) */
#include <stdint.h>

/* state of a frame: video RAM at the end of the frame + per line registers
 * (sampled at the start of each visible line, like MAME's partial updates) */
typedef struct {
	uint8_t pf[0x2000], mo[0x1000], alpha[0x1000], pal[0x800];
	uint16_t xscroll[240], pfrow[240];	/* pfrow: playfield row shown on the line */
	uint8_t bank[240];			/* bank select register (0x860001) */
	uint16_t prio[240];			/* playfield priority pens (0x840000) */
} sy1_frame;

int video_load(const char *romdir);	/* returns 0 if no alpha ROM */
/* layers: 1 playfield, 2 motion objects, 4 alpha. idx: 336x240 pens */
void video_render(const sy1_frame *f, uint16_t *idx, int layers);
void video_shot(const char *fn, const sy1_frame *f, int layers);
uint32_t video_color(uint16_t irgb);
/* motion object decoding (shared with the survey tools) */
void video_pfmap(const char *fn, const sy1_frame *f);
int video_pf_lookup(int i, int *gfx, int *bpp);
