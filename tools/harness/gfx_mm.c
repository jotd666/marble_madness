/* graphics & HUD survey: gfx_mm romdir files... */
#include <stdio.h>
#include <string.h>
#include "video.c"
int main(int argc, char **argv)
{
	static uint8_t ram[0x2000]; static sy1_frame f; static long pfk[256], mok[256], mohi[256]; static long hud[9], al[1024]; static uint8_t tl[65536], ob[65536]; long hipens[32] = {0}; long hist[64] = {0}; static long pairs[4096];
	video_load(argv[1]); long bigseg = 0;
	for (int i = 2; i < argc; i++) {
		FILE *h = fopen(argv[i], "rb"); if (!h) continue; fread(ram,1,0x2000,h); fread(&f,1,sizeof f,h); fclose(h);
		int row0 = f.pfrow[0] >> 3;
		for (int r = 0; r < 31; r++) for (int c = 0; c < 42; c++) { int d = W(f.pf, 2*(((row0+r)&63)*64+c)); pfk[(d>>8)&127]++; tl[d&0xFFFF]=1; }
		int base = ((f.bank[0]>>3)&7)*256, link = 0, n = 0; uint8_t seen[64]={0};
		while (!seen[link] && n++ < 56) { seen[link]=1;
			int w0=W(f.mo,2*(base+link)), w1=W(f.mo,2*(base+64+link)), w2=W(f.mo,2*(base+128+link)); int xp=(w2>>5)&511; if(xp>=336)xp-=512; int hh=(w0&15)+1, top=(256-((w0>>5)&511)-hh*8)&511;
			if (w1!=0xFFFF && xp>-8 && (top<240||top+hh*8>512)) { mok[w1>>8]++; ob[w1]=1; hist[hh]++; if (w0&0x7FFF&~0x3FEF) hist[60]++; if (w2 & 0x8000) { mohi[w1>>8]++; int lk=molookup[w1>>8]; for(int y=0;y<hh*8;y++)for(int x=0;x<8;x++) hipens[pix((lk>>8)&15,((lk&255)<<8|(w1&255))+(y>>3),x,y&7)]++; } }
			link = W(f.mo,2*(base+192+link))&63; }
		for (int r = 0; r < 30; r++) for (int s = 0; s < 6; s++) {
			uint8_t col[65536]; int nc = 0, op = 0; uint8_t used[32] = {0};
			for (int c = s*8; c < s*8+8 && c < 42; c++) { int d = W(f.alpha,2*(r*64+c)); 
				for (int y=0;y<8;y++)for(int x=0;x<8;x++){int v=pix(0,d&0x3FF,x,y); if(v||(d&0x2000)) used[((d>>10)&7)*4+v]=1;} }
			int cs[32]; for (int p=0;p<32;p++) if(used[p]){ int k=W(f.pal,2*p); if(!(k>>12)||!(k&0xFFF))k=0; int j; for(j=0;j<nc;j++)if(cs[j]==k)break; if(j==nc)cs[nc++]=k; al[p]++; }
			hud[nc]++; if (nc>3 && bigseg++<12) { printf("%s row %d seg %d:", argv[i], r, s); for(int p=0;p<32;p++)if(used[p])printf(" %d=%04x",p,W(f.pal,2*p)); printf("\n"); }
		}
	}
	printf("PF lookups:"); for(int i=0;i<128;i++)if(pfk[i])printf(" %02x:%03x/%dbpp", i, pflookup[i]&0xF0FF, gfxe[(pflookup[i]>>8)&15].bpp); 
	printf("\nMO lookups:"); for(int i=0;i<256;i++)if(mok[i])printf(" %02x:%04x bank%d/%dbpp%s", i, molookup[i], gfxe[(molookup[i]>>8)&15].bank, gfxe[(molookup[i]>>8)&15].bpp, mohi[i]?" HI":"");
	printf("\nhi pens:"); for(int i=0;i<32;i++)if(hipens[i])printf(" %d:%ld",i,hipens[i]);
	printf("\nheights:"); for(int i=0;i<64;i++)if(hist[i])printf(" %d:%ld",i,hist[i]);
	int nt=0,no=0; for(int i=0;i<65536;i++){nt+=tl[i];no+=ob[i];} printf("\n%d tile words, %d object codes\nHUD colours per segment:",nt,no); for(int i=0;i<9;i++)printf(" %d:%ld",i,hud[i]); printf("\nalpha pens:"); for(int i=0;i<32;i++)if(al[i])printf(" %d:%ld",i,al[i]); printf("\n");
	return 0;
}
