#include <stdio.h>
#include <assert.h>
#include <string.h>
#include "../XNES/nes.c"
#include "../XNES/save.h"
static Nes n;
static void init(u32 mapper){
 memset(&n,0,sizeof n);u8 h[16]={'N','E','S',26,8,8,0,0};h[6]=(mapper&15)<<4;h[7]=mapper&240;
 assert(nes_header(&n,h));for(u32 i=0;i<n.prgsize;i++)n.prg[i]=i/8192;for(u32 i=0;i<n.chrsize;i++)n.chr[i]=i/1024;nes_reset(&n);
}
static void serial(u16 a,u8 v){for(int k=0;k<5;k++)wr(&n,a,(v>>k)&1);}
int main(void){
 init(1);assert(rd(&n,0xc000)==14);serial(0xe000,3);assert(rd(&n,0x8000)==6);serial(0x8000,0x1e);assert(n.mirror==1);serial(0xa000,5);assert(pr(&n,0)==20);
 init(4);wr(&n,0x8000,6);wr(&n,0x8001,3);assert(rd(&n,0x8000)==3&&rd(&n,0xe000)==15);wr(&n,0x8000,0x46);assert(rd(&n,0xc000)==3&&rd(&n,0x8000)==14);
 wr(&n,0x8000,2);wr(&n,0x8001,9);assert(pr(&n,0x1000)==9);wr(&n,0xa001,0);wr(&n,0x6000,99);assert(!rd(&n,0x6000));
 wr(&n,0xc000,2);wr(&n,0xc001,0);wr(&n,0xe001,0);n.mask=8;tick(&n,341);assert(n.irqrequest);wr(&n,0xe000,0);assert(!n.irqrequest);
 init(7);wr(&n,0x8000,0x12);assert(rd(&n,0x8000)==8&&n.mirror==4);
 init(9);wr(&n,0xb000,2);wr(&n,0xc000,3);assert(pr(&n,0)==8);pr(&n,0xfe8);assert(pr(&n,0)==12);
 init(10);wr(&n,0xa000,3);assert(rd(&n,0x8000)==6);wr(&n,0xd000,2);wr(&n,0xe000,3);assert(pr(&n,0x1000)==8);pr(&n,0x1fe8);assert(pr(&n,0x1000)==12);
 init(11);wr(&n,0x8000,0x21);assert(rd(&n,0x8000)==4&&pr(&n,0)==16);
 init(71);wr(&n,0xc000,3);assert(rd(&n,0x8000)==6&&rd(&n,0xc000)==14);
 init(66);wr(&n,0x8000,0x21);assert(rd(&n,0x8000)==8&&pr(&n,0)==8);
 init(2);wr(&n,0x4015,1);wr(&n,0x4000,0);wr(&n,0x4003,0);quarter(&n);assert(n.env[0]==15&&n.length[0]==10);half(&n);assert(n.length[0]==9);wr(&n,0x4015,0);assert(!n.length[0]);
 wr(&n,0x4017,0);apuclock(&n,29828);assert(rd(&n,0x4015)&64);assert(!(rd(&n,0x4015)&64));
 n.prg[6*16384]=255;wr(&n,0x4010,0x8f);wr(&n,0x4012,0);wr(&n,0x4013,0);wr(&n,0x4015,16);apuclock(&n,432);assert(n.dmcirq&&!n.dmcleft);
 n.battery=1;n.sram[100]=42;u8 data[496];u32 len=nes_save_encode(&n,data);assert(len);n.sram[100]=0;assert(nes_save_decode(&n,data,len)&&n.sram[100]==42);data[len-1]^=1;assert(!nes_save_decode(&n,data,len)&&n.sram[100]==42);
 for(u32 op=0;op<256;op++){n.halt=0;n.pc=0;n.p=I|U;n.x=n.y=0;n.ram[0]=op;n.ram[1]=0;n.ram[2]=0;n.nmi=0;nes_step(&n);int jam=op==2||op==0x12||op==0x22||op==0x32||op==0x42||op==0x52||op==0x62||op==0x72||op==0x92||op==0xb2||op==0xd2||op==0xf2;if(n.halt!=jam)printf("Opcode %02x halted=%d\n",op,n.halt);assert(n.halt==jam);}
 init(2);n.mask=30;n.ctrl=0;n.v=0;n.nt[0]=1;n.chr[16]=255;n.chr[32]=255;for(u32 i=0;i<64;i++)n.oam[i*4]=240;n.oam[0]=255;n.oam[1]=2;n.oam[3]=3;render(&n,0);assert(n.hitdot==4);n.line_rendered=1;tick(&n,1);assert(!(n.status&64));tick(&n,1);assert(n.status&64);
 init(2);n.region=1;n.pc=0;n.ram[0]=0x4c;n.ram[1]=0;n.ram[2]=0;nes_frame(&n);assert(n.frame==1&&n.audiocount>=950&&n.audiocount<=970);
 puts("PASS: MMC1/MMC3/AxROM/MMC2/MMC4/Color Dreams/GxROM/Camerica, APU IRQ/DMC/envelopes, SRAM, 256 opcode dispatch, sprite 0 timing, PAL");
}
