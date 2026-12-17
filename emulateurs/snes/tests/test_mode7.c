#include <stdio.h>
#include <assert.h>
#include "../XSNES/snes.c"
static Snes n;
static u8 rom[32768];
static u32 hash(void){u32 h=0;for(u32 i=0;i<256*224;i++)h=h*31+n.pixels[i];return h;}
int main(int argc,char **argv){
 assert(argc==2);FILE*f=fopen(argv[1],"rb");assert(f);assert(fread(rom,1,sizeof rom,f)==sizeof rom);fclose(f);assert(snes_load(&n,rom,sizeof rom));assert(read8(&n,0x2140)==0xaa);
 for(int i=0;i<12;i++)snes_frame(&n);
 printf("CPU PC=%04x APU PC=%04x boot=%d halt=%d APUhalt=%d op=%02x mode=%d audio count=%u\n",n.pc,n.apu.pc,n.apu.boot,n.halt,n.apu.halt,n.apu.illegal,n.io[5],n.audiocount);
 assert(!n.halt&&!n.apu.halt&&!n.apu.boot&&n.apu.out[0]==0x42&&n.io[5]==7&&n.io[0]==15);
 u32 h=hash();assert(h!=0);u32 count=0;for(u32 i=0;i<n.audiocount*2;i++)count+=n.audio[i]!=0;assert(count>100);
 assert(n.m7[0]==256);n.pad[0]=0x100;for(int i=0;i<3;i++)snes_frame(&n);assert(n.m7[0]==0&&n.m7[1]==256&&n.m7[2]==(u16)-256);assert(hash()!=h);
 n.pad[0]=0x200;for(int i=0;i<3;i++)snes_frame(&n);assert(n.m7[0]==512&&n.m7[3]==512);
 printf("PASS: SPC upload, SPC execution, DSP PCM (%u nonzero samples), mode7 rotation and zoom\n",count);
}
