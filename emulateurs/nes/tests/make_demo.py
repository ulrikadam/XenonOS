"""Generate an original NROM test: checkerboard and controller-driven sprite."""
from pathlib import Path
import sys
p=bytearray(); labels={}; patches=[]
def emit(*a): p.extend(a)
def label(s): labels[s]=0x8000+len(p)
def branch(op,s):
    emit(op,0); patches.append((len(p)-1,s,False))
def jump(s):
    emit(0x4c,0,0); patches.append((len(p)-2,s,True))
def write(addr,v): emit(0xa9,v,0x8d,addr&255,addr>>8)
def addr(a): write(0x2006,a>>8);write(0x2006,a&255)
emit(0x78,0xd8,0xa2,0xff,0x9a)
write(0x2000,0);write(0x2001,0)
addr(0x3f00)
for v in [0x0f,0x01,0x21,0x30]*4+[0x0f,0x16,0x27,0x30]*4:write(0x2007,v)
addr(0x2000);emit(0xa2,0)
label('tiles')
for _ in range(4):write(0x2007,1)
emit(0xe8);branch(0xd0,'tiles')
addr(0x23c0)
emit(0xa2,64)
label('attr');write(0x2007,0);emit(0xca);branch(0xd0,'attr')
write(0x2005,0);write(0x2005,0)
write(0x0000,120);write(0x0001,100)
write(0x2001,0x1e)
label('wait');emit(0x2c,2,0x20);branch(0x10,'wait')
write(0x4016,1);write(0x4016,0)
for _ in range(4):emit(0xad,0x16,0x40)
for key,op,zp in [('up',0xc6,1),('down',0xe6,1),('left',0xc6,0),('right',0xe6,0)]:
    emit(0xad,0x16,0x40,0x29,1);branch(0xf0,key);emit(op,zp);label(key)
write(0x2003,0);emit(0xa5,1,0x8d,4,0x20);write(0x2004,2);write(0x2004,0);emit(0xa5,0,0x8d,4,0x20)
jump('wait')
for i,s,absolute in patches:
    target=labels[s]
    if absolute:p[i:i+2]=target.to_bytes(2,'little')
    else:
        d=target-(0x8000+i+1);assert -128<=d<128;p[i]=d&255
prg=bytearray(16384);prg[:len(p)]=p;prg[-6:]=bytes([0,128])*3
chr=bytearray(8192);chr[16:24]=bytes([0x55,0xaa])*4;chr[32:40]=bytes([0x3c,0x7e,0xff,0xff,0xff,0xff,0x7e,0x3c]);chr[40:48]=bytes([0,0x3c,0x7e,0x7e,0x7e,0x7e,0x3c,0])
Path(sys.argv[1] if len(sys.argv)>1 else 'GAME.NES').write_bytes(b'NES\x1a'+bytes([1,1])+bytes(10)+prg+chr)
