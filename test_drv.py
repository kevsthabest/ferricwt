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
assert word(fix)==4
for i in range(4):
    kind,flags,pos,m,t=struct.unpack_from('<BBHHH',b,fix+2+i*8)
    if flags:
        assert (m,t) in [(1,50),(1,111),(2,31)]
        patch=struct.pack('<HH',t*16,0x4000)
    else:
        assert kind==2 and m==2
        patch=struct.pack('<H',0x2000)
    u.mem_write(0x10000+pos,patch)
def stub(n,result,pop):
    u.mem_write(0x40000+n*16,b'\xb8'+struct.pack('<H',result)+b'\xca'+struct.pack('<H',pop))
stub(50,73,8)
stub(111,1,10)
stub(31,1,22)
u.reg_write(UC_X86_REG_SS,0x3000)
u.reg_write(UC_X86_REG_CS,0x1000)
u.reg_write(UC_X86_REG_DS,0x5000)
entry=word(ne+word(ne+4)+9)
def call(msg,a=0,c=0):
    u.mem_write(0x38000,struct.pack('<HHIIIHH',0xff00,0x1000,c,a,0x50000000,msg,0))
    u.reg_write(UC_X86_REG_SP,0x8000)
    u.emu_start(0x10000+entry,0x1ff00,count=500)
    assert u.reg_read(UC_X86_REG_SP)==0x8014
    assert u.reg_read(UC_X86_REG_DS)==0x5000
    return u.reg_read(UC_X86_REG_AX)
assert call(1)==1
assert call(2,0x50000010,50)==0
assert u.mem_read(0x50016,8)==b'FerricWT'
assert call(7)==5
stub(50,0,8)
assert call(3)==6
stub(50,73,8)
u.mem_write(0x50100,struct.pack('<HII',12,1234,567))
assert call(3,0x50000100,0x30000)==0
assert call(3)==4
assert call(7,0x503c90)==0
assert call(8,0x50000200)==64
u.mem_write(0x50210,b'\x06')
assert call(8,0x50000200)==0
assert u.mem_read(0x50210,1)==b'\x03'
assert call(9)==0 and call(4)==0 and call(7)==5
print('NE adapter smoke passed')
