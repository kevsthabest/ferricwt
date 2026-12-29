"""Load actual NE segments, relocate and exercise Pascal ABI with stub Windows APIs."""
import struct
from unicorn import Uc, UC_ARCH_X86, UC_MODE_16
from unicorn.x86_const import *
b=open('FERRICWT.DRV','rb').read()
def word(i): return struct.unpack_from('<H',b,i)[0]
ne=word(60)
assert b[ne:ne+2]==b'NE'
u=Uc(UC_ARCH_X86,UC_MODE_16)
u.mem_map(0,0x100000)
for i in range(2):
    p=ne+word(ne+34)+8*i
    off=word(p)<<word(ne+50)
    length=word(p+2)
    u.mem_write(0x10000*(i+1),b[off:off+length])
    if i==0: fix=off+length
assert word(ne+word(ne+34)+4)==0x140
assert struct.unpack_from('<HH',b,ne+word(ne+40))==(1,6)
assert word(fix)==8
for i in range(8):
    kind,flags,pos,m,t=struct.unpack_from('<BBHHH',b,fix+2+i*8)
    if flags:
        assert (m,t) in [(1,50),(1,111),(1,110),(2,31)]
        patch=struct.pack('<HH',t*16,0x4000)
    else:
        assert kind==2 and m==2
        patch=struct.pack('<H',0x2000)
    u.mem_write(0x10000+pos,patch)
def stub(n,result,pop,dx=None):
    u.ctl_remove_cache(0x40000+n*16,0x40000+n*16+16)
    code=b'\xb8'+struct.pack('<H',result)
    if dx is not None: code+=b'\xba'+struct.pack('<H',dx)
    code+=b'\xca'+struct.pack('<H',pop)
    u.mem_write(0x40000+n*16,code)
stub(50,73,8)
stub(111,1,10,0)
stub(110,1,10)
stub(31,1,22)
u.reg_write(UC_X86_REG_SS,0x3000)
u.reg_write(UC_X86_REG_CS,0x1000)
u.reg_write(UC_X86_REG_DS,0x5000)
entry=word(ne+word(ne+4)+9)
from unicorn import UC_HOOK_CODE
packets=[]
callbacks=[]
def observe(cpu,addr,size,user):
    sp=0x30000+cpu.reg_read(UC_X86_REG_SP)+4
    if addr in (0x40000+111*16,0x40000+110*16):
        msg=struct.unpack('<H',cpu.mem_read(sp+6,2))[0]
        assert (addr==0x40000+111*16)==(msg in (0x470,0x47a))
        packets.append(struct.unpack('<IHHH',cpu.mem_read(sp,10)))
    if addr==0x40000+31*16:
        callbacks.append(struct.unpack('<IIIHHHI',cpu.mem_read(sp,22)))
u.hook_add(UC_HOOK_CODE,observe,begin=0x40000,end=0x4ffff)
def call(msg,a=0,c=0,dev=0):
    u.mem_write(0x38000,struct.pack('<HHIIIHH',0xff00,0x1000,c,a,0x50000000 if msg==3 else 1,msg,dev))
    u.reg_write(UC_X86_REG_SP,0x8000)
    u.emu_start(0x10000+entry,0x1ff00,count=500)
    assert u.reg_read(UC_X86_REG_SP)==0x8014
    assert u.reg_read(UC_X86_REG_DS)==0x5000
    return u.reg_read(UC_X86_REG_AX)
for off,args,expect in [(3,b'\0'*2,1),(6,struct.pack('<IIHHI',0,0,1,0,0),1)]:
    u.mem_write(0x38000,struct.pack('<HH',0xff00,0x1000)+args)
    u.reg_write(UC_X86_REG_SP,0x8000)
    u.emu_start(0x10000+word(ne+word(ne+4)+off),0x1ff00,count=100)
    assert u.reg_read(UC_X86_REG_SP)==0x8004+len(args)
    assert u.reg_read(UC_X86_REG_AX)==expect
assert call(1)==1
for m in [0x64,0x65,0x66,0x67,0x801]: assert call(m)==0
for m in [0x68,0x800,0x802,0x4000,0xffff]: assert call(m)==8
assert call(2,0x50000010,50)==0
assert u.mem_read(0x50016,8)==b'FerricWT'
assert struct.unpack('<I',u.mem_read(0x50010+46,4))[0]==1
# Volume before open: NULL pointer rejected, bad device ID rejected, fallback & host query & set
assert call(10,0)==11
assert call(10,0x50000080,dev=1)==2
assert call(11,0x80008000,dev=1)==2
stub(50,0,8)
assert call(10,0x50000080)==0 and u.mem_read(0x50080,4)==b'\xff\xff\xff\xff'
assert call(11,0x40004000)==0
assert call(10,0x50000080)==0 and u.mem_read(0x50080,4)==b'\x00\x40\x00\x40'
stub(50,73,8)
stub(111,0,10,0) # legacy FWHOST returns DX:AX = 0 -> keeps cached 0x40004000
assert call(10,0x50000080)==0 and u.mem_read(0x50080,4)==b'\x00\x40\x00\x40'
stub(111,0x8000,10,1) # FAM returns DX=1, AX=0x8000 -> writes 0x80008000
assert call(10,0x50000080)==0 and u.mem_read(0x50080,4)==b'\x00\x80\x00\x80'
stub(111,0,10,1) # FAM muted: DX=1, AX=0 -> writes 0x00000000
assert call(10,0x50000080)==0 and u.mem_read(0x50080,4)==b'\x00\x00\x00\x00'
assert call(11,0xc000c000)==0
stub(111,1,10,0)
assert call(7)==5
stub(50,0,8)
assert call(3)==6
stub(50,73,8)
u.mem_write(0x50100,struct.pack('<HII',12,1234,567))
rc=call(3,0x50000100,0x30000)
assert rc==0, (rc,u.mem_read(0x20010,16))
assert u.mem_read(0x50000,4)==bytes([1,0,0,0])
stub(111,0,10,0)
assert call(3)==4
stub(111,1,10,0)
stub(110,0,10)
assert call(7,123)==1
stub(110,1,10)
assert call(7,0x503c90)==0
assert call(8,0x50000200)==64
u.mem_write(0x50200,struct.pack('<II',0x50000300,6))
u.mem_write(0x50300,bytes.fromhex('f0 7e 7f 09 01 f7'))
u.mem_write(0x50210,b'\x06')
assert call(8,0x50000200)==0
assert u.mem_read(0x50210,1)==b'\x03'
# GS Reset (11B), XG System On (9B), and unrecognized 11B SysEx (completed, no reset)
u.mem_write(0x50200,struct.pack('<II',0x50000300,11))
u.mem_write(0x50300,bytes.fromhex('f0 41 10 42 12 40 00 7f 00 41 f7'))
u.mem_write(0x50210,b'\x06')
assert call(8,0x50000200)==0 and u.mem_read(0x50210,1)==b'\x03'
u.mem_write(0x50200,struct.pack('<II',0x50000300,9))
u.mem_write(0x50300,bytes.fromhex('f0 43 10 4c 00 00 7e 00 f7'))
u.mem_write(0x50210,b'\x06')
assert call(8,0x50000200)==0 and u.mem_read(0x50210,1)==b'\x03'
u.mem_write(0x50200,struct.pack('<II',0x50000300,11))
u.mem_write(0x50300,bytes.fromhex('f0 41 10 42 12 40 00 00 00 00 f7'))
u.mem_write(0x50210,b'\x06')
assert call(8,0x50000200)==0 and u.mem_read(0x50210,1)==b'\x03'
assert call(9)==0 and call(4)==0 and call(7)==5
assert packets==[
    (0,0,0x47a,73),(0,0,0x47a,73),(0,0,0x47a,73),(0xc000c000,0,0x47b,73),
    (0,3,0x470,73),(0,3,0x470,73),(123,1,0x477,73),(0x503c90,1,0x477,73),
    (0,1,0x479,73),(0,1,0x479,73),(0,1,0x479,73),(0,1,0x479,73),(1,4,0x470,73)
],packets
assert callbacks==[(0,p,567,m,12,3,1234) for p,m in [
    (0,0x3c7),(0x50000200,0x3c9),(0x50000200,0x3c9),
    (0x50000200,0x3c9),(0x50000200,0x3c9),(0,0x3c8)
]],callbacks
print('NE adapter smoke passed')
