#include "nes.h"
enum { C=1,Z=2,I=4,D=8,B=16,U=32,V=64,N=128 };
static const u32 colors[64]={
0x626262,0x001fb2,0x2404c8,0x5200b2,0x730076,0x800024,0x730b00,0x522800,0x244400,0x005700,0x005c00,0x005324,0x003c76,0,0,0,
0xababab,0x0d57ff,0x4b30ff,0x8a13ff,0xbc08d6,0xd21269,0xc72e00,0x9d5400,0x607b00,0x209800,0x00a300,0x009942,0x007db4,0,0,0,
0xffffff,0x53aeff,0x9085ff,0xd365ff,0xff57ff,0xff5dcf,0xff7757,0xfa9e00,0xbdc700,0x7ae700,0x43f611,0x26ef7e,0x2cd5f6,0x4e4e4e,0,0,
0xffffff,0xb6e1ff,0xced1ff,0xe9c3ff,0xffbcff,0xffbdf4,0xffc6c3,0xffd59a,0xe9e681,0xcef481,0xb6fb9a,0xa9fac3,0xa9eff4,0xb8b8b8,0,0};
int nes_header(Nes *n,const u8 *h){
 if(h[0]!=78||h[1]!=69||h[2]!=83||h[3]!=26)return 0;
 int nes2=(h[7]&12)==8;
 if(nes2&&(h[8]||h[9]||((h[12]&3)>1)||(h[10]&15)>7||(h[10]>>4)>7||(h[11]&15)>9||(h[11]>>4)))return 0;
 if(h[7]&3)return 0;
 n->mapper=(h[6]>>4)|(h[7]&240); n->prgsize=(u32)h[4]*16384;n->chrsize=(u32)h[5]*8192;
 if(!n->prgsize||n->prgsize>sizeof(n->prg)||n->chrsize>sizeof(n->chr))return 0;
 switch(n->mapper){case 0:case 1:case 2:case 3:case 4:case 7:case 9:case 10:case 11:case 66:case 71:
 case 30:case 32:case 37:case 69:case 118:case 119:case 144:case 232:break;default:return 0;}
 if(n->mapper==1&&n->prgsize>262144)return 0;
 /* 1.2: "mapper 0" with more PRG than NROM holds is a wrong header: MMC1 when it has CHR ROM past 8 KiB,
    else UxROM or AxROM, chosen by nes_reset from the reset vectors. */
 if(n->mapper==0&&!nes2&&n->prgsize>32768){n->guessed=1;n->mapper=(u32)h[5]*8192>8192?1:2;}
 if((n->mapper==0||n->mapper==3)&&n->prgsize>32768)return 0;
 if((n->mapper==7||n->mapper==11||n->mapper==66)&&n->prgsize<32768)return 0;
 n->four=!!(h[6]&8);n->mirror=n->four?2:(h[6]&1);n->chr_ram=!n->chrsize;
 /* 1.2: CHR RAM as the header says (NES 2.0), 32 KiB for UNROM 512 (mapper 30); TQROM (119) keeps its 8 KiB
    of CHR RAM just after its CHR ROM. Mapper 30 with only the four-screen bit: one screen, chosen by bit 7. */
 if(n->chr_ram)n->chrsize=nes2&&(h[11]&15)>7?64u<<(h[11]&15):n->mapper==30?32768:8192;
 n->chrram_at=n->chr_ram?0:n->chrsize;n->chrram_size=n->chr_ram?n->chrsize:n->mapper==119?8192:0;
 if(n->chrram_at+n->chrram_size>sizeof(n->chr))return 0;
 if(n->mapper==30&&(h[6]&9)==8){n->four=0;n->mirror=3;n->xreg[15]=1;}
 n->battery=!!(h[6]&2);n->trainer=!!(h[6]&4);n->region=nes2?(h[12]&1):(h[9]&1);
 n->mmcshift=16;n->mmcctrl=12;n->ramctl=128;if(n->mapper==1&&!n->four)n->mirror=3;
 return 1;
}
static u32 pa(u16 a){u32 p=a&31;if((p&19)==16)p-=16;return p;}
static u32 mmc3chr(Nes*n,u16 a);
static u32 na(Nes*n,u16 a){u32 q=(a-0x2000)&4095,t=q>>10;if(n->mapper==118)return ((mmc3chr(n,t*1024)>>7)&1)*1024+(q&1023);return (n->mirror==2?t:n->mirror==3?0:n->mirror==4?1:n->mirror?t&1:t>>1)*1024+(q&1023);}
static u32 mmc3chr(Nes*n,u16 a){u32 slot=(a>>10)^((n->mmcsel&128)?4:0);return slot<2?(n->mmcreg[0]&254)+slot:slot<4?(n->mmcreg[1]&254)+(slot&1):n->mmcreg[slot-2];}
static u32 chraddr(Nes*n,u16 a){
 u32 b=n->chrbank*8+(a>>10);
 if(n->mapper==1)b=(n->mmcctrl&16)?((a<4096?n->mmcchr0:n->mmcchr1)*4+(a>>10&3)):((n->mmcchr0&30)*4+(a>>10));
 if(n->mapper==4||n->mapper==118)b=mmc3chr(n,a);
 if(n->mapper==37)b=(mmc3chr(n,a)&127)|((n->xreg[0]&4)?128:0);
 if(n->mapper==119){b=mmc3chr(n,a);if(b&64)return n->chrram_at+(b&7)*1024+(a&1023);b&=63;}
 if(n->mapper==30)b=((n->bank>>5)&3)*8+(a>>10);
 if(n->mapper==32||n->mapper==69)b=n->xreg[a>>10];
 if(n->mapper==9||n->mapper==10)b=n->mmcreg[(a>=4096?2:0)+n->mmcreg[6+(a>=4096)]]*4+(a>>10&3);
 return (b*1024+(a&1023))%n->chrsize;
}
static u8 pr(Nes*n,u16 a){a&=0x3fff;if(a<0x2000){u8 v=n->chr[chraddr(n,a)];if(n->mapper==9||n->mapper==10){if(a==0xfd8||(n->mapper==10&&a>=0xfd8&&a<=0xfdf))n->mmcreg[6]=0;if(a==0xfe8||(n->mapper==10&&a>=0xfe8&&a<=0xfef))n->mmcreg[6]=1;if(a>=0x1fd8&&a<=0x1fdf)n->mmcreg[7]=0;if(a>=0x1fe8&&a<=0x1fef)n->mmcreg[7]=1;}return v;}if(a<0x3f00)return n->nt[na(n,a)];return n->pal[pa(a)];}
static void pw(Nes*n,u16 a,u8 v){a&=0x3fff;if(a<0x2000){u32 i=chraddr(n,a);if(n->chr_ram||i>=n->chrsize)n->chr[i]=v;}else if(a<0x3f00)n->nt[na(n,a)]=v;else n->pal[pa(a)]=v&63;}
static u32 prgaddr(Nes*n,u16 a){
 u32 off=a-0x8000,slot=off>>14,b=n->bank,last=n->prgsize/16384-1;
 switch(n->mapper){
 case 30:off=(slot?last:(b&31))*16384+(a&16383);break;
 case 32:{u32 s=off>>13,l=n->prgsize/8192-1,p0=n->xreg[8]&31,m=n->xreg[10]&2;u32 banks[4]={m?l-1:p0,n->xreg[9]&31,m?p0:l-1,l};off=banks[s]*8192+(a&8191);break;}
 case 69:{u32 s=off>>13,l=n->prgsize/8192-1;off=(s==3?l:(u32)(n->xreg[9+s]&63))*8192+(a&8191);break;}
 case 232:{u32 outer=((n->xreg[0]>>3)&3)*4;off=(outer+(slot?3:(n->xreg[1]&3)))*16384+(a&16383);break;}
 case 1:{u32 mode=n->mmcctrl>>2&3,mb=n->mmcprg&15;off=(mode<2?(mb&14)+slot:mode==2?(slot?mb:0):(slot?last:mb))*16384+(a&16383);break;}
 case 2:case 71:case 10:off=(slot?last:b)*16384+(a&16383);break;
 case 4:case 37:case 118:case 119:{u32 s=off>>13,l=n->prgsize/8192-1;u32 banks[4]={n->mmcreg[6]&63,n->mmcreg[7]&63,l-1,l};if(n->mmcsel&64){banks[0]=l-1;banks[2]=n->mmcreg[6]&63;}
  u32 k=banks[s];if(n->mapper==37){u32 q=n->xreg[0]&7;k=q<=2?k&7:q==3?(k&7)|8:q==7?(k&7)|32:(k&15)|16;}off=k*8192+(a&8191);break;}
 case 9:{u32 s=off>>13;off=(s? n->prgsize/8192-4+s:b)*8192+(a&8191);break;}
 case 7:case 11:case 66:case 144:off=b*32768+off;break;
 }return off%n->prgsize;
}
static void mapperwrite(Nes*n,u16 a,u8 v){
 switch(n->mapper){
 case 1:if(v&128){n->mmcshift=16;n->mmcctrl|=12;}else{int commit=n->mmcshift&1;n->mmcshift=(n->mmcshift>>1)|((v&1)<<4);if(commit){u8 d=n->mmcshift;switch((a>>13)&3){case 0:n->mmcctrl=d;break;case 1:n->mmcchr0=d;break;case 2:n->mmcchr1=d;break;case 3:n->mmcprg=d;break;}n->mmcshift=16;}}if(!n->four){static const u8 m[]={3,4,1,0};n->mirror=m[n->mmcctrl&3];}break;
 case 2:n->bank=v;break;case 3:n->chrbank=v;break;
 case 30:if(!n->battery||a>=0xc000){if(!n->battery)v&=n->prg[prgaddr(n,a)];n->bank=v;if(n->xreg[15])n->mirror=(v&128)?4:3;}break;
 case 32:switch(a&0xf000){case 0x8000:n->xreg[8]=v;break;case 0x9000:n->xreg[10]=v;if(!n->four)n->mirror=!(v&1);break;case 0xa000:n->xreg[9]=v;break;case 0xb000:n->xreg[a&7]=v;break;}break;
 case 69:if(a<0xa000)n->xcmd=v&15;else if(a<0xc000){u32 c=n->xcmd;if(c<12)n->xreg[c]=v;else if(c==12){static const u8 m[]={1,0,3,4};if(!n->four)n->mirror=m[v&3];}
  else if(c==13){n->xreg[13]=v;n->irqrequest=0;}else if(c==14)n->xirq=(n->xirq&0xff00)|v;else n->xirq=(n->xirq&255)|((u16)v<<8);}break;
 case 144:{u8 r=n->prg[prgaddr(n,a)];v=(v&r)|(r&1);n->bank=v&3;n->chrbank=v>>4;break;}
 case 232:if(a<0xc000)n->xreg[0]=v;else n->xreg[1]=v;break;
 case 4:case 37:case 118:case 119:switch(a&0xe001){case 0x8000:n->mmcsel=v;break;case 0x8001:n->mmcreg[n->mmcsel&7]=v;break;case 0xa000:if(!n->four&&n->mapper!=118)n->mirror=!(v&1);break;case 0xa001:n->ramctl=v;break;case 0xc000:n->irqreload=v;break;case 0xc001:n->irqpending=1;break;case 0xe000:n->irqenable=n->irqrequest=0;break;case 0xe001:n->irqenable=1;break;}break;
 case 7:n->bank=v&7;n->mirror=(v&16)?4:3;break;
 case 9:case 10:if(a>=0xa000&&a<0xb000)n->bank=v&15;else if(a>=0xb000&&a<0xf000)n->mmcreg[(a>>12)-11]=v&31;else if(a>=0xf000)n->mirror=!(v&1);break;
 case 11:n->bank=v&3;n->chrbank=v>>4;break;
 case 66:n->bank=(v>>4)&3;n->chrbank=v&3;break;
 case 71:if(a>=0xc000)n->bank=v&15;break;
 }
}
static int mmc3(Nes*n){return n->mapper==4||n->mapper==37||n->mapper==118||n->mapper==119;}
static int ramread(Nes*n){return !(n->mapper==1&&(n->mmcprg&16))&&!(mmc3(n)&&!(n->ramctl&128))&&!(n->mapper==69&&(n->xreg[8]&192)!=192);}
static void apuwrite(Nes*n,u16 a,u8 v);
static u8 rd(Nes*n,u16 a){
 if(a<0x2000)return n->ram[a&2047];
 if(a<0x4000){u8 r=n->open;switch(a&7){
 case 2:r=(n->status&224)|(n->open&31);n->status&=127;n->latch=0;if(n->line==241&&n->dot<4)n->nmi=0;break;
 case 4:r=n->oam[n->oamaddr];break;
 case 7:{u16 v=n->v&0x3fff;r=pr(n,v);if(v<0x3f00){u8 old=n->buffer;n->buffer=r;r=old;}else n->buffer=pr(n,v-0x1000);n->v=(n->v+((n->ctrl&4)?32:1))&0x7fff;break;}
 }n->open=r;return r;}
 if(a==0x4016||a==0x4017){u32 p=a&1;u8 r=n->strobe?n->pad[p]:n->shift[p];if(!n->strobe)n->shift[p]=(n->shift[p]>>1)|128;return 0x40|(r&1);}
 if(a==0x4015){u8 r=(n->frameirq?64:0)|(n->dmcirq?128:0)|(n->dmcleft?16:0);for(u32 i=0;i<4;i++)if(n->length[i])r|=1<<i;n->frameirq=0;return r;}
 if(a>=0x6000&&a<0x8000){if(n->mapper==69&&!(n->xreg[8]&64))return n->prg[((n->xreg[8]&63)*8192+(a&8191))%n->prgsize];return ramread(n)?n->sram[a&8191]:0;}
 if(a>=0x8000){return n->prg[prgaddr(n,a)];}return 0;
}
static void apuclock(Nes*n,u32 c);
static void tick(Nes*n,u32 c);
static void wr(Nes*n,u16 a,u8 v){
 if(a<0x2000)n->ram[a&2047]=v;
 else if(a<0x4000){n->open=v;switch(a&7){
 case 0:if(!(n->ctrl&128)&&(v&128)&&(n->status&128))n->nmi=2;n->ctrl=v;n->t=(n->t&0x73ff)|((v&3)<<10);break;
 case 1:n->mask=v;break;case 3:n->oamaddr=v;break;case 4:n->oam[n->oamaddr++]=v;break;
 case 5:if(!n->latch){n->scrollx=v;n->t=(n->t&0x7fe0)|(v>>3);}else {n->scrolly=v;n->t=(n->t&0x0c1f)|((v&7)<<12)|((v&248)<<2);}n->latch^=1;break;
 case 6:if(!n->latch)n->t=(n->t&255)|((v&63)<<8);else{n->t=(n->t&0x7f00)|v;n->v=n->t;}n->latch^=1;break;
 case 7:pw(n,n->v,v);n->v=(n->v+((n->ctrl&4)?32:1))&0x7fff;break;
 }}
 else if(a==0x4014){for(u32 j=0;j<256;j++)n->oam[n->oamaddr++]=rd(n,(v<<8)|j);tick(n,513+(n->cycles&1));}
 else if(a==0x4016){if(n->strobe||v&1){n->shift[0]=n->pad[0];n->shift[1]=n->pad[1];}n->strobe=v&1;}
 else if(a>=0x4000&&a<0x4018)apuwrite(n,a,v);
 else if(a>=0x6000&&a<0x8000){if(n->mapper==37){if((n->ramctl&192)==128)n->xreg[0]=v;}else if(ramread(n)&&!(mmc3(n)&&(n->ramctl&64)))n->sram[a&8191]=v;}
 else if(a>=0x8000){mapperwrite(n,a,v);}
}
static u32 rgb(Nes*n,u32 idx){u32 c=colors[idx&((n->mask&1)?48:63)],e=n->mask>>5;if(!e)return c;if(n->region)e=(e&4)|((e&1)<<1)|((e&2)>>1);u32 r=c>>16,g=c>>8&255,b=c&255;if(e&1){g=g*3/4;b=b*3/4;}if(e&2){r=r*3/4;b=b*3/4;}if(e&4){r=r*3/4;g=g*3/4;}return (r<<16)|(g<<8)|b;}
static void render(Nes*n,u32 y){
 n->hitdot=0;n->overflow=0;u8 opaque[256],used[256];u32 cached=0xffff,lo_bg=0,hi_bg=0,at_bg=0;u32 base=(n->v>>10)&3;
 for(u32 x=0;x<256;x++){u32 b=0,at=0; if((n->mask&8)&&(x>=8||(n->mask&2))){
 u32 sx=x+((n->v&31)*8)+(n->scrollx&7),sy=((n->v>>5)&31)*8+(n->v>>12&7),nt=0x2000+((base^((sx/256)&1))*1024);sx%=256;
 u32 addr=nt+(sy>>3)*32+(sx>>3),bit=7-(sx&7);if(cached!=addr){cached=addr;u32 tile=pr(n,addr),p=((n->ctrl&16)?4096:0)+tile*16+(sy&7);lo_bg=pr(n,p);hi_bg=pr(n,p+8);at_bg=(pr(n,nt+960+(sy>>5)*8+(sx>>5))>>(((sy&16)>>2)|((sx&16)>>3)))&3;} b=((lo_bg>>bit)&1)|(((hi_bg>>bit)&1)<<1);at=at_bg;}
 opaque[x]=b!=0;used[x]=0;n->pixels[y*256+x]=rgb(n,pr(n,0x3f00+(b?at*4+b:0)));}
 if(!(n->mask&16))return;
 u32 count=0,height=(n->ctrl&32)?16:8;
 for(u32 s=0;s<64;s++){u8 *o=n->oam+s*4;int row=(y-o[0]-1)&255;if(row<0||row>=(int)height)continue;if(++count>8){n->overflow=1;break;}
 if(o[2]&128)row=(int)height-1-row;
 u32 p=height==16?((o[1]&1)*4096+(o[1]&254)*16+(row/8)*16+(row&7)):((n->ctrl&8)?4096:0)+o[1]*16+row;
 u32 lo=pr(n,p),hi=pr(n,p+8);
 for(u32 k=0;k<8;k++){u32 x=o[3]+k;if(x>=256||(x<8&&!(n->mask&4)))continue;u32 bit=(o[2]&64)?k:7-k,b=((lo>>bit)&1)|(((hi>>bit)&1)<<1);if(!b)continue;
 if(s==0&&opaque[x]&&x!=255&&!n->hitdot)n->hitdot=x+1;
 if(!used[x]&&(!(o[2]&32)||!opaque[x]))n->pixels[y*256+x]=rgb(n,pr(n,0x3f10+(o[2]&3)*4+b));
 used[x]=1;}
 }
}
static void scrollline(Nes*n){if(n->mask&24){if((n->v&0x7000)!=0x7000)n->v+=0x1000;else{n->v&=~0x7000;u32 y=n->v>>5&31;if(y==29){y=0;n->v^=0x800;}else if(y==31)y=0;else y++;n->v=(n->v&~0x3e0)|(y<<5);}n->v=(n->v&~0x41f)|(n->t&0x41f);}}
static void mapperclock(Nes*n){if(mmc3(n)&&(n->mask&24)){if(!n->irqcount||n->irqpending)n->irqcount=n->irqreload;else n->irqcount--;n->irqpending=0;if(!n->irqcount&&n->irqenable)n->irqrequest=1;}}
static void tick(Nes*n,u32 c){
 apuclock(n,c);n->cycles+=c;if(n->mapper==69&&(n->xreg[13]&128)){u32 old=n->xirq;n->xirq-=c;if(c>old&&(n->xreg[13]&1))n->irqrequest=1;}n->clockfrac+=c*(n->region?16:15);u32 dots=n->clockfrac/5;n->clockfrac%=5;
 while(dots){u32 prerender=n->region?311:261,limit=341;if(n->line==prerender&&!n->region&&(n->frame&1)&&(n->mask&24)&&n->dot<340)limit=340;
 if(n->line<240&&!n->line_rendered){render(n,n->line);n->line_rendered=1;}
 u32 step=limit-n->dot;if(step>dots)step=dots;u32 before=n->dot,after=before+step;
 if(n->line<240){if(n->hitdot&&before<n->hitdot&&after>=n->hitdot)n->status|=64;if(n->overflow&&before<257&&after>=257)n->status|=32;if(before<256&&after>=256)scrollline(n);}
 if((n->line<240||n->line==prerender)&&before<260&&after>=260)mapperclock(n);
 if(n->line==241&&before<1&&after>=1){n->status|=128;if(n->ctrl&128)n->nmi=2;}
 if(n->line==prerender&&before<1&&after>=1)n->status&=31;
 n->dot=after;dots-=step;if(after==limit){n->dot=0;n->line_rendered=0;if(++n->line==prerender+1){n->line=0;if(n->mask&24)n->v=n->t;n->frame++;}}
 }
}
static u8 f(Nes*n){return rd(n,n->pc++);}
static u16 word(Nes*n){u16 a=f(n);return a|((u16)f(n)<<8);}
static u16 zpword(Nes*n,u8 a){u8 lo=rd(n,a);return lo|((u16)rd(n,(u8)(a+1))<<8);}
static void push(Nes*n,u8 v){wr(n,0x100+n->s--,v);}
static u8 pop(Nes*n){return rd(n,0x100+ ++n->s);}
static void nz(Nes*n,u8 v){n->p=(n->p&~(N|Z))|(v&N)|(v?0:Z);}
static void flag(Nes*n,u8 b,int v){n->p=(n->p&~b)|(v?b:0);}
static void adc(Nes*n,u8 v){u32 r=n->a+v+(n->p&C);flag(n,C,r>255);flag(n,V,(~(n->a^v)&(n->a^r)&128)!=0);n->a=r;nz(n,n->a);}
static void cmp(Nes*n,u8 a,u8 b){flag(n,C,a>=b);nz(n,a-b);}
static void intr(Nes*n,u16 v,u8 b){push(n,n->pc>>8);push(n,n->pc);push(n,(n->p&~B)|U|b);n->p|=I;n->pc=rd(n,v)|((u16)rd(n,v+1)<<8);}
void nes_reset(Nes*n){
 /* A guessed board with CHR RAM: AxROM when the first 32 KiB end with the same reset vector as the last 16 KiB
    (AxROM starts in any bank, so each bank has the vectors), else UxROM. */
 if(n->guessed&&n->mapper==2&&n->prgsize>=65536&&n->prg[0x7ffc]==n->prg[n->prgsize-4]&&n->prg[0x7ffd]==n->prg[n->prgsize-3])n->mapper=7;
n->s=0xfd;n->p=I|U;n->pc=rd(n,0xfffc)|((u16)rd(n,0xfffd)<<8);n->noise=1;n->dmcvalue=64;n->halt=0;}
static u16 indexed(u16 a,u8 i,u32 *c){u16 b=a+i;*c+=(a&0xff00)!=(b&0xff00);return b;}
void nes_step(Nes*n){
 if(n->halt)return;
 /* 1.2: the NMI waits for the end of the next instruction, as the 6502 sees it: a loop reading $2002 may
    see the Vblank flag before an NMI handler that reads $2002 too (1.1 took the NMI first, for ever). */
 if(n->nmi==1){n->nmi=0;intr(n,0xfffa,0);tick(n,7);return;}if(n->nmi)n->nmi=1;
 if((n->irqrequest||n->frameirq||n->dmcirq)&&!(n->p&I)){intr(n,0xfffe,0);tick(n,7);return;}
 u8 op=f(n),v=0;u16 a=0;u32 c=2,extra=0;
 if((op&3)==3 && ((op>>5)<4||(op>>5)>=6||((op>>5)==4&&((op>>2&7)==0||(op>>2&7)==1||(op>>2&7)==3||(op>>2&7)==5)))){
 u32 mode=op>>2&7,k=op>>5;if(mode==2){v=f(n);switch(op){case 0x0b:case 0x2b:n->a&=v;nz(n,n->a);flag(n,C,n->a&128);break;case 0x4b:n->a&=v;flag(n,C,n->a&1);n->a>>=1;nz(n,n->a);break;case 0x6b:n->a&=v;n->a=(n->a>>1)|((n->p&C)<<7);nz(n,n->a);flag(n,C,n->a&64);flag(n,V,((n->a>>6)^(n->a>>5))&1);break;case 0xcb:{u8 x=n->a&n->x;flag(n,C,x>=v);n->x=x-v;nz(n,n->x);break;}case 0xeb:adc(n,~v);break;} }
 else{switch(mode){case 0:a=zpword(n,(u8)(f(n)+n->x));c=8;break;case 1:a=f(n);c=5;break;case 3:a=word(n);c=6;break;case 4:a=zpword(n,f(n))+n->y;c=8;break;case 5:a=(u8)(f(n)+(k==4?n->y:n->x));c=6;break;case 6:a=word(n)+n->y;c=7;break;default:a=word(n)+n->x;c=7;break;}
 if(k==4){wr(n,a,n->a&n->x);c=mode==0?6:mode==3?4:mode==5?4:3;}else{v=rd(n,a);if(n->mapper!=1||a<0x8000)wr(n,a,v);u8 carry=n->p&C;switch(k){case 0:flag(n,C,v&128);v<<=1;n->a|=v;nz(n,n->a);break;case 1:flag(n,C,v&128);v=(v<<1)|carry;n->a&=v;nz(n,n->a);break;case 2:flag(n,C,v&1);v>>=1;n->a^=v;nz(n,n->a);break;case 3:flag(n,C,v&1);v=(v>>1)|(carry<<7);adc(n,v);break;case 6:v--;cmp(n,n->a,v);break;case 7:v++;adc(n,~v);break;}wr(n,a,v);}}
 }else if((op&3)==1&&op!=0x89){
 u32 mode=(op>>2)&7,kind=op>>5;
 switch(mode){case 0:a=zpword(n,(u8)(f(n)+n->x));c=6;break;case 1:a=f(n);c=3;break;case 2:a=n->pc++;c=2;break;case 3:a=word(n);c=4;break;case 4:a=indexed(zpword(n,f(n)),n->y,&extra);c=5;break;case 5:a=(u8)(f(n)+n->x);c=4;break;case 6:a=indexed(word(n),n->y,&extra);c=4;break;case 7:a=indexed(word(n),n->x,&extra);c=4;break;}
 if(kind==4){wr(n,a,n->a);if(mode==4||mode>=6)c++;}else{c+=extra;v=rd(n,a);switch(kind){case 0:n->a|=v;nz(n,n->a);break;case 1:n->a&=v;nz(n,n->a);break;case 2:n->a^=v;nz(n,n->a);break;case 3:adc(n,v);break;case 5:n->a=v;nz(n,v);break;case 6:cmp(n,n->a,v);break;case 7:adc(n,~v);break;}}
 }else if((op&3)==2 && ((op>>5)<4) && (((op>>2)&7)==1||((op>>2)&7)==2||((op>>2)&7)==3||((op>>2)&7)==5||((op>>2)&7)==7)){
 u32 m=(op>>2)&7,k=op>>5;if(m==2){v=n->a;c=2;}else{switch(m){case 1:a=f(n);c=5;break;case 3:a=word(n);c=6;break;case 5:a=(u8)(f(n)+n->x);c=6;break;default:a=word(n)+n->x;c=7;break;}v=rd(n,a);if(n->mapper!=1||a<0x8000)wr(n,a,v);}
 u8 carry=n->p&C;flag(n,C,k<2?v&128:v&1);switch(k){case 0:v<<=1;break;case 1:v=(v<<1)|carry;break;case 2:v>>=1;break;case 3:v=(v>>1)|(carry<<7);break;}nz(n,v);if(m==2)n->a=v;else wr(n,a,v);
 }else if((op&31)==16){u8 flags[4]={N,V,C,Z};u8 want=(op>>5)&1;int d=(signed char)f(n);if(!!(n->p&flags[op>>6])==want){u16 old=n->pc;n->pc+=d;c=3+((old&0xff00)!=(n->pc&0xff00));}}
 else switch(op){
 case 0x00:n->pc++;intr(n,0xfffe,B);c=7;break;
 case 0x20:a=word(n);n->pc--;push(n,n->pc>>8);push(n,n->pc);n->pc=a;c=6;break;
 case 0x40:n->p=(pop(n)&~B)|U;n->pc=pop(n);n->pc|=(u16)pop(n)<<8;c=6;break;
 case 0x60:n->pc=pop(n);n->pc|=(u16)pop(n)<<8;n->pc++;c=6;break;
 case 0x4c:n->pc=word(n);c=3;break;
 case 0x6c:a=word(n);n->pc=rd(n,a)|((u16)rd(n,(a&0xff00)|((a+1)&255))<<8);c=5;break;
 case 0x08:push(n,n->p|B|U);c=3;break;case 0x28:n->p=(pop(n)&~B)|U;c=4;break;
 case 0x48:push(n,n->a);c=3;break;case 0x68:n->a=pop(n);nz(n,n->a);c=4;break;
 case 0x18:n->p&=~C;break;case 0x38:n->p|=C;break;case 0x58:n->p&=~I;break;case 0x78:n->p|=I;break;case 0xb8:n->p&=~V;break;case 0xd8:n->p&=~D;break;case 0xf8:n->p|=D;break;
 case 0x88:nz(n,--n->y);break;case 0xc8:nz(n,++n->y);break;case 0xca:nz(n,--n->x);break;case 0xe8:nz(n,++n->x);break;
 case 0x8a:n->a=n->x;nz(n,n->a);break;case 0x98:n->a=n->y;nz(n,n->a);break;case 0xaa:n->x=n->a;nz(n,n->x);break;case 0xa8:n->y=n->a;nz(n,n->y);break;case 0xba:n->x=n->s;nz(n,n->x);break;case 0x9a:n->s=n->x;break;
 case 0x24:a=f(n);c=3;goto bit;case 0x2c:a=word(n);c=4;bit:v=rd(n,a);flag(n,Z,!(v&n->a));n->p=(n->p&~(N|V))|(v&(N|V));break;
 case 0x84:case 0x86:a=f(n);c=3;goto store;
 case 0x94:a=(u8)(f(n)+n->x);c=4;goto store;case 0x96:a=(u8)(f(n)+n->y);c=4;goto store;
 case 0x8c:case 0x8e:a=word(n);c=4;store:wr(n,a,(op&2)?n->x:n->y);break;
 case 0xa0:case 0xa2:v=f(n);goto load;
 case 0xa4:case 0xa6:a=f(n);c=3;goto loadmem;
 case 0xb4:a=(u8)(f(n)+n->x);c=4;goto loadmem;case 0xb6:a=(u8)(f(n)+n->y);c=4;goto loadmem;
 case 0xac:case 0xae:a=word(n);c=4;goto loadmem;
 case 0xbc:a=indexed(word(n),n->x,&extra);c=4+extra;goto loadmem;case 0xbe:a=indexed(word(n),n->y,&extra);c=4+extra;loadmem:v=rd(n,a);load:if(op&2)n->x=v;else n->y=v;nz(n,v);break;
 case 0xc0:case 0xe0:v=f(n);goto compare;case 0xc4:case 0xe4:v=rd(n,f(n));c=3;goto compare;case 0xcc:case 0xec:v=rd(n,word(n));c=4;compare:cmp(n,(op&32)?n->x:n->y,v);break;
 case 0xc6:case 0xe6:a=f(n);c=5;goto incdec;case 0xd6:case 0xf6:a=(u8)(f(n)+n->x);c=6;goto incdec;case 0xce:case 0xee:a=word(n);c=6;goto incdec;case 0xde:case 0xfe:a=word(n)+n->x;c=7;incdec:v=rd(n,a);if(n->mapper!=1||a<0x8000)wr(n,a,v);v+=((op&32)?1:-1);wr(n,a,v);nz(n,v);break;
 case 0xa3:a=zpword(n,(u8)(f(n)+n->x));c=6;goto lax;case 0xa7:a=f(n);c=3;goto lax;case 0xaf:a=word(n);c=4;goto lax;case 0xb3:a=indexed(zpword(n,f(n)),n->y,&extra);c=5+extra;goto lax;case 0xb7:a=(u8)(f(n)+n->y);c=4;goto lax;case 0xbf:a=indexed(word(n),n->y,&extra);c=4+extra;goto lax;case 0xab:n->a=n->x=f(n);nz(n,n->a);break;lax:n->a=n->x=rd(n,a);nz(n,n->a);break;
 case 0xbb:a=indexed(word(n),n->y,&extra);c=4+extra;n->a=n->x=n->s=rd(n,a)&n->s;nz(n,n->a);break;
 case 0x8b:n->a=n->x&f(n);nz(n,n->a);break;
 case 0x93:a=zpword(n,f(n))+n->y;c=6;wr(n,a,n->a&n->x&((a>>8)+1));break;
 case 0x9f:case 0x9b:case 0x9e:case 0x9c:a=word(n)+(op==0x9c?n->x:n->y);c=5;if(op==0x9b)n->s=n->a&n->x;v=op==0x9e?n->x:op==0x9c?n->y:n->a&n->x;wr(n,a,v&((a>>8)+1));break;
 case 0x04:case 0x44:case 0x64:rd(n,f(n));c=3;break;
 case 0x14:case 0x34:case 0x54:case 0x74:case 0xd4:case 0xf4:rd(n,(u8)(f(n)+n->x));c=4;break;
 case 0x0c:rd(n,word(n));c=4;break;
 case 0x1c:case 0x3c:case 0x5c:case 0x7c:case 0xdc:case 0xfc:a=indexed(word(n),n->x,&extra);rd(n,a);c=4+extra;break;
 case 0xea:case 0x1a:case 0x3a:case 0x5a:case 0x7a:case 0xda:case 0xfa:break;
 case 0x80:case 0x82:case 0x89:case 0xc2:case 0xe2:f(n);break;
 default:n->halt=1;n->illegal=op;break;
 }
 tick(n,c);
}
void nes_frame(Nes*n){n->audiocount=0;u32 target=n->frame+1;while(n->frame!=target&&!n->halt)nes_step(n);}
static const u8 lengths[32]={10,254,20,2,40,4,80,6,160,8,60,10,14,12,26,14,12,16,24,18,48,20,96,22,192,24,72,26,16,28,32,30};
static u32 cpuclock(Nes*n){return n->region?1662607:1789773;}
static void quarter(Nes*n){
 for(u32 i=0;i<4;i++){if(i==2)continue;u8 r=n->apu[i*4];if(n->envstart[i]){n->envstart[i]=0;n->env[i]=15;n->envdiv[i]=r&15;}else if(n->envdiv[i])n->envdiv[i]--;else{n->envdiv[i]=r&15;if(n->env[i])n->env[i]--;else if(r&32)n->env[i]=15;}}
 if(n->linearreload)n->linear=n->apu[8]&127;else if(n->linear)n->linear--;if(!(n->apu[8]&128))n->linearreload=0;
}
static int target(Nes*n,u32 i){u32 r=i*4,t=n->apu[r+2]|((n->apu[r+3]&7)<<8),s=n->apu[r+1],d=t>>(s&7);return (s&8)?(int)t-(int)d-(i==0):(int)t+(int)d;}
static void half(Nes*n){
 for(u32 i=0;i<4;i++)if(n->length[i]&&!(n->apu[i*4]&(i==2?128:32)))n->length[i]--;
 for(u32 i=0;i<2;i++){u32 r=i*4,s=n->apu[r+1],t=n->apu[r+2]|((n->apu[r+3]&7)<<8);int v=target(n,i);if(!n->sweepdiv[i]&&(s&128)&&(s&7)&&t>=8&&v>=0&&v<=2047){n->apu[r+2]=v;n->apu[r+3]=(n->apu[r+3]&248)|(v>>8);}if(!n->sweepdiv[i]||n->sweepreload[i]){n->sweepdiv[i]=(s>>4)&7;n->sweepreload[i]=0;}else n->sweepdiv[i]--;}
}
static void dmc_restart(Nes*n){n->dmcaddr=0xc000+n->apu[18]*64;n->dmcleft=n->apu[19]*16+1;}
static void apuwrite(Nes*n,u16 a,u8 v){
 u32 r=a-0x4000;n->apu[r]=v;
 if(r<=15&&(r&3)==3){u32 i=r>>2;if(n->apu[21]&(1<<i))n->length[i]=lengths[v>>3];n->envstart[i]=1;if(i<2)n->phase[i]=0;if(i==2)n->linearreload=1;}
 if(r==1||r==5)n->sweepreload[r>>2]=1;
 if(r==16&&!(v&128))n->dmcirq=0;
 if(r==17)n->dmcvalue=v&127;
 if(r==21){for(u32 i=0;i<4;i++)if(!(v&(1<<i)))n->length[i]=0;if(!(v&16))n->dmcleft=0;else if(!n->dmcleft)dmc_restart(n);n->dmcirq=0;}
 if(r==23){n->apustep=0;n->apucycles=0;if(v&64)n->frameirq=0;if(v&128){quarter(n);half(n);}}
}
static short sample(Nes*n){
 static const u8 duty[4]={1,2,4,6};static const u16 periods[2][16]={{4,8,16,32,64,96,128,160,202,254,380,508,762,1016,2034,4068},{4,8,14,30,60,88,118,148,188,236,354,472,708,944,1890,3778}};
 int mix=0;u32 clk=cpuclock(n);
 for(u32 i=0;i<3;i++){u32 r=i*4,t=n->apu[r+2]|((n->apu[r+3]&7)<<8);if(!n->length[i]||(i==2&&!n->linear)||(i<2&&(t<8||((n->apu[r+1]&7)&&target(n,i)>2047))))continue;
 u32 steps=i==2?32:8,rate=clk/((t+1)*(i==2?1:2));n->phase[i]=(n->phase[i]+rate)%(48000*steps);u32 pos=n->phase[i]/48000;
 if(i==2)mix+=((int)(pos<16?pos:31-pos)-7)*180;
 else{int amp=((n->apu[r]&16)?n->apu[r]&15:n->env[i])*180;mix+=pos<duty[n->apu[r]>>6]?amp:-amp;}}
 n->noise_phase+=clk/periods[n->region][n->apu[14]&15];while(n->noise_phase>=48000){n->noise_phase-=48000;u32 b=(n->noise^(n->noise>>((n->apu[14]&128)?6:1)))&1;n->noise=(n->noise>>1)|(b<<14);}if(n->length[3]){int amp=((n->apu[12]&16)?n->apu[12]&15:n->env[3])*100;mix+=(n->noise&1)?-amp:amp;}
 mix+=((int)n->dmcvalue-64)*45;return mix;
}
static void apuclock(Nes*n,u32 c){
 static const u16 rates[2][16]={{428,380,340,320,286,254,226,214,190,160,142,128,106,85,72,54},{398,354,316,298,276,236,210,198,176,148,132,118,98,78,66,50}};
 u32 q=n->region?8313:7457;n->apucycles+=c;while(n->apucycles>=q){n->apucycles-=q;u32 s=++n->apustep;if(!(n->apu[23]&128)){quarter(n);if(!(s&1))half(n);if(s==4){if(!(n->apu[23]&64))n->frameirq=1;n->apustep=0;}}else{if(s!=4)quarter(n);if(s==2||s==5)half(n);if(s==5)n->apustep=0;}}
 n->dmctimer+=c;u32 rate=rates[n->region][n->apu[16]&15];while(n->dmctimer>=rate){n->dmctimer-=rate;if(!n->dmcbits&&n->dmcleft){n->dmcshift=rd(n,n->dmcaddr);n->dmcaddr=n->dmcaddr==0xffff?0x8000:n->dmcaddr+1;n->dmcbits=8;if(!--n->dmcleft){if(n->apu[16]&64)dmc_restart(n);else if(n->apu[16]&128)n->dmcirq=1;}}if(n->dmcbits){if(n->dmcshift&1){if(n->dmcvalue<=125)n->dmcvalue+=2;}else if(n->dmcvalue>=2)n->dmcvalue-=2;n->dmcshift>>=1;n->dmcbits--;}}
 n->samplefrac+=c*48000;u32 clk=cpuclock(n);while(n->samplefrac>=clk){n->samplefrac-=clk;short v=sample(n);if(n->audiocount<1000)n->audio[n->audiocount++]=v;}
}
void nes_audio(Nes*n,short*out,u32 count){for(u32 i=0;i<count;i++)out[i]=i<n->audiocount?n->audio[i]:0;}
