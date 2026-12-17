#include <stdio.h>
#include <assert.h>
#include <string.h>
#include "../XSNES/snes.c"
#include "../XSNES/save.h"
static Snes n;
static Apu a;
static u8 rom[32768];
int main(void){
 for(int op=0;op<256;op++){memset(&a,0,sizeof a);a.pc=0x200;a.x=1;a.ram[0x200]=op;apu_step(&a);assert(!a.halt||op==0xef||op==0xff);}
 memset(&a,0,sizeof a);a.pc=0x200;a.ram[0x200]=0x8f;a.ram[0x201]=0x81;a.ram[0x202]=0x02;a.ram[0x203]=0x0b;a.ram[0x204]=2;apu_step(&a);apu_step(&a);assert(a.ram[2]==2&&(a.p&1));
 n.rom=rom;n.size=sizeof rom;n.sramsize=2048;write8(&n,0x700010,0x55);assert(read8(&n,0xf00010)==0x55);
 u8 buf[496];u32 len=save_encode(&n,buf);assert(len);n.sram[16]=0;assert(save_decode(&n,buf,len)&&n.sram[16]==0x55);buf[len-1]^=1;assert(!save_decode(&n,buf,len)&&n.sram[16]==0x55);
 for(u32 i=0;i<n.sramsize;i++)n.sram[i]=i&1;
 assert(!save_encode(&n,buf));
 // Direct HDMA: 2 lines same brightness, then repeat 2 independent values.
 n.ram[0x1000]=2;n.ram[0x1001]=15;n.ram[0x1002]=0x82;n.ram[0x1003]=8;n.ram[0x1004]=4;n.ram[0x1005]=0;
 write8(&n,0x4300,0);write8(&n,0x4301,0);write8(&n,0x4302,0);write8(&n,0x4303,0x10);write8(&n,0x4304,0x7e);write8(&n,0x420c,1);hdma_init(&n);n.cg[0]=31;
 for(u32 y=0;y<5;y++){hdma_line(&n);render_line(&n,y);}
 assert(n.pixels[0]==0xff0000&&n.pixels[256]==0xff0000&&n.pixels[512]==0x880000&&n.pixels[768]==0x440000&&n.pixels[1024]==0x440000&&!n.hdma_active);
 // Indirect mode 2 uses two writes to the same register.
 n.ram[0x1000]=0x81;n.ram[0x1001]=0;n.ram[0x1002]=0x11;n.ram[0x1003]=0;n.ram[0x1100]=0x34;n.ram[0x1101]=0x12;
 write8(&n,0x4300,0x42);write8(&n,0x4301,0x1b);write8(&n,0x4307,0x7e);hdma_init(&n);hdma_line(&n);assert(n.m7[0]==0x1234);
 write8(&n,0x4202,17);write8(&n,0x4203,15);assert(read16(&n,0x4216)==255);
 write8(&n,0x4204,0x34);write8(&n,0x4205,0x12);write8(&n,0x4206,10);assert(read16(&n,0x4214)==466&&read16(&n,0x4216)==0);
 puts("PASS: 256 SPC opcodes dispatch; selected flags; direct/indirect HDMA; raster colors; SRAM RLE; math registers");
}
