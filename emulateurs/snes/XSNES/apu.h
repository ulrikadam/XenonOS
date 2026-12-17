#ifndef XSNES_APU_H
#define XSNES_APU_H
#include "xenonos.h"
typedef struct {unsigned short addr,loop; u32 phase,envclock; int env; u8 envstate; int prev,prev2,sample; u8 index,header,active;} Voice;
typedef struct {u8 ram[65536],dsp[128],in[4],out[4],a,x,y,s,p,control,reg,boot,halt,illegal,index; unsigned short pc,upload; int debt; u32 fault,cycles,tdiv[3],stage[3]; u8 counter[3]; Voice voice[8]; unsigned short echo_pos,noise; u32 noiseclock,echo_index; int echo_hist[2][8];} Apu;
void apu_reset(Apu*a);
void apu_port(Apu*a,u32 p,u8 v);
void apu_step(Apu*a);
void apu_run(Apu*a,u32 cycles);
void apu_audio(Apu*a,short*out,u32 frames);
#endif
