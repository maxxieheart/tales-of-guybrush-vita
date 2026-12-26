import sys,struct
def lz11(d):
    assert d[0]==0x11
    n=d[1]|d[2]<<8|d[3]<<16; p=4
    if n==0: n=struct.unpack('<I',d[4:8])[0]; p=8
    o=bytearray()
    while len(o)<n:
        f=d[p]; p+=1
        for b in range(8):
            if len(o)>=n: break
            if f&(0x80>>b)==0: o.append(d[p]); p+=1; continue
            a=d[p]; t=a>>4
            if t==0: L=(((a&15)<<4)|(d[p+1]>>4))+0x11; D=((d[p+1]&15)<<8|d[p+2])+1; p+=3
            elif t==1: L=(((a&15)<<12)|(d[p+1]<<4)|(d[p+2]>>4))+0x111; D=((d[p+2]&15)<<8|d[p+3])+1; p+=4
            else: L=t+1; D=((a&15)<<8|d[p+1])+1; p+=2
            for _ in range(L): o.append(o[-D])
    return bytes(o)
open(sys.argv[2],'wb').write(lz11(open(sys.argv[1],'rb').read()))
