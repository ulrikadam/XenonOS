#include <stdio.h>
#include <assert.h>
#include <string.h>
#include "../XSNES/snes.c"
static Snes n;
static u8 rom[32768];
int main(void){
 rom[0x7fd5]=0x20;rom[0x7fd9]=2;rom[0x7ffd]=0x80;rom[0]=0xcb;
 assert(snes_load(&n,rom,sizeof rom)&&n.pal);
 write8(&n,0x2181,255);write8(&n,0x2182,255);write8(&n,0x2183,1);
 write8(&n,0x2180,0x55);write8(&n,0x2180,0x66);assert(n.ram[131071]==0x55&&n.ram[0]==0x66);
 write8(&n,0x2181,0);assert(read8(&n,0x2180)==0x66);
 n.vram[0]=0x12;n.vram[1]=0x34;n.vram[2]=0x56;n.vram[3]=0x78;
 write8(&n,0x2115,128);write8(&n,0x2116,0);write8(&n,0x2117,0);
 assert(read8(&n,0x2139)==0x12);assert(read8(&n,0x213a)==0x34);assert(read8(&n,0x2139)==0x56);assert(read8(&n,0x213a)==0x78);
 n.line=300;n.cycles=100;n.line_start=0;read8(&n,0x2137);
 assert(read8(&n,0x213c)==150&&read8(&n,0x213c)==0);
 assert(read8(&n,0x213d)==44&&read8(&n,0x213d)==1);
 assert((read8(&n,0x213f)&80)==80);
 n.cycles=0;n.framecycles=0;n.line_start=0;n.line=0;
 n.pad[0]=0x1234;write8(&n,0x4200,1);write8(&n,0x2133,4);
 snes_frame(&n);assert(n.line==311&&n.visible==239&&n.audiocount>=630&&n.audiocount<=650);
 assert(read16(&n,0x4218)==0x1234&&!n.joybusy);
 write8(&n,0x4207,100);write8(&n,0x4209,5);write8(&n,0x4200,48);
 snes_frame(&n);assert(n.irq&&read8(&n,0x4211)==128&&!n.irq);
 puts("PASS: PAL, overscan, WRAM port, VRAM read, H/V latch, autojoy, H/V IRQ");
}
