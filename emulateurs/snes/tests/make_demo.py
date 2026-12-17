"""Original 32 KiB LoROM demo: colorful tile pattern, directional scrolling."""
from pathlib import Path
import sys
rom=bytearray(32768); code=bytearray(); labels={}; fix=[]
def e(*v):code.extend(v)
def label(n):labels[n]=0x8000+len(code)
def br(op,n):e(op,0);fix.append((len(code)-1,n,False))
def jump(n):e(0x4c,0,0);fix.append((len(code)-2,n,True))
def w(a,v):e(0xa9,v,0x8d,a&255,a>>8)
def dma(src,dst,length,mode):
    for a,v in [(0x4300,mode),(0x4301,dst),(0x4302,src&255),(0x4303,src>>8),(0x4304,0),(0x4305,length&255),(0x4306,length>>8),(0x420b,1)]:w(a,v)
e(0x78,0x18,0xfb,0xc2,0x10,0xa2,0xff,0x1f,0x9a,0xe2,0x20)
w(0x2100,0x80);w(0x2105,1);w(0x2107,0x10);w(0x210b,0);w(0x2115,0x80)
w(0x2121,0);dma(0x9000,0x22,32,0)
w(0x2116,0);w(0x2117,0);dma(0x9020,0x18,64,1)
w(0x2116,0);w(0x2117,0x10);dma(0x9060,0x18,2048,1)
w(0x212c,1);w(0x4200,1);w(0x2100,15);w(0,0);w(1,0)
label('off');e(0xad,0x12,0x42);br(0x30,'off')
label('on');e(0xad,0x12,0x42);br(0x10,'on')
label('joy');e(0xad,0x12,0x42,0x29,1);br(0xd0,'joy')
for name,bit,op,zp in [('r',1,0xe6,0),('l',2,0xc6,0),('d',4,0xe6,1),('u',8,0xc6,1)]:
    e(0xad,0x19,0x42,0x29,bit);br(0xf0,name);e(op,zp);label(name)
for zp,a in [(0,0x210d),(1,0x210e)]:
    e(0xa5,zp,0x8d,a&255,a>>8);w(a,0)
jump('off')
for i,name,absolute in fix:
    a=labels[name]
    if absolute:code[i:i+2]=a.to_bytes(2,'little')
    else:
        d=a-(0x8000+i+1);assert -128<=d<128;code[i]=d&255
rom[:len(code)]=code
palette=[0x0000,0x7c00,0x03e0,0x001f,0x7fff]+[0]*11
rom[0x1000:0x1020]=b''.join(c.to_bytes(2,'little') for c in palette)
for y in range(8):
    rom[0x1020+32+y*2]=0x55 if y%2==0 else 0xaa
    rom[0x1020+32+y*2+1]=0x33
for i in range(1024):rom[0x1060+i*2]=1 if (i%32+i//32)%4!=0 else 0
rom[0x7fc0:0x7fd5]=b'XSNES ORIGINAL DEMO  '
rom[0x7fd5:0x7fda]=bytes([0x20,0,5,0,1])
rom[0x7ffa:0x8000]=bytes([0,128])*3
checksum=(sum(rom)+510)&65535
rom[0x7fdc:0x7fe0]=(checksum^65535).to_bytes(2,'little')+checksum.to_bytes(2,'little')
Path(sys.argv[1] if len(sys.argv)>1 else 'GAME.SFC').write_bytes(rom)
