#include <stdio.h>
#include <assert.h>
#include <string.h>
#include "../XSNES/snes.c"
static Snes n;
static void color(u32 p,u16 v){n.cg[p*2]=v;n.cg[p*2+1]=v>>8;}
int main(void){
 // Main screen BG1 red, sub screen BG2 green. Mode 1, two distinct tile bases.
 n.io[0]=15;n.io[5]=1;n.io[7]=0x10;n.io[8]=0x14;n.io[0x0b]=0x10;
 n.vram[0x2000]=1;n.vram[0x2800]=1;n.vram[32]=0xff;n.vram[0x2000+32]=0xff; // BG2 tile base overlaps map, but tile1 distinct
 // move BG2 graphics to $4000, avoid map.
 n.io[0x0b]=0x20;n.vram[0x4000+32]=0xff;n.vram[0x2801]=4;
 color(1,31);color(17,31<<5);n.io[0x2c]=1;n.io[0x2d]=2;
 n.io[0x31]=1;n.io[0x30]=2;render_line(&n,0);assert(n.pixels[0]==0xffff00);
 n.io[0x31]=0x41;render_line(&n,0);assert(n.pixels[0]==0x7b7b00);
 // Window hides BG1 in first four pixels.
 n.io[0x31]=0;n.io[0x23]=2;n.io[0x26]=0;n.io[0x27]=3;n.io[0x2e]=1;render_line(&n,0);
 assert(n.pixels[0]==0&&n.pixels[4]==0xff0000);
 // Fixed color add via COLDATA; no sub-screen enabled.
 n.io[0x2e]=0;n.io[0x30]=0;n.io[0x31]=1;write8(&n,0x2132,0x9f);render_line(&n,0);assert(n.pixels[0]==0xff00ff);
 // Sprite lowest vs highest priority against BG1.
 n.io[0x31]=0;n.io[0x2c]=17;n.io[1]=1;for(int i=0;i<128;i++)n.oam[i*4+1]=240;
 n.oam[1]=0;n.oam[2]=1;n.oam[3]=0;color(129,31<<5);
 n.vram[0x4000+32]=0xff;n.vram[0x2001]=0x20;render_line(&n,0);assert(n.pixels[0]==0xff0000);
 n.oam[3]=0x30;render_line(&n,0);assert(n.pixels[0]==0x00ff00);
 // DSP FIR newest-sample coefficient, echo read, signed stereo, no echo RAM overwrite.
 Apu*a=&n.apu;apu_reset(a);a->dsp[0x6c]=32;a->dsp[0x6d]=0x20;a->dsp[0x7d]=1;a->dsp[0x7f]=64;a->dsp[0x2c]=64;a->dsp[0x3c]=64;
 a->ram[0x2000]=0;a->ram[0x2001]=0x40;a->ram[0x2002]=0;a->ram[0x2003]=0xc0;short pcm[2];apu_audio(a,pcm,1);
 assert(pcm[0]==4096&&pcm[1]==-4096&&a->ram[0x2001]==0x40&&a->echo_pos==4);
 // CPU immediate width and branch penalty.
 n.pc=0;n.p=M|X;n.ram[0]=0xa9;n.ram[1]=42;n.ram[2]=0xd0;n.ram[3]=0;n.cycles=0;snes_step(&n);assert(n.cycles==2&&n.a==42);snes_step(&n);assert(n.cycles==5);
 puts("PASS: screen composition, color math, windows, OBJ priority, signed echo FIR and CPU timing");
}
