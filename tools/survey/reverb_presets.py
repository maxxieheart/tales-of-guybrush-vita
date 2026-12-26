"""SoundReverbPreset::msPresets of the iPad build: the 27 FMOD reverb presets a static initialiser
(0x3a34c, too large for Ghidra's decompiler) writes into a zero-filled table (0x5f7694, 27 x 0x80
bytes). Follows the initialiser's instructions with a tiny register / stack-slot / VFP tracker and
records every store into the table; prints the rows of src/engine/sound/reverb.cpp.
  python -I tools/survey/reverb_presets.py        (from the project folder: exe/ios-ch1-1.1)
"""
import os,sys,struct; sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..', 'formats'))
from macho import MachO
m=MachO('exe/ios-ch1-1.1/MonkeyIsland101')
BASE=0x5f7694; SIZE=0xd80
def rot(imm): r=(imm>>8)&0xf; v=imm&0xff; s=2*r; return ((v>>s)|(v<<(32-s)))&0xffffffff if s else v
R={}; S={}; F={}; table={}; unknown=0
def getr(n,pc): return pc+8 if n==15 else R.get(n)
def store(addr,val):
    if addr is not None and BASE<=addr<BASE+SIZE and val is not None: table[addr-BASE]=val
for pc in range(0x3a34c,0x3a34c+0x73fc,4):
    w=m.u32(pc)
    if w>>28!=0xe: continue
    rd=(w>>12)&0xf; rn=(w>>16)&0xf; rm=w&0xf
    # single data transfer, immediate offset
    if (w&0x0c000000)==0x04000000 and not (w&(1<<25)):
        L=w&(1<<20); B=w&(1<<22); P=w&(1<<24); U=w&(1<<23); W=w&(1<<21); imm=w&0xfff
        base=getr(rn,pc); off=imm if U else -imm
        addr=None if base is None else (base+off if P else base)&0xffffffff
        if L:
            if rn==15: R[rd]=m.u32(addr) if not B else None
            elif rn==13: R[rd]=S.get(off)
            else: R.pop(rd,None)
        else:
            if rn==13: S[off]=R.get(rd)
            else: store(addr, R.get(rd))
        if (W or not P) and rn not in (13,15) and base is not None: R[rn]=(base+off)&0xffffffff
        continue
    if (w&0x0fe00000)==0x03a00000: R[rd]=rot(w&0xfff); continue
    if (w&0x0fe00000)==0x03e00000: R[rd]=(~rot(w&0xfff))&0xffffffff; continue
    if (w&0x0ff00000)==0x03000000: R[rd]=((w>>4)&0xf000)|(w&0xfff); continue
    if (w&0x0ff00000)==0x03400000:
        if rd in R and R[rd] is not None: R[rd]=(R[rd]&0xffff)|((((w>>4)&0xf000)|(w&0xfff))<<16)
        continue
    if (w&0x0fe00010)==0x00800000:   # add rd,rn,rm (lsl #imm)
        sh=(w>>7)&0x1f; a=getr(rn,pc); b=getr(rm,pc)
        R[rd]=None if a is None or b is None or (w>>5)&3 else (a+(b<<sh))&0xffffffff; continue
    if (w&0x0fe00000)==0x02800000:
        a=getr(rn,pc); R[rd]=None if a is None else (a+rot(w&0xfff))&0xffffffff; continue
    if (w&0x0fe00000)==0x02400000:
        a=getr(rn,pc); R[rd]=None if a is None else (a-rot(w&0xfff))&0xffffffff; continue
    if (w&0x0fe00ff0)==0x01a00000: R[rd]=getr(rm,pc); continue
    # VFP: vmov sN, rT  (ee0x xa10)
    if (w&0x0ff00f7f)==0x0e000a10:
        sn=((w>>16)&0xf)*2+((w>>7)&1); F[sn]=R.get(rd); continue
    # vldr sD,[rn,#imm]  / vstr sD,[rn,#imm]   (0d1x0a00 / 0d0x0a00, single precision)
    if (w&0x0f200f00)==0x0d000a00:
        sd=((w>>12)&0xf)*2+((w>>22)&1); imm=(w&0xff)*4; U=w&(1<<23); base=getr(rn,pc)
        addr=None if base is None else (base+(imm if U else -imm))&0xffffffff
        if w&(1<<20): F[sd]=m.u32(addr) if rn==15 else (S.get(imm if U else -imm) if rn==13 else None)
        else: store(addr,F.get(sd))
        continue
    if (w&0x0fb00f50)==0x0eb00a40 or (w&0x0fbf0fd0)==0x0eb00a40: continue
    if (w&0x0e000000)==0x0a000000: continue
    if (w&0x0e000000)==0x08000000: continue   # ldm/stm: ignore
    if ((w>>26)&3)==0 and (w&0x01900000)!=0x01000000: R.pop(rd,None)

def f(v): return struct.unpack('<f',struct.pack('<I',v&0xffffffff))[0]
def i(v): return v-(1<<32) if v>=0x80000000 else v
NAMES=['OFF','GENERIC','PADDEDCELL','ROOM','BATHROOM','LIVINGROOM','STONEROOM','AUDITORIUM','CONCERTHALL','CAVE','ARENA','HANGAR','CARPETTEDHALLWAY','HALLWAY','STONECORRIDOR','ALLEY','FOREST','CITY','MOUNTAINS','QUARRY','PLAIN','PARKINGLOT','SEWERPIPE','UNDERWATER','DRUGGED','DIZZY','PSYCHOTIC']
lines=[]
for e in range(27):
    v=[table.get(e*0x80+4+k*4,0) for k in range(31)]
    # 0 Instance 1 Env 2 EnvSize 3 EnvDiff 4 Room 5 RoomHF 6 RoomLF 7 Decay 8 DecayHF 9 DecayLF 10 Refl 11 ReflDelay 12-14 pan 15 Reverb 16 RevDelay 17-19 pan 20 Echo 21 EchoDepth 22 Mod 23 ModDepth 24 Air 25 HFRef 26 LFRef 27 Rolloff 28 Diff 29 Dens 30 Flags
    lines.append('    {%5d, %6d, %5.2ff, %5.2ff, %6d, %7.3ff, %6d, %6.3ff, %6.2ff, %6.2ff, %7.1ff},   // %2d %s' % (
        i(v[4]), i(v[5]), f(v[7]), f(v[8]), i(v[10]), f(v[11]), i(v[15]), f(v[16]), f(v[28]), f(v[29]), f(v[25]), e, NAMES[e]))
print(chr(10).join(lines))
