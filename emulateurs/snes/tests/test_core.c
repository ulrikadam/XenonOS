#include <stdio.h>
#include <assert.h>
#include "../XSNES/snes.c"
static Snes n;
static u8 rom[32768];
int main(int argc,char **argv){
 assert(argc==2);FILE *f=fopen(argv[1],"rb");assert(f);assert(fread(rom,1,sizeof rom,f)==sizeof rom);fclose(f);
 assert(snes_load(&n,rom,sizeof rom));assert(n.pc==0x8000);
 for(int i=0;i<5;i++)snes_frame(&n);
 if(n.halt)printf("halt %02x at %06x\n",n.illegal,n.fault);
 assert(!n.halt&&n.frame==5&&n.io[0]==15&&n.e==0&&n.s==0x1fff);
 assert(n.vram[32]==0x55&&n.vram[0x2002]==1&&n.cg[3]==0x7c);
 u32 nonzero=0;for(int i=0;i<256*224;i++)nonzero+=n.pixels[i]!=0;assert(nonzero>10000);
 u8 old=n.ram[0];n.pad[0]=0x100;for(int i=0;i<4;i++)snes_frame(&n);
 assert(n.ram[0]==(u8)(old+4)&&n.scroll[0]==n.ram[0]);
 // 16-bit binary arithmetic and stack.
 n.pc=0;n.pb=0;n.p=0;n.ram[0]=0xa9;n.ram[1]=0xff;n.ram[2]=0x7f;n.ram[3]=0x69;n.ram[4]=1;n.ram[5]=0;n.ram[6]=0x48;n.ram[7]=0x68;
 snes_step(&n);snes_step(&n);assert(n.a==0x8000&&(n.p&(N|V))==(N|V));u16 s=n.s;snes_step(&n);snes_step(&n);assert(n.s==s&&n.a==0x8000);
 puts("PASS: LoROM, native CPU, DMA, CGRAM, VRAM, background, scrolling, 16-bit arithmetic and stack");
}
