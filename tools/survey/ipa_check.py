import zipfile,sys,struct,plistlib,os,subprocess
ipa,outdir=sys.argv[1],sys.argv[2]; os.makedirs(outdir,exist_ok=True)
z=zipfile.ZipFile(ipa)
app=[n for n in z.namelist() if n.startswith('Payload/') and n.endswith('.app/Info.plist') and n.count('/')==2][0]
base=app[:-len('Info.plist')]
pl=plistlib.loads(z.read(app)); exe=pl['CFBundleExecutable']
print({k:pl.get(k) for k in ['CFBundleIdentifier','CFBundleVersion','MinimumOSVersion','UIDeviceFamily']},'exe',exe)
d=z.read(base+exe); open(os.path.join(outdir,exe),'wb').write(d); open(os.path.join(outdir,'Info.plist'),'wb').write(z.read(app))
def macho(off,tag):
    mg,cpu,sub,ft,nc,sc,fl=struct.unpack('<7I',d[off:off+28]); p=off+28+(4 if mg==0xfeedfacf else 0)
    so=ns=stro=0;crypt=None
    for _ in range(nc):
        c,s=struct.unpack('<II',d[p:p+8])
        if c==2: so,ns,stro,strs=struct.unpack('<4I',d[p+8:p+24])
        if c in(0x21,0x2c): crypt=struct.unpack('<3I',d[p+8:p+20])
        p+=s
    print(tag,'cpu',cpu,sub,'nsyms',ns,'crypt',crypt)
    defined=stabs=srcs=0
    for i in range(ns):
        sx,ty,sect,desc,val=struct.unpack('<IBBhI',d[off+so+12*i:off+so+12*i+12])
        if ty&0xe0: stabs+=1; srcs+= ty==0x64
        elif (ty&0x0e)==0x0e: defined+=1
    print('  defined',defined,'debug entries',stabs,'source entries',srcs)
m=struct.unpack('<I',d[:4])[0]
if m==0xbebafeca:
    for i in range(struct.unpack('>I',d[4:8])[0]):
        cpu,sub,o,s,a=struct.unpack('>5I',d[8+20*i:28+20*i]); macho(o,'arch%d'%i)
else: macho(0,'thin')
s=subprocess.run(['strings','-n6',os.path.join(outdir,exe)],capture_output=True,text=True).stdout
print([l for l in s.splitlines() if l.startswith('Lua 5')][:1])
big=sorted(z.infolist(),key=lambda i:-i.file_size)[:4]
for i in big: print(' ',i.file_size,i.filename)
tt=[i for i in z.namelist() if i.endswith('.ttarch')]
with z.open(tt[0]) as f: print('ttarch ver',struct.unpack('<I',f.read(4))[0])
