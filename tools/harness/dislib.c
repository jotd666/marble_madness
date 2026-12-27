#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "m68k.h"
static unsigned char m[0x100000];
unsigned m68k_read_disassembler_16(unsigned a){a&=0xfffff;return m[a]<<8|m[a+1];}
unsigned m68k_read_disassembler_32(unsigned a){return m68k_read_disassembler_16(a)<<16|m68k_read_disassembler_16(a+2);}
unsigned m68k_read_memory_8(unsigned a){return 0;} unsigned m68k_read_memory_16(unsigned a){return 0;} unsigned m68k_read_memory_32(unsigned a){return 0;}
void m68k_write_memory_8(unsigned a,unsigned v){} void m68k_write_memory_16(unsigned a,unsigned v){} void m68k_write_memory_32(unsigned a,unsigned v){}
void dl_load(unsigned char*b,int n){memcpy(m,b,n);}
int dl_dis(unsigned a,char*b){return m68k_disassemble(b,a,M68K_CPU_TYPE_68010);}
int dl_valid(unsigned a){return m68k_is_valid_instruction(m68k_read_disassembler_16(a),M68K_CPU_TYPE_68010);}
