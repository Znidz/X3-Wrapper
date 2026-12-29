#!/usr/bin/env python3
"""Writes testdisc.bin and .cue: a tiny PlayStation program of our own (a turning colour and a moving triangle).
android/try.sh uses it to check that the emulator inside the app works, since no real game may be there."""
import struct, sys
def asm():                                        # MIPS, by hand
    w=[]; lab={}; fix=[]
    r=dict(zero=0,t0=8,t1=9,t2=10,t3=11,t4=12,t5=13,t6=14,t7=15)
    I=lambda op,rs,rt,im: w.append(op<<26|r[rs]<<21|r[rt]<<16|(im&0xffff))
    def li(x,v): I(15,'zero',x,v>>16); I(13,x,x,v)
    def R(fn,rd,rs,rt): w.append(r[rs]<<21|r[rt]<<16|r[rd]<<11|fn)
    li('t0',0x1f801810)
    for v in (0,0x03000000,0x08000001,0x05000000,0x06C60260,0x07040010,0x04000002): li('t1',v); I(43,'t0','t1',4)
    for v in (0xe1000400,0xe3000000,0xe4000000|239<<10|319,0xe5000000): li('t1',v); I(43,'t0','t1',0)
    li('t2',0); top=len(w)
    I(9,'t2','t2',1)                              # one more frame
    li('t1',0x02200000); I(12,'t2','t3',0xff); R(0x25,'t1','t1','t3'); I(43,'t0','t1',0); I(43,'t0','zero',0); li('t1',240<<16|320); I(43,'t0','t1',0)          # fill the screen
    li('t1',0x2000ffff); I(43,'t0','t1',0); li('t1',40<<16|60); R(0x21,'t1','t1','t3'); I(43,'t0','t1',0); li('t1',200<<16|20); I(43,'t0','t1',0); li('t1',200<<16|280); I(43,'t0','t1',0)
    li('t4',560000//5); d=len(w); I(9,'t4','t4',-1); I(5,'t4','zero',d-len(w)-1); w.append(0)                                                           # wait about a frame
    w.append(2<<26|((0x80010000+top*4)>>2&0x3ffffff)); w.append(0); return struct.pack('<%dI'%len(w),*w)
code=asm(); code+=b'\0'*(-len(code)%2048)
exe=(b'PS-X EXE'+b'\0'*8+struct.pack('<IIII',0x80010000,0,0x80010000,len(code))+b'\0'*16+struct.pack('<II',0x801ffff0,0)).ljust(2048,b'\0')+code
cnf=b'BOOT = cdrom:\\PSX.EXE;1\r\nTCB = 4\r\nEVENT = 10\r\nSTACK = 801FFF00\r\n'
b2=lambda v:struct.pack('<H',v)+struct.pack('>H',v); b4=lambda v:struct.pack('<I',v)+struct.pack('>I',v)
def rec(name,lba,size,d=0): n=name if isinstance(name,bytes) else name.encode(); l=33+len(n); l+=l&1; return (bytes([l,0])+b4(lba)+b4(size)+bytes([99,1,1,0,0,0,0,2 if d else 0,0,0])+b2(1)+bytes([len(n)])+n).ljust(l,b'\0')
root=rec(b'\0',20,2048,1)+rec(b'\1',20,2048,1)+rec('PSX.EXE;1',22,len(exe))+rec('SYSTEM.CNF;1',21,len(cnf))
pvd=(b'\1CD001\1\0'+b'PLAYSTATION'.ljust(32)+b'TEST'.ljust(32)+b'\0'*8+b4(300)+b'\0'*32+b2(1)+b2(1)+b2(2048)+b4(10)+struct.pack('<II',18,0)+struct.pack('>II',19,0)+rec(b'\0',20,2048,1)).ljust(2048,b'\0')
pt=lambda e:b'\1\0'+struct.pack(e+'IH',20,1)+b'\0\0'
sec={16:pvd,17:b'\xffCD001\1',18:pt('<'),19:pt('>'),20:root,21:cnf}
for i in range(0,len(exe),2048): sec[22+i//2048]=exe[i:i+2048]
bcd=lambda v:v//10<<4|v%10; out=bytearray()
for l in range(300):
    a=l+150; out+=b'\0'+b'\xff'*10+b'\0'+bytes([bcd(a//4500),bcd(a//75%60),bcd(a%75),2])+b'\0\0\x08\0'*2+sec.get(l,b'').ljust(2048,b'\0')+b'\0'*280
o=sys.argv[1] if len(sys.argv)>1 else 'testdisc'
open(o+'.bin','wb').write(out); open(o+'.cue','w').write('FILE "%s.bin" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n'%o.split('/')[-1])
