#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../XNES/nes.c"
static Nes n;
int main(int argc,char **argv){
 assert(argc==2);
 FILE *fp=fopen(argv[1],"rb");assert(fp);
 u8 h[16];assert(fread(h,1,16,fp)==16);assert(nes_header(&n,h));
 assert(fread(n.prg,1,n.prgsize,fp)==n.prgsize);
 assert(fread(n.chr,1,n.chrsize,fp)==n.chrsize);fclose(fp);
 nes_reset(&n);assert(n.pc==0x8000);
 for(int i=0;i<10;i++)nes_frame(&n);
 assert(!n.halt&&n.frame==10&&n.mask==0x1e);
 assert(n.nt[0]==1&&n.nt[959]==1);
 assert(n.pixels[30*256+30]!=n.pixels[30*256+31]);
 u8 x=n.ram[0];n.pad[0]=128;
 for(int i=0;i<5;i++)nes_frame(&n);
 assert(!n.halt&&n.ram[0]==(u8)(x+5));assert(n.oam[3]==n.ram[0]);
 // PPU aliases, buffered reads, controller, arithmetic and stack instructions.
 pw(&n,0x3f10,0x2a);assert(pr(&n,0x3f00)==0x2a);
 wr(&n,0x4016,1);wr(&n,0x4016,0);for(int i=0;i<7;i++)assert((rd(&n,0x4016)&1)==0);assert((rd(&n,0x4016)&1)==1);
 n.pc=0;n.ram[0]=0xa9;n.ram[1]=0x7f;n.ram[2]=0x69;n.ram[3]=1;n.ram[4]=0x48;n.ram[5]=0xa9;n.ram[6]=0;n.ram[7]=0x68;n.p=U;wr(&n,0x4017,64);
 nes_step(&n);nes_step(&n);assert(n.a==128&&(n.p&(N|V))==(N|V));nes_step(&n);nes_step(&n);nes_step(&n);assert(n.a==128);
 short b[800];n.audiocount=0;wr(&n,0x4015,1);wr(&n,0x4000,31);wr(&n,0x4002,200);wr(&n,0x4003,8);apuclock(&n,30000);nes_audio(&n,b,800);assert(b[0]!=0);
 puts("PASS: ROM, 15 frames, graphics, controller, PPU aliases, CPU and audio");
}
