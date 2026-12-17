#ifndef SNES_H
#define SNES_H
#include "xenonos.h"
#include "apu.h"
typedef unsigned short u16;
typedef struct {
 const u8 *rom; u32 size,hirom,sramsize;
 u8 sram[131072];
 u8 ram[131072],vram[65536],cg[512],oam[544],io[256],dma[128];
 u16 a,x,y,s,d,pc,va,oa,scroll[8],pad[2],joyshift[2];
 u8 pb,db,p,e,ca,cl,scroll_latch,joy_strobe,halt,illegal,waiting,nmi,vblank;
 u32 cycles,line,frame,framecycles,fault;
 u8 hdma_active,hdma_left[8],hdma_repeat[8],hdma_first[8],irq;
 u16 hdma_table[8],hdma_indirect[8],dividend,quotient,remainder,vtime,htime; u8 multiplicand; u16 fixedcolor;
 u32 pixels[256*239];
 u32 wramaddr,line_start,visible; u16 hlat,vlat,vbuffer,autojoy[2]; u8 pal,hflip,vflip,latched,irq_fired,joybusy;
 Apu apu; u16 m7[8]; u8 m7latch; u32 apufrac,audiofrac,audiocount; short audio[650*2];
} Snes;
/* 0.11: a picture kept by the machine and drawn apart, by any thread. The machine's frame keeps, for each line, what
   its drawing reads; snes_picture_draw then draws lines [from, to) into `pixels` (256 a line): lines of one picture
   may be drawn by several threads at once, each its own, while the machine computes the next frame into another
   picture. The points are those snes_frame draws. */
#define SNES_LINES 239
typedef struct {u8 io[256],cg[512];u16 scroll[8],m7[8],oa,fixedcolor;} LineState;
typedef struct {
 LineState line[SNES_LINES];
 u8 vram[65536],oam[544];               /* As they were when the picture ended. */
 u32 pixels[256*SNES_LINES];
 u32 visible,kept,drawn,sealed,early;   /* Lines kept; those drawn already (the game wrote the video memory early). */
} Picture;
void snes_frame_kept(Snes*n,Picture*p);
void snes_picture_draw(Picture*p,u32 from,u32 to);
int snes_load(Snes*n,const u8*rom,u32 size);
void snes_step(Snes*n);
void snes_frame(Snes*n);
extern int snes_draw;          /* 0.8: 0, the next frame is computed but not drawn. */
#endif
