#include "snes.h"
enum{C=1,Z=2,I=4,D=8,X=16,M=32,V=64,N=128};
static u8 read8(Snes*n,u32 a);
static void write8(Snes*n,u32 a,u8 v);
static u16 read16(Snes*n,u32 a){return read8(n,a)|((u16)read8(n,(a&0xff0000)|((a+1)&65535))<<8);}
static void write16(Snes*n,u32 a,u16 v){write8(n,a,v);write8(n,(a&0xff0000)|((a+1)&65535),v>>8);}
static u8 vr(Snes*n,u32 a){return n->vram[a&65535];}
static u16 vw(Snes*n,u32 a){return vr(n,a)|((u16)vr(n,a+1)<<8);}
/* 0.11: the lines' drawing apart from the machine (further down). */
static Picture*keeping;
static void early(Snes*n);
static u32 vstep(Snes*n){u8 b=n->io[0x15]&3;return b==0?1:b==1?32:128;}
static u32 vaddr(Snes*n){u32 a=n->va;switch((n->io[0x15]>>2)&3){case 1:a=(a&0xff00)|((a&31)<<3)|((a>>5)&7);break;case 2:a=(a&0xfe00)|((a&63)<<3)|((a>>6)&7);break;case 3:a=(a&0xfc00)|((a&127)<<3)|((a>>7)&7);break;}return (a*2)&65535;}
static int sram_offset(Snes*n,u32 a){
 u32 b=(a>>16)&127,o=a&65535;
 if(!n->sramsize)return -1;
 if(!n->hirom&&b>=112&&b<=125&&o<32768)return ((b-112)*32768+o)&(n->sramsize-1);
 if(n->hirom&&b>=32&&b<=63&&o>=0x6000&&o<0x8000)return ((b-32)*8192+o-0x6000)&(n->sramsize-1);
 return -1;
}
static u32 dot(Snes*n){u32 d=(n->cycles-n->line_start)*3/2;return d>340?340:d;}
static void latch(Snes*n){n->hlat=dot(n);n->vlat=n->line;n->latched=1;n->hflip=n->vflip=0;}
static u8 read8(Snes*n,u32 a){
 a&=0xffffff;u32 b=a>>16,o=a&65535;
 if(b==126||b==127)return n->ram[a&131071];
 int so=sram_offset(n,a);if(so>=0)return n->sram[so];
 if(!(b&64)&&o<0x8000){             /* 0.8: above $8000 only the ROM: straight there. */
 if(o<8192)return n->ram[o];
 if(o>=0x2140&&o<=0x217f)return n->apu.out[o&3];
 if(o>=0x2134&&o<=0x2136){int product=(short)n->m7[0]*(signed char)(n->m7[1]>>8);return (u32)product>>((o-0x2134)*8);}
 if(o==0x4210){u8 r=n->io[0xf0];n->io[0xf0]=0;return r|2;}
 if(o==0x4211){u8 r=n->irq?128:0;n->irq=0;return r;}
 if(o==0x4212)return (n->vblank?128:0)|(dot(n)>=274?64:0)|(n->joybusy?1:0);
 if(o==0x2180){u8 v=n->ram[n->wramaddr];n->wramaddr=(n->wramaddr+1)&131071;return v;}
 if(o==0x2137){latch(n);return 0;}
 if(o==0x2138){u8 v=n->oam[n->oa%544];n->oa=(n->oa+1)%544;return v;}
 if(o==0x213b){u8 v=n->cg[n->ca*2+n->cl];if(n->cl)n->ca++;n->cl^=1;return v;}
 if(o==0x213c){u8 v=n->hflip?(n->hlat>>8)&1:n->hlat;n->hflip^=1;return v;}
 if(o==0x213d){u8 v=n->vflip?(n->vlat>>8)&1:n->vlat;n->vflip^=1;return v;}
 if(o==0x213e)return 1;
 if(o==0x213f){u8 v=3|(n->pal?16:0)|(n->latched?64:0)|((n->frame&1)?128:0);n->latched=n->hflip=n->vflip=0;return v;}
 if(o>=0x4214&&o<=0x4217)return (o<0x4216?n->quotient:n->remainder)>>((o&1)*8);
 if(o>=0x4218&&o<=0x421b)return n->autojoy[(o-0x4218)/2]>>((o&1)*8);
 if(o==0x4016||o==0x4017){u32 j=o&1;u16 v=n->joy_strobe?n->pad[j]:n->joyshift[j];if(!n->joy_strobe)n->joyshift[j]=(v<<1)|1;return v>>15;}
 if(o==0x2139||o==0x213a){u8 r=n->vbuffer>>((o==0x213a)*8);if(!!(n->io[0x15]&128)==(o==0x213a)){n->va+=vstep(n);n->vbuffer=vw(n,vaddr(n));}return r;}
 if(o>=0x4300&&o<0x4380)return n->dma[o-0x4300];
 if(o<0x8000)return 0;
 }
 if(n->size){u32 pos=n->hirom?((b&63)*65536+o):((b&127)*32768+(o&32767));return n->rom[(n->size&(n->size-1))?pos%n->size:pos&(n->size-1)];}return 0;
}
static void dma_run(Snes*n,u8 mask){
 static const u8 pattern[8][4]={{0,0,0,0},{0,1,0,1},{0,0,0,0},{0,0,1,1},{0,1,2,3},{0,1,0,1},{0,0,0,0},{0,0,1,1}};
 for(u32 j=0;j<8;j++)if(mask&(1<<j)){u8 *r=n->dma+j*16;u32 len=r[5]|(r[6]<<8);if(!len)len=65536;u16 a=r[2]|(r[3]<<8);for(u32 k=0;k<len;k++){u32 src=((u32)r[4]<<16)|a,dst=0x2100+((r[1]+pattern[r[0]&7][k&3])&255);if(r[0]&128)write8(n,src,read8(n,dst));else write8(n,dst,read8(n,src));if(!(r[0]&8))a+=(r[0]&16)?-1:1;}r[2]=a;r[3]=a>>8;r[5]=r[6]=0;n->cycles+=(len*8+8)/6;} /* 0.7: 8 master clocks a byte and 8 a channel (0.6: 12 a byte) */
}
static void hdma_init(Snes*n){
 n->hdma_active=n->io[0xec];
 for(u32 j=0;j<8;j++){u8*r=n->dma+j*16;n->hdma_table[j]=r[2]|(r[3]<<8);n->hdma_left[j]=0;n->hdma_first[j]=1;}
}
static u8 hdma_byte(Snes*n,u32 j){u8*r=n->dma+j*16;return read8(n,((u32)r[4]<<16)|n->hdma_table[j]++);}
static void hdma_line(Snes*n){
 static const u8 count[8]={1,2,2,4,4,4,2,4};
 static const u8 pattern[8][4]={{0,0,0,0},{0,1,0,1},{0,0,0,0},{0,0,1,1},{0,1,2,3},{0,1,0,1},{0,0,0,0},{0,0,1,1}};
 n->hdma_active&=n->io[0xec];
 for(u32 j=0;j<8;j++)if(n->hdma_active&(1<<j)){
 u8*r=n->dma+j*16;
 if(!n->hdma_left[j]){u8 ctl=hdma_byte(n,j);if(!ctl){n->hdma_active&=~(1<<j);r[10]=0;continue;}n->hdma_left[j]=(ctl&127)?ctl&127:128;n->hdma_repeat[j]=!!(ctl&128);n->hdma_first[j]=1;
 if(r[0]&64){u8 lo=hdma_byte(n,j);n->hdma_indirect[j]=lo|((u16)hdma_byte(n,j)<<8);}}
 if(n->hdma_first[j]||n->hdma_repeat[j])for(u32 k=0;k<count[r[0]&7];k++){
 u32 src=(r[0]&64)?((u32)r[7]<<16)|n->hdma_indirect[j]++:((u32)r[4]<<16)|n->hdma_table[j]++;
 u32 dst=0x2100+((r[1]+pattern[r[0]&7][k])&255);if(r[0]&128)write8(n,src,read8(n,dst));else write8(n,dst,read8(n,src));}
 n->hdma_first[j]=0;n->hdma_left[j]--;r[8]=n->hdma_table[j];r[9]=n->hdma_table[j]>>8;r[10]=(n->hdma_repeat[j]?128:0)|(n->hdma_left[j]&127);if(r[0]&64){r[5]=n->hdma_indirect[j];r[6]=n->hdma_indirect[j]>>8;}
 }
}
static void write8(Snes*n,u32 a,u8 v){
 a&=0xffffff;u32 b=a>>16,o=a&65535;
 if(b==126||b==127){n->ram[a&131071]=v;return;}int so=sram_offset(n,a);if(so>=0){n->sram[so]=v;return;}if(b&64)return;if(o<8192){n->ram[o]=v;return;}
 if(o==0x2180){n->ram[n->wramaddr]=v;n->wramaddr=(n->wramaddr+1)&131071;return;}
 if(o==0x2181){n->wramaddr=(n->wramaddr&0x1ff00)|v;return;}
 if(o==0x2182){n->wramaddr=(n->wramaddr&0x100ff)|((u32)v<<8);return;}
 if(o==0x2183){n->wramaddr=(n->wramaddr&65535)|((u32)(v&1)<<16);return;}
 if(o>=0x2140&&o<=0x217f){apu_port(&n->apu,o&3,v);return;}
 if(o>=0x2100&&o<=0x2133){u32 r=o-0x2100;n->io[r]=v;switch(r){
 case 2:n->oa=(n->oa&512)|(v*2);break;case 3:n->oa=(n->oa&510)|((v&1)<<9);break;case 4:early(n);n->oam[n->oa%544]=v;n->oa=(n->oa+1)%544;break;
 case 13:case 14:case 15:case 16:case 17:case 18:case 19:case 20:n->scroll[r-13]=((u16)v<<8)|n->scroll_latch;n->scroll_latch=v;if(r<=14){n->m7[r-13+6]=((u16)v<<8)|n->m7latch;n->m7latch=v;}break;
 case 27:case 28:case 29:case 30:case 31:case 32:n->m7[r-27]=((u16)v<<8)|n->m7latch;n->m7latch=v;break;
 case 22:n->va=(n->va&0xff00)|v;n->vbuffer=vw(n,vaddr(n));break;case 23:n->va=(n->va&255)|(v<<8);n->vbuffer=vw(n,vaddr(n));break;
 case 24:case 25:early(n);n->vram[(vaddr(n)+(r-24))&65535]=v;if(!!(n->io[21]&128)==(r==25))n->va+=vstep(n);break;
 case 50:if(v&32)n->fixedcolor=(n->fixedcolor&~31)|(v&31);if(v&64)n->fixedcolor=(n->fixedcolor&~992)|((v&31)<<5);if(v&128)n->fixedcolor=(n->fixedcolor&~31744)|((v&31)<<10);break;
 case 33:n->ca=v;n->cl=0;break;case 34:n->cg[2*n->ca+n->cl]=n->cl?v&127:v;if(n->cl)n->ca++;n->cl^=1;break;
 }return;}
 if(o==0x4016){if(n->joy_strobe||v&1){n->joyshift[0]=n->pad[0];n->joyshift[1]=n->pad[1];}n->joy_strobe=v&1;return;}
 if(o==0x4200){if(!(n->io[0xe0]&128)&&(v&128)&&(n->io[0xf0]&128))n->nmi=2; /* 0.7: only while the NMI flag of $4210 is still up (0.6: all Vblank) */
 n->io[0xe0]=v;if(!(v&48))n->irq=0;return;}
 if(o==0x4202){n->multiplicand=v;return;}if(o==0x4203){n->remainder=n->multiplicand*v;return;}
 if(o==0x4204){n->dividend=(n->dividend&0xff00)|v;return;}if(o==0x4205){n->dividend=(n->dividend&255)|(v<<8);return;}
 if(o==0x4206){n->quotient=v?n->dividend/v:65535;n->remainder=v?n->dividend%v:n->dividend;return;}
 if(o==0x4207){n->htime=(n->htime&256)|v;return;}if(o==0x4208){n->htime=(n->htime&255)|((v&1)<<8);return;}
 if(o==0x4209){n->vtime=(n->vtime&256)|v;return;}if(o==0x420a){n->vtime=(n->vtime&255)|((v&1)<<8);return;}
 if(o==0x420c){n->io[0xec]=v;return;}if(o==0x420b){if(!n->io[0xef]){n->io[0xef]=1;dma_run(n,v);n->io[0xef]=0;}return;}
 if(o>=0x4300&&o<0x4380)n->dma[o-0x4300]=v;
}
static u8 fetch(Snes*n){return read8(n,((u32)n->pb<<16)|n->pc++);}
static u16 imm16(Snes*n){u16 a=fetch(n);return a|((u16)fetch(n)<<8);}
static u32 imm24(Snes*n){u32 a=imm16(n);return a|((u32)fetch(n)<<16);}
static void push(Snes*n,u8 v){write8(n,n->s,v);n->s--;if(n->e)n->s=0x100|(n->s&255);}
static u8 pop(Snes*n){n->s++;if(n->e)n->s=0x100|(n->s&255);return read8(n,n->s);}
static void push16(Snes*n,u16 v){push(n,v>>8);push(n,v);}
static u16 pop16(Snes*n){u16 v=pop(n);return v|((u16)pop(n)<<8);}
static u32 mask(int small){return small?255:65535;}
static void flags(Snes*n,u32 v,int small){n->p=(n->p&~(N|Z))|((v&mask(small))?0:Z)|((v&(small?128:32768))?N:0);}
static void setp(Snes*n,u8 v){n->p=v;if(n->e)n->p|=M|X;if(n->p&X){n->x&=255;n->y&=255;}}
static u16 val(Snes*n,u32 a,int small){return small?read8(n,a):read16(n,a);}
static void put(Snes*n,u32 a,u16 v,int small){if(small)write8(n,a,v);else write16(n,a,v);}
static void acc(Snes*n,u16 v,int small){n->a=small?(n->a&0xff00)|(v&255):v;flags(n,v,small);}
static void interrupt(Snes*n,u16 vector){if(!n->e)push(n,n->pb);push16(n,n->pc);push(n,n->p);n->p=(n->p|I)&~D;n->pb=0;n->pc=read16(n,vector);n->waiting=0;}
static u32 address(Snes*n,u8 mode){u32 a;switch(mode){
 case 1:return ((u32)n->db<<16)|read16(n,(u16)(n->d+fetch(n)+n->x));
 case 3:return (u16)(n->s+fetch(n));
 case 5:return (u16)(n->d+fetch(n));
 case 7:a=(u16)(n->d+fetch(n));return read16(n,a)|((u32)read8(n,(u16)(a+2))<<16);
 case 13:return ((u32)n->db<<16)|imm16(n);
 case 15:return imm24(n);
 case 17:return (((u32)n->db<<16)+read16(n,(u16)(n->d+fetch(n)))+n->y)&0xffffff;
 case 18:return ((u32)n->db<<16)|read16(n,(u16)(n->d+fetch(n)));
 case 19:return (((u32)n->db<<16)+read16(n,(u16)(n->s+fetch(n)))+n->y)&0xffffff;
 case 21:return (u16)(n->d+fetch(n)+n->x);
 case 23:a=(u16)(n->d+fetch(n));return ((read16(n,a)|((u32)read8(n,(u16)(a+2))<<16))+n->y)&0xffffff;
 case 25:return (((u32)n->db<<16)+imm16(n)+n->y)&0xffffff;
 case 29:return (((u32)n->db<<16)+imm16(n)+n->x)&0xffffff;
 case 31:return (imm24(n)+n->x)&0xffffff;
 default:return 0;}}
/* 0.7: an NMI is taken once the instruction in progress is done (nmi 2, then 1), as the 65816 does: a loop
   reading $4210 may see the flag before the NMI handler acknowledges it. */
void snes_step(Snes*n){
 if(n->halt)return;
 if(n->nmi==1){n->nmi=0;interrupt(n,n->e?0xfffa:0xffea);n->cycles+=8;return;}if(n->nmi)n->nmi=1;if(n->irq){n->waiting=0;if(!(n->p&I)){interrupt(n,n->e?0xfffe:0xffee);n->cycles+=8;return;}}if(n->waiting){n->cycles+=8;return;}
 u32 old=((u32)n->pb<<16)|n->pc;u8 op=fetch(n),mode=op&31;int m=!!(n->p&M),x=!!(n->p&X);u32 a=0,v=0,r=0,lim=mask(m),sign=m?128:32768;
 static const u8 basecycles[256]={
 7,6,7,4,5,3,5,6,3,2,2,4,6,4,6,5,
 2,5,5,7,5,4,6,6,2,4,2,2,6,4,7,5,
 6,6,8,4,3,3,5,6,4,2,2,5,4,4,6,5,
 2,5,5,7,4,4,6,6,2,4,2,2,4,4,7,5,
 6,6,2,4,7,3,5,6,3,2,2,3,3,4,6,5,
 2,5,5,7,7,4,6,6,2,4,3,2,4,4,7,5,
 6,6,6,4,3,3,5,6,4,2,2,6,5,4,6,5,
 2,5,5,7,4,4,6,6,2,4,4,2,6,4,7,5,
 3,6,4,4,3,3,3,6,2,2,2,3,4,4,4,5,
 2,6,5,7,4,4,4,6,2,5,2,2,4,5,5,5,
 2,6,2,4,3,3,3,6,2,2,2,4,4,4,4,5,
 2,5,5,7,4,4,4,6,2,4,2,2,4,4,4,5,
 2,6,3,4,3,3,5,6,2,2,2,3,4,4,6,5,
 2,5,5,7,6,4,6,6,2,4,3,3,6,4,7,5,
 2,6,3,4,3,3,5,6,2,2,2,3,4,4,6,5,
 2,5,5,7,5,4,6,6,2,4,4,2,8,4,7,5};
 n->cycles+=basecycles[op];

 if((mode==1||mode==3||mode==5||mode==7||mode==9||mode==13||mode==15||mode==17||mode==18||mode==19||mode==21||mode==23||mode==25||mode==29||mode==31)&&op!=0x89){
 u32 k=op>>5;if(!m)n->cycles++;if((n->d&255)&&(mode==1||mode==5||mode==7||mode==17||mode==18||mode==21||mode==23))n->cycles++;if(mode==9)v=m?fetch(n):imm16(n);else{a=address(n,mode);if(k!=4)v=val(n,a,m);}
 u32 av=n->a&lim;
 switch(k){case 0:acc(n,av|v,m);break;case 1:acc(n,av&v,m);break;case 2:acc(n,av^v,m);break;
 case 3:case 7:{u32 q=k==7?v^lim:v;r=av+q+(n->p&C);n->p=(n->p&~(C|V))|(r>lim?C:0)|((~(av^q)&(av^r)&sign)?V:0);
 if(n->p&D){int carry=(r-av-q)&1;u32 result=0;for(u32 bit=0;bit<(m?8u:16u);bit+=4){int aa=(av>>bit)&15,bb=(v>>bit)&15,t=k==3?aa+bb+carry:aa-bb-(1-carry);if(k==3){if(t>9)t+=6;carry=t>15;}else{carry=t>=0;if(t<0)t-=6;}result|=((u32)t&15)<<bit;}r=result;n->p=(n->p&~C)|carry;}acc(n,r,m);break;}
 case 4:put(n,a,n->a,m);break;case 5:acc(n,v,m);break;case 6:n->p=(n->p&~C)|(av>=v);flags(n,av-v,m);break;}return;}
 if((op&31)==16||op==0x80){u8 fs[4]={N,V,C,Z};int delta=(signed char)fetch(n);if(op==0x80||!!(n->p&fs[op>>6])==((op>>5)&1)){u16 before=n->pc;n->pc+=delta;if(op!=0x80)n->cycles++;if(n->e&&(before&0xff00)!=(n->pc&0xff00))n->cycles++;}return;}
 switch(op){
 case 0x18:n->p&=~C;break;case 0x38:n->p|=C;break;case 0x58:n->p&=~I;break;case 0x78:n->p|=I;break;case 0xb8:n->p&=~V;break;case 0xd8:n->p&=~D;break;case 0xf8:n->p|=D;break;
 case 0xc2:setp(n,n->p&~fetch(n));break;case 0xe2:setp(n,n->p|fetch(n));break;
 case 0xfb:{u8 c=n->p&C;n->p=(n->p&~C)|n->e;n->e=c;if(n->e)n->s=0x100|(n->s&255);setp(n,n->p);break;}
 case 0xea:break;case 0xcb:n->waiting=1;break;case 0xdb:n->halt=1;n->illegal=op;n->fault=old;break;
 case 0x4c:n->pc=imm16(n);break;case 0x5c:a=imm24(n);n->pb=a>>16;n->pc=a;break;case 0x6c:n->pc=read16(n,imm16(n));break;
 case 0x20:a=imm16(n);push16(n,n->pc-1);n->pc=a;break;case 0x22:a=imm24(n);push(n,n->pb);push16(n,n->pc-1);n->pb=a>>16;n->pc=a;break;
 case 0x60:n->pc=pop16(n)+1;break;case 0x6b:n->pc=pop16(n)+1;n->pb=pop(n);break;case 0x40:setp(n,pop(n));n->pc=pop16(n);if(!n->e)n->pb=pop(n);break;
 case 0x00:fetch(n);interrupt(n,n->e?0xfffe:0xffe6);break;
 case 0x02:fetch(n);interrupt(n,n->e?0xfff4:0xffe4);break;
 case 0x42:fetch(n);break;
 case 0x62:v=imm16(n);push16(n,n->pc+v);break;
 case 0xd4:a=(u16)(n->d+fetch(n));push16(n,read16(n,a));break;
 case 0x7c:a=((u32)n->pb<<16)|(u16)(imm16(n)+n->x);n->pc=read16(n,a);break;
 case 0xdc:a=imm16(n);v=read16(n,a);n->pb=read8(n,(u16)(a+2));n->pc=v;break;
 case 0xfc:a=((u32)n->pb<<16)|(u16)(imm16(n)+n->x);v=read16(n,a);push16(n,n->pc-1);n->pc=v;break;
 case 0x44:case 0x54:{u8 dest=fetch(n),src=fetch(n);write8(n,((u32)dest<<16)|n->y,read8(n,((u32)src<<16)|n->x));n->db=dest;n->x+=(op==0x54)?1:-1;n->y+=(op==0x54)?1:-1;if(x){n->x&=255;n->y&=255;}if(n->a--!=0)n->pc-=3;break;}
 case 0x04:case 0x14:a=(u16)(n->d+fetch(n));goto trb;
 case 0x0c:case 0x1c:a=((u32)n->db<<16)|imm16(n);trb:v=val(n,a,m);n->p=(n->p&~Z)|((n->a&v&lim)?0:Z);put(n,a,(op&16)?v&~n->a:v|n->a,m);break;case 0x82:v=imm16(n);n->pc+=v;break;
 case 0x48:if(m)push(n,n->a);else push16(n,n->a);break;case 0x68:acc(n,m?pop(n):pop16(n),m);break;
 case 0x08:push(n,n->p);break;case 0x28:setp(n,pop(n));break;case 0x8b:push(n,n->db);break;case 0xab:n->db=pop(n);flags(n,n->db,1);break;case 0x4b:push(n,n->pb);break;
 case 0x5a:if(x)push(n,n->y);else push16(n,n->y);break;case 0x7a:n->y=x?pop(n):pop16(n);flags(n,n->y,x);break;
 case 0xda:if(x)push(n,n->x);else push16(n,n->x);break;case 0xfa:n->x=x?pop(n):pop16(n);flags(n,n->x,x);break;
 case 0x0b:push16(n,n->d);break;case 0x2b:n->d=pop16(n);flags(n,n->d,0);break;case 0xf4:push16(n,imm16(n));break;
 case 0xaa:n->x=n->a&mask(x);flags(n,n->x,x);break;case 0xa8:n->y=n->a&mask(x);flags(n,n->y,x);break;
 case 0x8a:acc(n,n->x,m);break;case 0x98:acc(n,n->y,m);break;case 0x9a:n->s=n->x;if(n->e)n->s=0x100|(n->s&255);break;case 0xba:n->x=n->s&mask(x);flags(n,n->x,x);break;
 case 0x9b:n->y=n->x;flags(n,n->y,x);break;case 0xbb:n->x=n->y;flags(n,n->x,x);break;
 case 0x1b:n->s=n->a;if(n->e)n->s=0x100|(n->s&255);break;case 0x3b:n->a=n->s;flags(n,n->a,0);break;case 0x5b:n->d=n->a;flags(n,n->d,0);break;case 0x7b:n->a=n->d;flags(n,n->a,0);break;
 case 0xeb:n->a=(n->a>>8)|(n->a<<8);flags(n,n->a,1);break;
 case 0xe8:n->x=(n->x+1)&mask(x);flags(n,n->x,x);break;case 0xca:n->x=(n->x-1)&mask(x);flags(n,n->x,x);break;
 case 0xc8:n->y=(n->y+1)&mask(x);flags(n,n->y,x);break;case 0x88:n->y=(n->y-1)&mask(x);flags(n,n->y,x);break;
 case 0x1a:acc(n,n->a+1,m);break;case 0x3a:acc(n,n->a-1,m);break;
 case 0xa0:case 0xa2:v=x?fetch(n):imm16(n);goto load;
 case 0xa4:case 0xa6:a=(u16)(n->d+fetch(n));goto loadmem;
 case 0xb4:a=(u16)(n->d+fetch(n)+n->x);goto loadmem;case 0xb6:a=(u16)(n->d+fetch(n)+n->y);goto loadmem;
 case 0xac:case 0xae:a=((u32)n->db<<16)|imm16(n);goto loadmem;
 case 0xbc:a=(((u32)n->db<<16)+imm16(n)+n->x)&0xffffff;goto loadmem;case 0xbe:a=(((u32)n->db<<16)+imm16(n)+n->y)&0xffffff;
 loadmem:v=val(n,a,x);load:if(op&2)n->x=v;else n->y=v;flags(n,v,x);break;
 case 0x84:case 0x86:a=(u16)(n->d+fetch(n));goto store;
 case 0x94:a=(u16)(n->d+fetch(n)+n->x);goto store;case 0x96:a=(u16)(n->d+fetch(n)+n->y);goto store;
 case 0x8c:case 0x8e:a=((u32)n->db<<16)|imm16(n);store:put(n,a,(op&2)?n->x:n->y,x);break;
 case 0x64:a=(u16)(n->d+fetch(n));goto zero;case 0x74:a=(u16)(n->d+fetch(n)+n->x);goto zero;case 0x9c:a=((u32)n->db<<16)|imm16(n);goto zero;case 0x9e:a=(((u32)n->db<<16)+imm16(n)+n->x)&0xffffff;zero:put(n,a,0,m);break;
 case 0xc0:case 0xe0:v=x?fetch(n):imm16(n);goto cmp;case 0xc4:case 0xe4:v=val(n,(u16)(n->d+fetch(n)),x);goto cmp;case 0xcc:case 0xec:v=val(n,((u32)n->db<<16)|imm16(n),x);cmp:r=(op&32)?n->x:n->y;n->p=(n->p&~C)|(r>=v);flags(n,r-v,x);break;
 case 0x89:v=m?fetch(n):imm16(n);n->p=(n->p&~Z)|((n->a&v&lim)?0:Z);break;
 case 0x24:a=(u16)(n->d+fetch(n));goto bit;case 0x34:a=(u16)(n->d+fetch(n)+n->x);goto bit;case 0x2c:a=((u32)n->db<<16)|imm16(n);goto bit;case 0x3c:a=(((u32)n->db<<16)+imm16(n)+n->x)&0xffffff;bit:v=val(n,a,m);n->p=(n->p&~(Z|N|V))|((n->a&v&lim)?0:Z)|((v&sign)?N:0)|((v&(sign>>1))?V:0);break;
 default:
 if((op&31)==6||(op&31)==14||(op&31)==22||(op&31)==30||((op&31)==10&&op<128)){
 u32 k=op>>5;int aa=(op&31)==10;if(aa)v=n->a&lim;else{switch(op&31){case 6:a=(u16)(n->d+fetch(n));break;case 14:a=((u32)n->db<<16)|imm16(n);break;case 22:a=(u16)(n->d+fetch(n)+n->x);break;default:a=(((u32)n->db<<16)+imm16(n)+n->x)&0xffffff;break;}v=val(n,a,m);}
 u32 c=n->p&C;switch(k){case 0:case 1:n->p=(n->p&~C)|!!(v&sign);v=(v<<1)|(k==1?c:0);break;case 2:case 3:n->p=(n->p&~C)|(v&1);v=(v>>1)|(k==3&&c?sign:0);break;case 6:v--;break;case 7:v++;break;default:goto unsupported;}if(aa)acc(n,v,m);else{put(n,a,v,m);flags(n,v,m);}break;}
 unsupported:n->halt=1;n->illegal=op;n->fault=old;break;
 }
}
static int sx13(u16 val){return (val&4096)?(val&8191)-8192:val&8191;}
/* 0.11: what a line's drawing reads: the registers, the colours, the scrolls and mode 7's numbers as they were when
   the line began; the video memory and the objects. The machine itself (a line drawn at once, as until 0.10), or
   a picture kept (snes.h): the same code draws both. */
typedef struct {const u8*io,*cg,*vram,*oam;const u16*scroll,*m7;u16 oa,fixedcolor;} View;
static u8 vrv(const View*n,u32 a){return n->vram[a&65535];}
static u16 vwv(const View*n,u32 a){return vrv(n,a)|((u16)vrv(n,a+1)<<8);}
static u32 mode7(const View*n,u32 x,u32 y){
 int cx=sx13(n->m7[4]),cy=sx13(n->m7[5]),sx=(n->io[26]&1?255-(int)x:(int)x)+sx13(n->m7[6])-cx,sy=(n->io[26]&2?255-(int)y:(int)y)+sx13(n->m7[7])-cy;
 int tx=((short)n->m7[0]*sx+(short)n->m7[1]*sy)/256+cx,ty=((short)n->m7[2]*sx+(short)n->m7[3]*sy)/256+cy;
 u32 tile;if((tx<0||tx>=1024||ty<0||ty>=1024)&&(n->io[26]&128)){if(!(n->io[26]&64))return 0;tile=0;}else{tile=vrv(n,(((u32)ty&1023)/8*128+((u32)tx&1023)/8)*2);}
 return vrv(n,(tile*64+((u32)ty&7)*8+((u32)tx&7))*2+1);
}

/* 0.8: a layer's window from whether the point is inside window 1 and window 2 (`in1`, `in2`): four cases, a
   table made once a line. */
static int window(const View*n,u32 layer,u32 in1,u32 in2){
 u32 group=n->io[0x23+layer/2]>>((layer&1)*4);int e1=group&2,e2=group&8;
 int w1=(int)in1^!!(group&1),w2=(int)in2^!!(group&4);
 if(!e1)return e2?w2:0;
 if(!e2)return w1;
 u32 logic=(n->io[layer<4?0x2a:0x2b]>>((layer&3)*2))&3;
 switch(logic){case 0:return w1||w2;case 1:return w1&&w2;case 2:return w1!=w2;default:return w1==w2;}
}
static u8 bg_rank(const View*n,u32 bg,int high){
 u32 mode=n->io[5]&7;
 static const u8 rank0[4][2]={{8,11},{7,10},{2,5},{1,4}};
 static const u8 rank1[3][2]={{6,9},{5,8},{1,3}};
 if(mode==0)return rank0[bg][high];
 if(mode==1)return bg==2&&high&&(n->io[5]&8)?12:rank1[bg][high];
 return bg==0?(high?9:5):(high?6:2);
}
static u8 obj_rank(u32 mode,u32 p){
 static const u8 r0[]={3,6,9,12},r1[]={2,4,7,10},r2[]={1,4,7,10};
 return mode==0?r0[p]:mode==1?r1[p]:r2[p];
}
/* 0.10: a point as one word: its colour, its rank << 16, its layer's bit << 24 (1 << layer, so that nothing shifts
   by a register's amount for each point: the Xenon does that slowly), colour maths allowed << 30. */
static u32 point(u32 color,u32 rank,u32 layerbit,u32 math){return (color&0xffffu)|rank<<16|layerbit<<24|math<<30;}
static int region(u32 mode,int inside){return mode==0?0:mode==1?!inside:mode==2?inside:1;}
static int channel(int v,int w,int subtract,int half){int t=subtract?v-w:v+w;if(half)t/=2;if(t<0)t=0;if(t>31)t=31;return t;}
static u16 blend(u16 a,u16 b,int subtract,int half){
 return (u16)(channel(a&31,b&31,subtract,half)|channel((a>>5)&31,(b>>5)&31,subtract,half)<<5
  |channel((a>>10)&31,(b>>10)&31,subtract,half)<<10);
}
int snes_draw=1;                        /* 0: the frame is computed but not drawn (main.c, when it is late). */
/* 0.10: the eight points of a tile's row from its planes, by two tables and constant shifts only: spread_lo[b]
   holds bit 7 of b in its byte 0, bit 6 in byte 1, bits 5 and 4 in bytes 2 and 3; spread_hi bits 3 to 0 the
   same way. Plane i shifted by i: each byte is then a point's value (8 planes at most: no byte overflows). */
static u32 spread_lo[256],spread_hi[256];
static void spread_make(void){
 if(spread_hi[255])return;
 for(u32 v=0;v<256;v++){
 u32 lo=0,hi=0;
 if(v&128)lo|=1u;if(v&64)lo|=1u<<8;if(v&32)lo|=1u<<16;if(v&16)lo|=1u<<24;
 if(v&8)hi|=1u;if(v&4)hi|=1u<<8;if(v&2)hi|=1u<<16;if(v&1)hi|=1u<<24;
 spread_lo[v]=lo;spread_hi[v]=hi;
 }
}
static void tile_row(const u8*b,u32 depth,u8*pix){
 u32 lo=spread_lo[b[0]]|spread_lo[b[1]]<<1,hi=spread_hi[b[0]]|spread_hi[b[1]]<<1;
 if(depth>=4){lo|=spread_lo[b[2]]<<2|spread_lo[b[3]]<<3;hi|=spread_hi[b[2]]<<2|spread_hi[b[3]]<<3;}
 if(depth==8){lo|=spread_lo[b[4]]<<4|spread_lo[b[5]]<<5|spread_lo[b[6]]<<6|spread_lo[b[7]]<<7;
 hi|=spread_hi[b[4]]<<4|spread_hi[b[5]]<<5|spread_hi[b[6]]<<6|spread_hi[b[7]]<<7;}
 pix[0]=(u8)lo;pix[1]=(u8)(lo>>8);pix[2]=(u8)(lo>>16);pix[3]=(u8)(lo>>24);
 pix[4]=(u8)hi;pix[5]=(u8)(hi>>8);pix[6]=(u8)(hi>>16);pix[7]=(u8)(hi>>24);
}
/* 0.8: each background's line first, the map and the tile read once for eight points; 0.10: those eight points
   at once (tile_row), the line's colours from `pal`, no division, the mosaic by a counter. */
typedef struct {u16 color;u8 rank,on;} BgPoint;
static void bg_line(const View*n,u32 mode,u32 bg,u32 y,const u16*pal,BgPoint*out){
 static const u8 depths[7][4]={{2,2,2,2},{4,4,2,0},{4,4,0,0},{8,4,0,0},{8,2,0,0},{4,2,0,0},{4,0,0,0}};
 u32 mosaic=(n->io[6]>>4)+1,mos=n->io[6]&(1<<bg),my=y;if(mos)my-=my%mosaic;
 u32 depth=depths[mode][bg],big=(n->io[5]&(16<<bg))!=0,sz=big?16:8,sc=n->io[7+bg],sy=(my+n->scroll[bg*2+1])&1023;
 u32 width=(sc&1)?64:32,height=(sc&2)?64:32,ty=(big?sy>>4:sy>>3)&(height-1),base=((n->io[0x0b+bg/2]>>((bg&1)*4))&15)*8192;
 u32 scroll=n->scroll[bg*2],group=0xffffffffu,entry=0,rank=0,colbase=0,start=0;
 u32 bgbase=mode==0?bg*32:0,direct=bg==0&&depth==8&&(n->io[0x30]&1);
 u8 b[8]={0},pix[8]={0};
 for(u32 x=0;x<256;x++){
 u32 mx=x;
 if(mos){if(x-start>=mosaic)start+=mosaic;mx=start;}   /* x - x % mosaic, without dividing. */
 u32 sx=(mx+scroll)&1023;
 if((sx>>3)!=group){
 group=sx>>3;
 u32 tx=(big?sx>>4:sx>>3)&(width-1),block=(tx>>5)+(ty>>5)*(width>>5);
 entry=vwv(n,(sc&252)*512+block*2048+((ty&31)*32+(tx&31))*2);
 u32 px=sx&(sz-1),py=sy&(sz-1);if(entry&0x4000)px=sz-1-px;if(entry&0x8000)py=sz-1-py;
 u32 tile=((entry&1023)+(px>>3)+(py>>3)*16)&1023,at=base+tile*depth*8+(py&7)*2;
 for(u32 i=0;i<depth;i++)b[i]=vrv(n,at+(i/2)*16+(i&1));
 tile_row(b,depth,pix);
 rank=bg_rank(n,bg,!!(entry&0x2000));
 colbase=bgbase+(depth==8?0:((entry>>10)&7)*(1u<<depth));
 }
 u32 px=sx&(sz-1);if(entry&0x4000)px=sz-1-px;
 u32 p=pix[px&7];
 out[x].on=p!=0;
 if(!p)continue;
 u16 color=pal[(colbase+p)&255];
 if(direct){u32 pa=(entry>>10)&7;color=(u16)(((p&7)<<2)|((pa&1)<<1)|((p&0x38)<<4)|((pa&2)<<5)|((p&0xc0)<<7)|((pa&4)<<10));}
 out[x].color=color;out[x].rank=(u8)rank;
 }
}
/* 0.11: line `y` of a view into `pixels` (256 a line). Nothing kept between two calls (0.10 kept its colours and
   its layers' lines in the program's own memory): several threads may each draw their lines of one picture. */
static void draw_line(const View*n,u32 y,u32*pixels){
 u32 mode=n->io[5]&7;if(n->io[0]&128){for(u32 x=0;x<256;x++)pixels[y*256+x]=0;return;}
 u16 pal[256];                          /* 0.10: the line's colours, read once (HDMA changes them between lines). */
 for(u32 i=0;i<256;i++)pal[i]=n->cg[i*2]|((u16)n->cg[i*2+1]<<8);
 u32 objs[256];for(u32 x=0;x<256;x++)objs[x]=0;
 if((n->io[0x2c]|n->io[0x2d])&16){
 static const u8 widths[8][2]={{8,16},{8,32},{8,64},{16,32},{16,64},{32,64},{16,32},{16,32}};
 static const u8 heights[8][2]={{8,16},{8,32},{8,64},{16,32},{16,64},{32,64},{32,64},{32,32}};
 u32 first=(n->io[3]&128)?(n->oa/4)&127:0;
 for(u32 j=0;j<128;j++){u32 i=(first+j)&127;const u8 *o=n->oam+4*i;u8 hi=(n->oam[512+i/4]>>((i&3)*2))&3;int sx=o[0]+((hi&1)?256:0);if(sx>=256)sx-=512;
 u32 row=(y-o[1])&255,sw=widths[n->io[1]>>5][hi>>1],sh=heights[n->io[1]>>5][hi>>1];if(row>=sh)continue;
 u32 base=(n->io[1]&7)*16384+((o[3]&1)?(((n->io[1]>>3)&3)+1)*8192:0);
 u32 group=0xffffffffu;u8 b[4]={0},pix[8]={0};
 for(u32 k=0;k<sw;k++){int dx=sx+k;if(dx<0||dx>=256||objs[dx])continue;
 u32 px=(o[3]&64)?sw-1-k:k,py=(o[3]&128)?sh-1-row:row;
 if((px>>3)!=group){group=px>>3;u32 tile=((o[2]&240)+((o[2]+(px>>3))&15)+(py>>3)*16)&255,at=base+tile*32+(py&7)*2;
 for(u32 q=0;q<4;q++)b[q]=vrv(n,at+(q/2)*16+(q&1));
 tile_row(b,4,pix);}                    /* 0.10: the eight points at once. */
 u32 p=pix[px&7];
 if(p){u32 pa=(o[3]>>1)&7;objs[dx]=point(pal[(128+pa*16+p)&255],obj_rank(mode,(o[3]>>4)&3),16,pa>=4);}
 }}
 }
 BgPoint lines[4][256];u32 on=0;
 if(mode<=6)for(int bg=mode==0?3:mode==1?2:mode==6?0:1;bg>=0;bg--)
 if((n->io[0x2c]|n->io[0x2d])&(1<<bg)){bg_line(n,mode,(u32)bg,y,pal,lines[bg]);on|=1u<<bg;}
 u32 bright=n->io[0]&15,level[32];for(u32 v=0;v<32;v++)level[v]=v*255*bright/465;   /* 0.8: once a line. */
 /* 0.8: what does not change in a line, read once: the backdrop, the screens' and windows' registers; for each
    of the four cases (inside window 1, window 2), the layers whose window is on (bit 5: the colour window). */
 u32 back=point(pal[0],0,32,1),io2c=n->io[0x2c],io2d=n->io[0x2d],io2e=n->io[0x2e],io2f=n->io[0x2f];
 u32 io30=n->io[0x30],math=n->io[0x31],a1=n->io[0x26],b1=n->io[0x27],a2=n->io[0x28],b2=n->io[0x29],seven=mode==7;
 u32 blackmode=io30>>6,blockmode=(io30>>4)&3,addsub=io30&2;
 u32 wbits[4];for(u32 raw=0;raw<4;raw++){wbits[raw]=0;for(u32 l=0;l<6;l++)if(window(n,l,raw&1,raw>>1))wbits[raw]|=1u<<l;}
 for(u32 x=0;x<256;x++){
 u32 wb=wbits[(x>=a1&&x<=b1)|((x>=a2&&x<=b2)<<1)],okm=io2c&~(io2e&wb),oks=io2d&~(io2f&wb),M=back,S=back,q;
#define OFFER(P) {q=(P);u32 bit_=(q>>24)&63,rank_=(q>>16)&255;if((okm&bit_)&&rank_>=((M>>16)&255))M=q;if((oks&bit_)&&rank_>=((S>>16)&255))S=q;}
 if(seven){u32 p=mode7(n,x,y);if(p)OFFER(point(pal[p&255],5,1,1));if((n->io[0x33]&64)&&(p&127))OFFER(point(pal[p&127],(p&128)?8:2,2,1));}
 if((on&8)&&lines[3][x].on)OFFER(point(lines[3][x].color,lines[3][x].rank,8,1));
 if((on&4)&&lines[2][x].on)OFFER(point(lines[2][x].color,lines[2][x].rank,4,1));
 if((on&2)&&lines[1][x].on)OFFER(point(lines[1][x].color,lines[1][x].rank,2,1));
 if((on&1)&&lines[0][x].on)OFFER(point(lines[0][x].color,lines[0][x].rank,1,1));
 if(objs[x])OFFER(objs[x]);
#undef OFFER
 int inside=(wb>>5)&1,black=region(blackmode,inside),blocked=region(blockmode,inside);
 u16 c=black?0:(u16)M;
 if(!blocked&&(M>>30)&&(math&((M>>24)&63))){int use_sub=addsub&&((S>>16)&255);c=blend(c,use_sub?(u16)S:n->fixedcolor,math&128,(math&64)&&!black&&(!addsub||use_sub));}
 pixels[y*256+x]=(level[c&31]<<16)|(level[(c>>5)&31]<<8)|level[(c>>10)&31];
 }
}
/* ---- 0.11: a picture kept, drawn apart (snes.h) ----
   While a picture is kept, a line is not drawn when the machine reaches it: what its drawing reads besides the
   video memory and the objects is copied (the registers, the colours: HDMA changes them from one line to the
   next). The video memory and the objects are copied once, when the picture ends (line 225, before the game
   fills them for the next one). Should the game write one of them while lines wait, those lines are drawn at once
   with what is there, before the write: every line is drawn with exactly what 0.10 drew it with. */
static void copy8(u8*to,const u8*from,u32 n){
 u32 i=0;
 if(!(((__UINTPTR_TYPE__)to|(__UINTPTR_TYPE__)from)&3))for(;i+4<=n;i+=4)*(u32*)(void*)(to+i)=*(const u32*)(const void*)(from+i);
 for(;i<n;i++)to[i]=from[i];
}
static void line_view(const Picture*p,u32 y,const u8*vram,const u8*oam,View*v){
 const LineState*l=&p->line[y];
 v->io=l->io;v->cg=l->cg;v->vram=vram;v->oam=oam;v->scroll=l->scroll;v->m7=l->m7;v->oa=l->oa;v->fixedcolor=l->fixedcolor;
}
static void keep_line(Snes*n,u32 y){
 Picture*p=keeping;if(y>=SNES_LINES)return;
 LineState*l=&p->line[y];
 copy8(l->io,n->io,256);copy8(l->cg,n->cg,512);
 for(u32 i=0;i<8;i++){l->scroll[i]=n->scroll[i];l->m7[i]=n->m7[i];}
 l->oa=n->oa;l->fixedcolor=n->fixedcolor;
 p->kept=y+1;
}
static void early(Snes*n){
 Picture*p=keeping;
 if(!p||p->sealed||p->drawn>=p->kept)return;
 for(u32 y=p->drawn;y<p->kept;y++){View v;line_view(p,y,n->vram,n->oam,&v);draw_line(&v,y,p->pixels);}
 p->drawn=p->kept;p->early++;
}
static void seal(Snes*n){
 Picture*p=keeping;
 if(!p||p->sealed)return;
 if(p->drawn<p->kept){copy8(p->vram,n->vram,65536);copy8(p->oam,n->oam,544);}
 p->sealed=1;
}
void snes_picture_draw(Picture*p,u32 from,u32 to){
 if(from<p->drawn)from=p->drawn;
 if(to>p->kept)to=p->kept;
 for(u32 y=from;y<to;y++){View v;line_view(p,y,p->vram,p->oam,&v);draw_line(&v,y,p->pixels);}
}
void snes_frame_kept(Snes*n,Picture*p){
 spread_make();                         /* Here, by one thread, before any other draws. */
 p->kept=p->drawn=p->sealed=p->early=0;
 keeping=p;
 snes_frame(n);
 seal(n);
 keeping=0;
 p->visible=n->visible;
}
static void render_line(Snes*n,u32 y){
 if(!snes_draw)return;
 if(keeping){keep_line(n,y);return;}
 spread_make();
 View v={n->io,n->cg,n->vram,n->oam,n->scroll,n->m7,n->oa,n->fixedcolor};
 draw_line(&v,y,n->pixels);
}
int snes_load(Snes*n,const u8*rom,u32 size){
 if(size%1024==512){rom+=512;size-=512;}if(size<32768||size>4194304||size%32768)return 0;
 u32 lo=0x7fc0,hi=0xffc0;int l=(rom[lo+21]&15)==0&&(rom[lo+61]&128),h=size>=65536&&(rom[hi+21]&15)==1&&(rom[hi+61]&128);
 if(!l&&!h)return 0;
 /* 0.7: both headers look right: the one whose checksum and its complement agree (LoROM when both or none). */
 if(l&&h){u32 sl=(rom[lo+28]|rom[lo+29]<<8)^(rom[lo+30]|rom[lo+31]<<8),sh=(rom[hi+28]|rom[hi+29]<<8)^(rom[hi+30]|rom[hi+31]<<8);if(sl!=0xffff&&sh==0xffff)l=0;}
 n->hirom=!l&&h;u32 hdr=n->hirom?hi:lo;if(rom[hdr+22]>2)return 0; /* no special chips */
 n->rom=rom;n->size=size;n->pal=rom[hdr+25]>=2&&rom[hdr+25]<=12;n->visible=224;u8 sr=rom[hdr+24];n->sramsize=sr&&sr<=7?1024u<<sr:0;n->e=1;n->p=I|M|X;n->s=0x1ff;n->pc=read16(n,0xfffc);n->io[0]=128;apu_reset(&n->apu);return 1;
}
static void advance(Snes*n){
 u32 old=n->cycles;snes_step(n);u32 elapsed=n->cycles-old;
 u32 rate=n->pal?3547:3579,ac=0;n->apufrac+=elapsed*1024;
 if(n->apufrac>=rate*16u){ac=n->apufrac/rate;n->apufrac%=rate;}else while(n->apufrac>=rate){n->apufrac-=rate;ac++;}  /* 0.8 */
 while(ac){u32 block=ac>32?32:ac;apu_run(&n->apu,block);ac-=block;n->audiofrac+=block;while(n->audiofrac>=32){n->audiofrac-=32;if(n->audiocount<650){apu_audio(&n->apu,n->audio+n->audiocount*2,1);n->audiocount++;}}}
}
void snes_frame(Snes*n){
 n->vblank=0;n->joybusy=0;n->audiocount=0;n->visible=(n->io[0x33]&4)?239:224;hdma_init(n);
 for(u32 line=0;line<(n->pal?312u:262u)&&!n->halt;line++){
 /* 0.7: the lines numbered as the console counts them: line 0 is not shown, the picture is lines 1 to 224
    (or 239), Vblank and its NMI begin at 225 (or 240); the NMI flag of $4210 ends with Vblank. 0.6 began
    Vblank at 224, and games that check the line in their NMI waited for ever. */
 n->line=line;n->line_start=n->framecycles;n->irq_fired=0;if(!line)n->io[0xf0]=0;
 if(line==n->visible+1){seal(n);n->vblank=1;n->io[0xf0]=128;if(n->io[0xe0]&128)n->nmi=2;if(n->io[0xe0]&1)n->joybusy=1;}
 if(n->joybusy&&line>=n->visible+4){n->autojoy[0]=n->pad[0];n->autojoy[1]=n->pad[1];n->joybusy=0;}
 if((n->io[0xe0]&48)==32&&line==n->vtime)n->irq=1;
 if(line&&line<=n->visible){hdma_line(n);render_line(n,line-1);}
 n->framecycles+=227+(line%3==0);
 while((int)(n->framecycles-n->cycles)>0&&!n->halt){
 u32 mode=n->io[0xe0]&48;
 if(!n->irq_fired&&(mode&16)&&(mode==16||line==n->vtime)&&n->htime<=340&&dot(n)>=n->htime){n->irq=1;n->irq_fired=1;}
 advance(n);
 }
 }
 n->frame++;
}
