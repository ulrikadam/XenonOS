#include "apu.h"
typedef unsigned short u16;
enum{C=1,Z=2,I=4,H=8,B=16,P=32,V=64,N=128};
static u16 rw(Apu*a,u16 p){return a->ram[p]|((u16)a->ram[(u16)(p+1)]<<8);}
static int signed8(u8 v){return (v&128)?(int)v-256:v;}
static int clamp(int x){return x>32767?32767:x< -32768?-32768:x;}
static void dswrite(Apu*a,u8 r,u8 v){
 if(r>=128)return;
 if(r==0x7c){a->dsp[r]=0;return;}
 a->dsp[r]=v;
 if(r==0x4c)for(u32 i=0;i<8;i++)if(v&(1<<i)){
 Voice *q=&a->voice[i];u16 dir=(a->dsp[0x5d]<<8)+4*a->dsp[i*16+4];q->addr=rw(a,dir);q->loop=rw(a,dir+2);q->phase=0;q->envclock=0;q->env=0;q->envstate=0;q->prev=q->prev2=q->sample=0;q->index=16;q->header=0;q->active=1;a->dsp[0x7c]&=~(1<<i);}
 if(r==0x5c)for(u32 i=0;i<8;i++)if(v&(1<<i))a->voice[i].envstate=3;
}
static u8 rd(Apu*a,u16 p){
 if(p==0xf2)return a->reg;
 if(p==0xf3)return a->dsp[a->reg&127];
 if(p>=0xf4&&p<=0xf7)return a->in[p-0xf4];
 if(p>=0xfd&&p<=0xff){u8 v=a->counter[p-0xfd];a->counter[p-0xfd]=0;return v;}
 /* 0.7: with the boot ROM shown ($F1 bit 7), its reset vector reads $FFC0: JMP [$FFFE+X] starts it again. */
 if(p>=0xfffe&&(a->control&128))return p==0xfffe?0xc0:0xff;
 return a->ram[p];
}
static void wr(Apu*a,u16 p,u8 v){
 a->ram[p]=v;
 if(p==0xf1){for(u32 i=0;i<3;i++)if((v&(1<<i))&&!(a->control&(1<<i)))a->counter[i]=a->stage[i]=a->tdiv[i]=0;if(v&16)a->in[0]=a->in[1]=0;if(v&32)a->in[2]=a->in[3]=0;a->control=v;}
 else if(p==0xf2)a->reg=v;else if(p==0xf3)dswrite(a,a->reg,v);else if(p>=0xf4&&p<=0xf7)a->out[p-0xf4]=v;
}
/* 0.7: the boot program's protocol, followed step by step as the SPC700 would poll its ports (no copyrighted
   IPL ROM bytes). 0.6 acted on the write to port 0 and read port 1 at once: a 16-bit write ($2140 then $2141)
   gave it the previous byte, so every upload was wrong and the sound program ran into empty memory.
   boot: 0 off, 1 waits for $CC, 2 takes a block's address, 3 waits for the first index 0, 4 takes bytes. */
enum{IPL_OFF,IPL_KICK,IPL_BLOCK,IPL_FIRST,IPL_BYTES};
static void ipl_enter(Apu*a,u16 at){
 if(at==0xffc0){a->s=0xef;for(u32 x=0xef;x;x--)a->ram[(a->p&P?256:0)|x]=0;}
 if(at<=0xffc9){a->out[0]=0xaa;a->out[1]=0xbb;}
 a->boot=at>=0xffef?IPL_BLOCK:at>=0xffda?IPL_BYTES:at>=0xffd6?IPL_FIRST:IPL_KICK;
}
void apu_reset(Apu*a){a->control=0xb0;a->p=0;a->dsp[0x6c]=0xe0;a->noise=0x4000;ipl_enter(a,0xffc0);}
static void wr(Apu*a,u16 p,u8 v);
static u32 ipl_step(Apu*a){
 switch(a->boot){
 case IPL_KICK:if(a->in[0]!=0xcc)return 7;a->boot=IPL_BLOCK;return 7;
 case IPL_BLOCK:{u16 at=a->in[2]|((u16)a->in[3]<<8);u8 kick=a->in[0],command=a->in[1];
  a->ram[0]=at;a->ram[1]=at>>8;a->out[0]=kick;
  if(command){a->boot=IPL_FIRST;return 20;}
  a->pc=at;a->a=0;a->x=0;a->y=0;a->p=(a->p&~(N|Z))|Z;a->boot=IPL_OFF;return 24;}
 case IPL_FIRST:if(a->in[0])return 7;a->index=0;a->boot=IPL_BYTES;return 7;
 default:{u8 port=a->in[0];
  if(port==a->index){u8 v=a->in[1];a->out[0]=a->index;wr(a,(u16)((a->ram[0]|((u16)a->ram[1]<<8))+a->index),v);
   if(++a->index)return 25;a->ram[1]++;if(!(a->ram[1]&128))return 30;port=a->in[0];}
  if(!((a->index-port)&128))return 7;
  a->boot=IPL_BLOCK;return 10;}
 }
}
void apu_port(Apu*a,u32 p,u8 v){a->in[p&3]=v;}
static u8 f(Apu*a){return rd(a,a->pc++);}
static u16 fw(Apu*a){u16 p=f(a);return p|((u16)f(a)<<8);}
static u16 dp(Apu*a,u8 v){return (a->p&P?256:0)|v;}
static u16 ind(Apu*a,u8 v){return rd(a,dp(a,v))|((u16)rd(a,dp(a,v+1))<<8);}
static void nz(Apu*a,u8 v){a->p=(a->p&~(N|Z))|(v&128)|(v?0:Z);}
static void push(Apu*a,u8 v){wr(a,0x100+a->s--,v);}
static u8 pop(Apu*a){return rd(a,0x100+ ++a->s);}
static void tick(Apu*a,u32 c){a->cycles+=c;for(u32 i=0;i<3;i++)if(a->control&(1<<i)){a->tdiv[i]+=c;u32 div=i==2?16:128,target=a->ram[0xfa+i];if(!target)target=256;while(a->tdiv[i]>=div){a->tdiv[i]-=div;if(++a->stage[i]>=target){a->stage[i]=0;a->counter[i]=(a->counter[i]+1)&15;}}}}
static u8 alu(Apu*a,u32 k,u8 l,u8 r){u32 t=0;switch(k){case 0:t=l|r;break;case 1:t=l&r;break;case 2:t=l^r;break;case 3:t=l-r;a->p=(a->p&~C)|(l>=r);break;case 4:case 5:{u8 v=k==5?~r:r;t=l+v+(a->p&C);a->p=(a->p&~(C|V|H))|(t>255?C:0)|((~(l^v)&(l^t)&128)?V:0)|(((l^v^t)&16)?H:0);break;}}nz(a,t);return t;}
/* 0.7: each instruction's length in SPC700 cycles (taken branches add 2), from the public opcode tables;
   0.6 counted 3 for most, so the sound program ran too slowly beside the main processor. */
static const u8 cyc[256]={
 2,8,4,5,3,4,3,6,2,6,5,4,5,4,6,8, 2,8,4,5,4,5,5,6,5,5,6,5,2,2,4,6,
 2,8,4,5,3,4,3,6,2,6,5,4,5,4,5,4, 2,8,4,5,4,5,5,6,5,5,6,5,2,2,3,8,
 2,8,4,5,3,4,3,6,2,6,4,4,5,4,6,6, 2,8,4,5,4,5,5,6,5,5,4,5,2,2,4,3,
 2,8,4,5,3,4,3,6,2,6,4,4,5,4,5,5, 2,8,4,5,4,5,5,6,5,5,5,5,2,2,3,6,
 2,8,4,5,3,4,3,6,2,6,5,4,5,2,4,5, 2,8,4,5,4,5,5,6,5,5,5,5,2,2,12,5,
 3,8,4,5,3,4,3,6,2,6,4,4,5,2,4,4, 2,8,4,5,4,5,5,6,5,5,5,5,2,2,3,4,
 3,8,4,5,4,5,4,7,2,5,6,4,5,2,4,9, 2,8,4,5,5,6,6,7,4,5,5,5,2,2,6,3,
 2,8,4,5,3,4,3,6,2,4,5,3,4,3,4,3, 2,8,4,5,4,5,5,6,3,4,5,4,2,2,4,3};
void apu_step(Apu*a){
 if(a->halt){tick(a,2);return;}
 if(!a->boot&&a->pc>=0xffc0&&(a->control&128))ipl_enter(a,a->pc);
 if(a->boot){tick(a,ipl_step(a));return;}
 u16 old=a->pc,q=0;u8 op=f(a),v=0;u32 c=cyc[op],k=op>>5;
 if((op&15)==1){push(a,a->pc>>8);push(a,a->pc);a->pc=rw(a,0xffde - 2*(op>>4));tick(a,c);return;}
 if((op&15)==2||(op&15)==3){u8 bit=1<<(op>>5);q=dp(a,f(a));v=rd(a,q);if((op&15)==2)wr(a,q,(op&16)?v&~bit:v|bit);else{int delta=signed8(f(a));if(!!(v&bit)==!(op&16)){a->pc+=delta;c+=2;}}tick(a,c);return;}
 if(k<6&&(op&15)==9){u8 l,r;if(op&16){q=dp(a,a->x);r=rd(a,dp(a,a->y));}else{r=rd(a,dp(a,f(a)));q=dp(a,f(a));}l=rd(a,q);v=alu(a,k,l,r);if(k!=3)wr(a,q,v);tick(a,c);return;}
 if(k<4&&((op&15)==11||((op&15)==12&&!(op&16)))){
 if((op&31)==11)q=dp(a,f(a));else if((op&31)==27)q=dp(a,f(a)+a->x);else q=fw(a);
 v=rd(a,q);u8 carry=a->p&C;a->p=(a->p&~C)|!!(v&(k<2?128:1));switch(k){case 0:v<<=1;break;case 1:v=(v<<1)|carry;break;case 2:v>>=1;break;case 3:v=(v>>1)|(carry<<7);break;}wr(a,q,v);nz(a,v);tick(a,c);return;}
 if(k<4&&(op&31)==28){v=a->a;u8 carry=a->p&C;a->p=(a->p&~C)|!!(v&(k<2?128:1));switch(k){case 0:v<<=1;break;case 1:v=(v<<1)|carry;break;case 2:v>>=1;break;case 3:v=(v>>1)|(carry<<7);break;}a->a=v;nz(a,v);tick(a,c);return;}
 if(k<6&&((op&15)>=4&&(op&15)<=8)){
 u8 m=op&31;switch(m){case 4:v=rd(a,dp(a,f(a)));break;case 5:v=rd(a,fw(a));break;case 6:v=rd(a,dp(a,a->x));break;case 7:v=rd(a,ind(a,f(a)+a->x));break;case 8:v=f(a);break;case 20:v=rd(a,dp(a,f(a)+a->x));break;case 21:v=rd(a,fw(a)+a->x);break;case 22:v=rd(a,fw(a)+a->y);break;case 23:v=rd(a,ind(a,f(a))+a->y);break;case 24:{v=f(a);q=dp(a,f(a));u8 t=alu(a,k,rd(a,q),v);if(k!=3)wr(a,q,t);tick(a,c);return;}default:break;}u8 t=alu(a,k,a->a,v);if(k!=3)a->a=t;tick(a,c);return;}
 if((op&31)==16){int d=signed8(f(a));u8 fs[4]={N,V,C,Z};if(!!(a->p&fs[op>>6])==((op>>5)&1)){a->pc+=d;c+=2;}tick(a,c);return;}
 switch(op){
 case 0x00:break;case 0xe8:a->a=f(a);nz(a,a->a);break;case 0xcd:a->x=f(a);nz(a,a->x);break;case 0x8d:a->y=f(a);nz(a,a->y);break;
 case 0x8f:v=f(a);wr(a,dp(a,f(a)),v);break;
 case 0xe4:q=dp(a,f(a));goto lda;case 0xe5:q=fw(a);goto lda;case 0xe6:q=dp(a,a->x);goto lda;case 0xe7:q=ind(a,f(a)+a->x);goto lda;case 0xf4:q=dp(a,f(a)+a->x);goto lda;case 0xf5:q=fw(a)+a->x;goto lda;case 0xf6:q=fw(a)+a->y;goto lda;case 0xf7:q=ind(a,f(a))+a->y;goto lda;case 0xbf:q=dp(a,a->x++);lda:a->a=rd(a,q);nz(a,a->a);break;
 case 0xc4:q=dp(a,f(a));goto sta;case 0xc5:q=fw(a);goto sta;case 0xc6:q=dp(a,a->x);goto sta;case 0xc7:q=ind(a,f(a)+a->x);goto sta;case 0xd4:q=dp(a,f(a)+a->x);goto sta;case 0xd5:q=fw(a)+a->x;goto sta;case 0xd6:q=fw(a)+a->y;goto sta;case 0xd7:q=ind(a,f(a))+a->y;goto sta;case 0xaf:q=dp(a,a->x++);sta:wr(a,q,a->a);break;
 case 0xf8:q=dp(a,f(a));goto ldx;case 0xe9:q=fw(a);goto ldx;case 0xf9:q=dp(a,f(a)+a->y);ldx:a->x=rd(a,q);nz(a,a->x);break;
 case 0xeb:q=dp(a,f(a));goto ldy;case 0xec:q=fw(a);goto ldy;case 0xfb:q=dp(a,f(a)+a->x);ldy:a->y=rd(a,q);nz(a,a->y);break;
 case 0xd8:q=dp(a,f(a));goto stx;case 0xc9:q=fw(a);goto stx;case 0xd9:q=dp(a,f(a)+a->y);stx:wr(a,q,a->x);break;
 case 0xcb:q=dp(a,f(a));goto sty;case 0xcc:q=fw(a);goto sty;case 0xdb:q=dp(a,f(a)+a->x);sty:wr(a,q,a->y);break;
 case 0x5d:a->x=a->a;nz(a,a->x);break;case 0x7d:a->a=a->x;nz(a,a->a);break;case 0xdd:a->a=a->y;nz(a,a->a);break;case 0xfd:a->y=a->a;nz(a,a->y);break;case 0x9d:a->x=a->s;nz(a,a->x);break;case 0xbd:a->s=a->x;break;
 case 0xba:v=f(a);a->a=rd(a,dp(a,v));a->y=rd(a,dp(a,v+1));a->p=(a->p&~(N|Z))|(a->y&128)|((a->a||a->y)?0:Z);break;
 case 0xda:v=f(a);wr(a,dp(a,v),a->a);wr(a,dp(a,v+1),a->y);break;
 case 0xfa:v=rd(a,dp(a,f(a)));wr(a,dp(a,f(a)),v);break;
 case 0x2f:{int d=signed8(f(a));a->pc+=d;break;}case 0x5f:a->pc=fw(a);break;case 0x1f:q=fw(a)+a->x;a->pc=rd(a,q)|((u16)rd(a,(u16)(q+1))<<8);break;
 case 0x3f:q=fw(a);push(a,a->pc>>8);push(a,a->pc);a->pc=q;break;case 0x6f:q=pop(a);a->pc=q|((u16)pop(a)<<8);break;
 case 0x0d:push(a,a->p);break;case 0x2d:push(a,a->a);break;case 0x4d:push(a,a->x);break;case 0x6d:push(a,a->y);break;case 0x8e:a->p=pop(a);break;case 0xae:a->a=pop(a);break;case 0xce:a->x=pop(a);break;case 0xee:a->y=pop(a);break;
 case 0x60:a->p&=~C;break;case 0x80:a->p|=C;break;case 0xed:a->p^=C;break;case 0x20:a->p&=~P;break;case 0x40:a->p|=P;break;case 0xe0:a->p&=~(V|H);break;case 0xa0:a->p|=I;break;case 0xc0:a->p&=~I;break;
 case 0xbc:nz(a,++a->a);break;case 0x9c:nz(a,--a->a);break;case 0x3d:nz(a,++a->x);break;case 0x1d:nz(a,--a->x);break;case 0xfc:nz(a,++a->y);break;case 0xdc:nz(a,--a->y);break;
 case 0xab:q=dp(a,f(a));goto inc;case 0xbb:q=dp(a,f(a)+a->x);goto inc;case 0xac:q=fw(a);inc:v=rd(a,q)+1;wr(a,q,v);nz(a,v);break;
 case 0x8b:q=dp(a,f(a));goto dec;case 0x9b:q=dp(a,f(a)+a->x);goto dec;case 0x8c:q=fw(a);dec:v=rd(a,q)-1;wr(a,q,v);nz(a,v);break;
 case 0xc8:alu(a,3,a->x,f(a));break;case 0xad:alu(a,3,a->y,f(a));break;
 case 0x6e:q=dp(a,f(a));v=rd(a,q)-1;wr(a,q,v);{int d=signed8(f(a));if(v){a->pc+=d;c+=2;}}break;
 case 0xfe:{int d=signed8(f(a));if(--a->y){a->pc+=d;c+=2;}}break;
 case 0x2e:case 0xde:q=dp(a,f(a)+(op==0xde?a->x:0));{int d=signed8(f(a));if(a->a!=rd(a,q)){a->pc+=d;c+=2;}}break;
 case 0xcf:q=a->a*a->y;a->a=q;a->y=q>>8;nz(a,a->y);break;
 case 0x0a:case 0x2a:case 0x4a:case 0x6a:case 0x8a:case 0xaa:case 0xca:case 0xea:{u16 operand=fw(a);q=operand&8191;u8 bit=1<<(operand>>13),val=rd(a,q);int b=!!(val&bit),carry=a->p&C;switch(op){case 0x0a:carry|=b;break;case 0x2a:carry|=!b;break;case 0x4a:carry&=b;break;case 0x6a:carry&=!b;break;case 0x8a:carry^=b;break;case 0xaa:carry=b;break;case 0xca:wr(a,q,carry?val|bit:val&~bit);break;case 0xea:wr(a,q,val^bit);break;}a->p=(a->p&~C)|carry;break;}
 case 0x1a:case 0x3a:{v=f(a);u16 word=ind(a,v)+(op==0x3a?1:-1);wr(a,dp(a,v),word);wr(a,dp(a,v+1),word>>8);a->p=(a->p&~(N|Z))|((word>>8)&128)|(word?0:Z);break;}
 case 0x5a:case 0x7a:case 0x9a:{u32 ya=a->a|((u32)a->y<<8),w=ind(a,f(a)),r=op==0x7a?ya+w:ya-w;u32 carry=op==0x7a?r>65535:ya>=w;a->p=(a->p&~(C|N|Z))|carry|((r>>8)&128)|((r&65535)?0:Z);if(op!=0x5a){a->p=(a->p&~(V|H))|((op==0x7a?~(ya^w)&(ya^r):(ya^w)&(ya^r))&32768?V:0)|((op==0x7a?((ya&4095)+(w&4095)>4095):((ya&4095)>=(w&4095)))?H:0);a->a=r;a->y=r>>8;}break;}
 case 0x0e:case 0x4e:q=fw(a);v=rd(a,q);nz(a,a->a-v);wr(a,q,op==0x0e?v|a->a:v&~a->a);break;
 case 0x0f:push(a,a->pc>>8);push(a,a->pc);push(a,a->p);a->p=(a->p|B)&~I;a->pc=rw(a,0xffde);break;
 case 0x7f:a->p=pop(a);q=pop(a);a->pc=q|((u16)pop(a)<<8);break;
 case 0x4f:v=f(a);push(a,a->pc>>8);push(a,a->pc);a->pc=0xff00|v;break;
 case 0x1e:alu(a,3,a->x,rd(a,fw(a)));break;case 0x3e:alu(a,3,a->x,rd(a,dp(a,f(a))));break;
 case 0x5e:alu(a,3,a->y,rd(a,fw(a)));break;case 0x7e:alu(a,3,a->y,rd(a,dp(a,f(a))));break;
 case 0x9e:{u32 ya=a->a|((u32)a->y<<8),x=a->x,y=a->y;a->p=(a->p&~(V|H))|(y>=x?V:0)|((y&15)>=(x&15)?H:0);if(y<2*x){a->a=ya/x;a->y=ya%x;}else{a->a=255-(ya-x*512)/(256-x);a->y=x+(ya-x*512)%(256-x);}nz(a,a->a);break;}
 case 0x9f:a->a=(a->a>>4)|(a->a<<4);nz(a,a->a);break;
 case 0xdf:if((a->p&C)||a->a>0x99){a->a+=0x60;a->p|=C;}if((a->p&H)||(a->a&15)>9)a->a+=6;nz(a,a->a);break;
 case 0xbe:if(!(a->p&C)||a->a>0x99){a->a-=0x60;a->p&=~C;}if(!(a->p&H)||(a->a&15)>9)a->a-=6;nz(a,a->a);break;
 case 0xef:case 0xff:a->halt=1;break;
 default:a->halt=1;a->illegal=op;a->fault=old;break;
 }tick(a,c);
}
void apu_run(Apu*a,u32 cycles){a->debt+=(int)cycles;while(a->debt>0){u32 start=a->cycles;apu_step(a);a->debt-=(int)(a->cycles-start);}}
static int decode(Apu*a,Voice*q,u32 i){
 if(q->index==16){if(q->header&1){a->dsp[0x7c]|=1<<i;if(q->header&2)q->addr=q->loop;else{q->active=0;return 0;}}q->header=a->ram[q->addr++];q->index=0;}
 u8 b=a->ram[(u16)(q->addr+q->index/2)];int n=(q->index&1)?b&15:b>>4;if(n&8)n-=16;u32 shift=q->header>>4;int v=shift<=12?n*(1<<shift)/2:(n<0?-2048:0);
 switch((q->header>>2)&3){case 1:v+=q->prev*15/16;break;case 2:v+=q->prev*61/32-q->prev2*15/16;break;case 3:v+=q->prev*115/64-q->prev2*13/16;break;}
 v=clamp(v);q->prev2=q->prev;q->prev=v;if(++q->index==16)q->addr+=8;return v;
}
static int envelope(Voice*q,const u8*d){
 static const u16 period[32]={0,2048,1536,1280,1024,768,640,512,384,320,256,192,160,128,96,80,64,48,40,32,24,20,16,12,10,8,6,5,4,3,2,1};
 if(q->envstate==3){q->env-=8;if(q->env<=0){q->env=0;q->active=0;}return q->env;}
 if(!(d[5]&128)&&!(d[7]&128)){q->env=(d[7]&127)*16;return q->env;}
 u32 rate,kind;
 if(d[5]&128){if(q->envstate==0){rate=(d[5]&15)*2+1;kind=0;}else if(q->envstate==1){rate=((d[5]>>4)&7)*2+16;kind=2;}else{rate=d[6]&31;kind=2;}}
 else{rate=d[7]&31;kind=(d[7]>>5)&3;kind=kind==0?1:kind==1?2:kind==2?0:3;}
 if(rate&&++q->envclock>=period[rate]){q->envclock=0;switch(kind){case 0:q->env+=((d[5]&128)&&rate==31)?1024:32;break;case 1:q->env-=32;break;case 2:q->env-=((q->env-1)>>8)+1;break;case 3:q->env+=q->env>=1536?8:32;break;}
 if(q->env>=2047){q->env=2047;if((d[5]&128)&&q->envstate==0)q->envstate=1;}if(q->env<0)q->env=0;
 if((d[5]&128)&&q->envstate==1&&q->env<=((d[6]>>5)+1)*256)q->envstate=2;}
 return q->env;
}
void apu_audio(Apu*a,short*out,u32 frames){
 static const u16 period[32]={0,2048,1536,1280,1024,768,640,512,384,320,256,192,160,128,96,80,64,48,40,32,24,20,16,12,10,8,6,5,4,3,2,1};
 for(u32 j=0;j<frames;j++){
 int l=0,r=0,el=0,er=0,prior=0;u32 rate=a->dsp[0x6c]&31;
 if(rate&&++a->noiseclock>=period[rate]){a->noiseclock=0;u32 feedback=(a->noise^(a->noise>>1))&1;a->noise=(a->noise>>1)|(feedback<<14);}
 int noise=(short)(a->noise<<1);
 for(u32 i=0;i<8;i++){Voice*q=&a->voice[i];u8*d=a->dsp+i*16;if(!q->active){prior=0;d[8]=d[9]=0;continue;}
 int pitch=d[2]|((d[3]&63)<<8);
 if(i&&(a->dsp[0x2d]&(1<<i))){pitch+=pitch*prior/32768;if(pitch<0)pitch=0;if(pitch>16383)pitch=16383;}
 q->phase+=pitch;while(q->phase>=4096&&q->active){q->phase-=4096;q->sample=decode(a,q,i);}
 int env=envelope(q,d),sample=(a->dsp[0x3d]&(1<<i))?noise:q->prev2+(q->sample-q->prev2)*(int)q->phase/4096;
 int v=sample*env/2048;prior=v;d[8]=env>>4;d[9]=v>>8;
 int vl=v*signed8(d[0])/128,vr=v*signed8(d[1])/128;l+=vl;r+=vr;if(a->dsp[0x4d]&(1<<i)){el+=vl;er+=vr;}
 }
 u16 ptr=(u16)((a->dsp[0x6d]<<8)+a->echo_pos);a->echo_index=(a->echo_index+1)&7;
 a->echo_hist[0][a->echo_index]=(short)rw(a,ptr);a->echo_hist[1][a->echo_index]=(short)rw(a,ptr+2);
 int fl=0,fr=0;for(u32 t=0;t<8;t++){u32 idx=(a->echo_index+1+t)&7;int gain=signed8(a->dsp[15+t*16]);fl+=a->echo_hist[0][idx]*gain/128;fr+=a->echo_hist[1][idx]*gain/128;}fl=clamp(fl);fr=clamp(fr);
 if(!(a->dsp[0x6c]&32)){u16 left=(u16)clamp(el+fl*signed8(a->dsp[0x0d])/128),right=(u16)clamp(er+fr*signed8(a->dsp[0x0d])/128);a->ram[ptr]=left;a->ram[(u16)(ptr+1)]=left>>8;a->ram[(u16)(ptr+2)]=right;a->ram[(u16)(ptr+3)]=right>>8;}
 u32 delay=(a->dsp[0x7d]&15)*2048;a->echo_pos+=4;if(!delay||a->echo_pos>=delay)a->echo_pos=0;
 l=l*signed8(a->dsp[0x0c])/128+fl*signed8(a->dsp[0x2c])/128;r=r*signed8(a->dsp[0x1c])/128+fr*signed8(a->dsp[0x3c])/128;
 if(a->dsp[0x6c]&0xc0)l=r=0;
 out[j*2]=clamp(l);out[j*2+1]=clamp(r);
 }
}
