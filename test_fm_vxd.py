"""Run the linked x86 control proc and I/O callback. Only VMM services are mocked."""
import struct
from pathlib import Path
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_INTR
from unicorn.x86_const import *

def word(b,off):
    return struct.unpack_from('<I',b,off)[0]

pe=Path('ferricfm.pe').read_bytes()
opt=word(pe,60)+24
sec=opt+int.from_bytes(pe[opt-4:opt-2],'little')
assert pe[sec:sec+5]==b'.flat'
address=word(pe,opt+28)+word(pe,sec+12)
raw=word(pe,sec+20)
image=pe[raw:raw+word(pe,sec+16)]
control=word(image,24)
le=Path('FERRICFM.VXD').read_bytes()
header=word(le,60)
start=word(le,header+0x80)
assert le[header:header+2]==b'LE' and word(le,header+16)==0x8020
assert le[start+12:start+20]==b'FERRICFM'
assert word(le,start+24)==control-address
def test(conflict=0,rollback_failed=False):
    u=Uc(UC_ARCH_X86,UC_MODE_32)
    u.mem_map(0,0x100000)
    u.mem_write(address,image)
    hooks={}
    ticks=0
    def intr(cpu,no,data):
        assert no==0x20
        ip=u.reg_read(UC_X86_REG_EIP)
        service=word(u.mem_read(ip,4),0)
        port=u.reg_read(UC_X86_REG_EDX)
        cb=u.reg_read(UC_X86_REG_ESI)
        if service==0x50007:
            u.reg_write(UC_X86_REG_EAX,ticks)
            u.reg_write(UC_X86_REG_EIP,ip+4)
            return
        assert port in ports
        if service==0x10096:
            fail=port==conflict
            if not fail: hooks[port]=cb
        else:
            assert service==0x10116 and hooks[port]==cb
            fail=rollback_failed
            if not fail: del hooks[port]
        u.reg_write(UC_X86_REG_EFLAGS,(u.reg_read(UC_X86_REG_EFLAGS)&~1)|int(fail))
        u.reg_write(UC_X86_REG_EIP,ip+4)
    u.hook_add(UC_HOOK_INTR,intr)
    def invoke(ax,vm=1,port=0,out=0):
        for reg,val in [(UC_X86_REG_EAX,ax),(UC_X86_REG_EBX,vm),
                        (UC_X86_REG_EDX,port),(UC_X86_REG_ECX,out),
                        (UC_X86_REG_ESI,0x50000),(UC_X86_REG_ESP,0x80000)]:
            u.reg_write(reg,val)
        u.mem_write(0x80000,struct.pack('<I',0x90000))
        u.emu_start(hooks[port] if port else control,0x90000,count=50000)
        assert u.reg_read(UC_X86_REG_ESP)==0x80004
        assert u.reg_read(UC_X86_REG_EBX)==vm
        return u.reg_read(UC_X86_REG_EAX)
    def ioctl(op,key=7,expected=0):
        u.mem_write(0x50000,struct.pack('<12I',0,1,0,op,0,0,0x51000,296,0x52000,0,key,12))
        assert invoke(0x23)==expected
        if not expected and op in (1,2,3):
            assert word(u.mem_read(0x52000,4),0)==296
            return struct.unpack('<74I',u.mem_read(0x51000,296))
    invoke(0)
    invoke(1)
    if conflict:
        assert ioctl(1)[1]==(0x10000|conflict if rollback_failed else conflict)
        assert bool(hooks)==rollback_failed
        ioctl(2,expected=21)
        return
    assert set(hooks)==set(ports)
    assert invoke(0,2,0x388)==255
    ioctl(2)
    ioctl(2,8,170)
    ioctl(3,8,6)
    assert invoke(0,1,0x388)==255
    for reg,value in [(4,96),(4,128),(2,255),(4,33)]:
        invoke(reg,2,0x388,4)
        invoke(value,2,0x389,4)
    assert invoke(0,2,0x388)==0
    ticks=240
    assert invoke(0x12340000,2,0x228)==0x123400c0
    assert invoke(0,3,0x388)==255
    for port,reg,value in [(0x228,32,33),(0x38a,5,1)]:
        invoke(reg,2,port,4)
        invoke(value,2,port+1,4)
    assert ioctl(3)[8:14]==(2,240,240,0x2021,240,0x10501)
    invoke(0,2,0x389,4)
    invoke(0x0a,2)
    invoke(0x0c,2)
    r=ioctl(3)
    assert not r[3] and r[7:9]==(1,0)
    assert invoke(0,3,0x388)==0
    ioctl(0xffffffff)
    assert not ioctl(1)[2]
ports=(0x388,0x389,0x38a,0x38b,0x228,0x229)
test()
for port in ports: test(port)
test(0x229,True)
print('FerricFM x86 control, clocks, alias, VM isolation, rollback and exit passed')
