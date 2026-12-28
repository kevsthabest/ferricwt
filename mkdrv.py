"""Link the small Win16 MIDI adapter as a fixed single-data NE DLL."""
import struct, subprocess
def pack(fmt,*args): return struct.pack('<'+fmt,*args)
def string(s): return bytes([len(s)])+s.encode('ascii')
def align(b): return b+bytes(-len(b)%16)
subprocess.run(['as','--32','midi16.s','-o','midi16.o'],check=True)
subprocess.run(['ld','-m','elf_i386','-Ttext=0','-e','init','--oformat=binary','midi16.o','-o','midi16.bin'],check=True)
code=open('midi16.bin','rb').read()
sym={n:int(a,16) for a,t,n in (x.split() for x in subprocess.check_output(['nm','midi16.o'],text=True).splitlines())}
exports=['wep','driverproc','modmessage']
entries=bytes([3,1])+b''.join(pack('BH',1,sym[k]) for k in exports)+b'\0\0'
names=b''.join(string(k.upper())+pack('H',i) for i,k in enumerate(['FERRICWT']+exports))+b'\0'
imports=b'\0'+string('USER')+string('MMSYSTEM')
relocs=[('dsfix',0,2),('findfix',1,50),('postfix',1,110),('openfix',1,111),
        ('sendfix',1,111),('volgetfix',1,111),('volsetfix',1,110),('callbackfix',2,31)]
fix=pack('H',len(relocs))
for label,mod,target in relocs:
    off=sym[label]
    assert code[off:off+2]==b'\xff\xff'
    fix+=pack('BBHHH',3 if mod else 2,int(bool(mod)),off,mod or target,target if mod else 0)
mz=bytearray(64)
struct.pack_into('<2sHHHH',mz,0,b'MZ',64,1,0,4)
mz[24]=64
mz[60]=64
hdr=bytearray(64)
rnt=80+4
modtab=rnt+len(names)
ent=modtab+4+len(imports)
struct.pack_into('<2sBBHH',hdr,0,b'NE',5,1,ent,len(entries))
struct.pack_into('<HHHHHH',hdr,12,0x8001,2,0,0,sym['init'],1)
struct.pack_into('<9H',hdr,28,2,2,0,64,80,rnt,modtab,modtab+4,0)
hdr[50]=4
hdr[54]=2
hdr[62:64]=pack('H',0x030a)
tail=bytes(4)+names+pack('HH',1,6)+imports+entries
start=len(align(mz+hdr+bytes(16)+tail))
body=align(code+fix)
data=bytes(32)+pack('I',0xffffffff)
segments=pack('8H',start//16,len(code),0x140,len(code),(start+len(body))//16,len(data),0x61,len(data))
image=align(mz+hdr+segments+tail)+body+data
assert image[64+ent:64+ent+len(entries)]==entries
assert image[start:start+len(code)]==code and len(code)<65536
open('FERRICWT.DRV','wb').write(image)
