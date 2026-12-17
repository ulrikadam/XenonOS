#ifndef NES_H
#define NES_H
#include "xenonos.h"
typedef unsigned short u16;
typedef struct {
 u8 prg[524288],chr[262144],ram[2048],nt[4096],pal[32],oam[256],sram[8192];
 u32 prgsize,chrsize,mapper,bank,chrbank,mirror,chr_ram,chrram_at,chrram_size;
 u8 a,x,y,s,p,ctrl,mask,status,oamaddr,latch,buffer,open,scrollx,scrolly;
 u16 pc,v,t;
 u8 pad[2],shift[2],strobe,nmi,halt,illegal;
 u32 cycles,dot,line,frame;
 u16 hitdot; u8 overflow,line_rendered;
 u32 pixels[256*240];
 u8 apu[24];
 u32 phase[3],noise_phase,noise;
 u8 region,battery,four,trainer,mmcshift,mmcctrl,mmcchr0,mmcchr1,mmcprg,mmcsel,mmcreg[8],ramctl,irqreload,irqcount,irqpending,irqenable,irqrequest;
 u8 xreg[16],xcmd,guessed; u16 xirq; /* 1.2: mappers 30, 32, 37, 69, 118, 119, 144, 232 */
 u8 length[4],env[4],envdiv[4],envstart[4],sweepdiv[2],sweepreload[2],linear,linearreload,frameirq,dmcirq,apustep,dmcshift,dmcbits,dmcvalue;
 u16 dmcaddr,dmcleft;
 u32 apucycles,samplefrac,dmctimer,clockfrac,audiocount;
 short audio[1000];
} Nes;
int nes_header(Nes *n,const u8 *h);
void nes_reset(Nes *n);
void nes_step(Nes *n);
void nes_frame(Nes *n);
void nes_audio(Nes *n,short *out,u32 count);
#endif
