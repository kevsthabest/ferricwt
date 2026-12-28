"""Execute the assembled DOS client against the C UART and a scripted DSP."""
import ctypes
from pathlib import Path
from unicorn import Uc, UC_ARCH_X86, UC_MODE_16, UC_HOOK_INTR, UC_HOOK_INSN
from unicorn.x86_const import *
lib=ctypes.CDLL('./vmtest.so')
def run(arg,case='normal'):
    lib.init()
    cpu=Uc(UC_ARCH_X86,UC_MODE_16)
    cpu.mem_map(0,0x100000)
    cpu.mem_write(0x10100,Path('VMDOS.COM').read_bytes())
    cpu.mem_write(0x10080,bytes([len(arg)])+arg.encode()+b'\r')
    for reg in (UC_X86_REG_DS,UC_X86_REG_CS,UC_X86_REG_SS):
        cpu.reg_write(reg,0x1000)
    cpu.reg_write(UC_X86_REG_SP,0xfffe)
    writes=[]
    reads=[]
    dsp=[]
    result=[]
    ticks=[]
    def interrupt(u,n,_):
        ax=u.reg_read(UC_X86_REG_AX)
        put=u.reg_write
        if n==0x2f and ax==0x1600: put(UC_X86_REG_AX,0 if case=='dos' else 0xa04)
        elif n==0x21 and ax==0x3306: put(UC_X86_REG_BX,0xa07)
        elif n==0x2f and ax==0x1687:
            put(UC_X86_REG_AX,0)
            put(UC_X86_REG_BX,int(case!='nodpmi'))
        elif n==0x1a:
            ticks.append(1)
            put(UC_X86_REG_DX,len(ticks))
        elif n==0x21 and ax>>8 in (2,9): pass
        elif n==0x21 and ax>>8==0x4c:
            result.append(ax&255)
            u.emu_stop()
        else: raise AssertionError((n,ax))
    def inp(u,p,size,_):
        assert size==1
        reads.append(p)
        if case=='absent': return 255
        if p in (0x330,0x331): return lib.read_port(p)
        if p==0x22a: return dsp.pop(0)
        return {0x226:0,0x22e:128 if dsp else 0,0x22c:0}[p]
    def out(u,p,size,v,_):
        assert size==1
        writes.append((p,v))
        if p in (0x330,0x331): lib.write_port(p,v)
        elif (p,v)==(0x226,0): dsp.append(170)
        elif (p,v)==(0x22c,225): dsp.extend([4,5])
    cpu.hook_add(UC_HOOK_INTR,interrupt)
    cpu.hook_add(UC_HOOK_INSN,inp,None,1,0,UC_X86_INS_IN)
    cpu.hook_add(UC_HOOK_INSN,out,None,1,0,UC_X86_INS_OUT)
    cpu.emu_start(0x10100,0x1ffff,count=100000)
    assert len(result)==1
    return result[0],writes,reads
assert run('')==(0,[],[])
assert run(' /MPU','dos')==(1,[],[])
assert run(' /SB','nodpmi')==(1,[],[])
assert run(' \t  ')==(0,[],[])
for bad in (' /SBX',' /MPUX ',' /SB /MPU',' /MPU\tX ',' /S B ',' /MP '):
    assert run(bad)==(1,[],[]),bad
assert run(' /MPU','absent')[:2]==(1,[])
assert run(' /SB','absent')[0]==1
for arg in (' /sb',' /sb ',' /SB ','\t/Sb\t  '):
    assert run(arg)[:2]==(0,[(0x226,1),(0x226,0),(0x22c,225)]),arg
for arg in (' /mpu',' /mpu ',' /MPU ',' \t/MpU  \t'):
    assert run(arg)[0]==0,arg
    assert [lib.take() for _ in range(4)]==[0x1000000,0x403c90,0x3c80,0],arg
print('VMDOS instruction tests and C UART integration passed')
