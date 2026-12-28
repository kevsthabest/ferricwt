"""Execute the assembled DOS client against the C UART and a scripted DSP."""
import ctypes
from pathlib import Path
from unicorn import Uc, UC_ARCH_X86, UC_MODE_16, UC_HOOK_INTR, UC_HOOK_INSN
from unicorn.x86_const import *
lib=ctypes.CDLL('./vmtest.so')
def run(arg,case='normal',binary='VMDOS.COM',capture=None):
    trace=[]
    output=bytearray()
    lib.init()
    cpu=Uc(UC_ARCH_X86,UC_MODE_16)
    cpu.mem_map(0,0x100000)
    cpu.mem_write(0x10100,Path(binary).read_bytes())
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
        elif n==0x21 and ax>>8 in (2,9):
            assert not writes or case!='opl' or writes[-1]==(0x389,0x80)
            dx=u.reg_read(UC_X86_REG_DX)
            if ax>>8==2: output.append(dx&255)
            else: output.extend(u.mem_read(0x10000+dx,128).split(b'
        elif n==0x21 and ax>>8==0x4c:
            result.append(ax&255)
            u.emu_stop()
        else: raise AssertionError((n,ax))
    def inp(u,p,size,_):
        assert size==1
        reads.append(p)
        trace.append(('in',p))
        if 0x388<=p<=0x38b:
            if case=='ff': return 255
            if case=='flat': return 0
            if case=='partial': return 0x40 if len(writes)==8 else 0
            if case=='stale': return 0xc0
            assert case=='opl'
            return 0xc6 if len(writes)==8 else 6
        if case=='absent': return 255
        if p in (0x330,0x331): return lib.read_port(p)
        if p==0x22a: return dsp.pop(0)
        return {0x226:0,0x22e:128 if dsp else 0,0x22c:0}[p]
    def out(u,p,size,v,_):
        assert size==1
        writes.append((p,v))
        trace.append(('out',p,v))
        if p in (0x330,0x331): lib.write_port(p,v)
        elif (p,v)==(0x226,0): dsp.append(170)
        elif (p,v)==(0x22c,225): dsp.extend([4,5])
    cpu.hook_add(UC_HOOK_INTR,interrupt)
    cpu.hook_add(UC_HOOK_INSN,inp,None,1,0,UC_X86_INS_IN)
    cpu.hook_add(UC_HOOK_INSN,out,None,1,0,UC_X86_INS_OUT)
    cpu.emu_start(0x10100,0x1ffff,count=400000)
    assert len(result)==1
    if capture is not None: capture.extend([trace,output.decode('ascii')])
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
,1)[0])
            put(UC_X86_REG_AL,36)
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

sweep=[('in',p) for p in range(0x388,0x38c)]
expected=sweep.copy()
for i,(reg,val) in enumerate([(4,96),(4,128),(2,255),(4,33),(4,96),(4,128)]):
    expected += [('out',0x388,reg)]+[('in',0x388)]*6
    expected += [('out',0x389,val)]+[('in',0x388)]*35
    if i in (1,3): expected.append(('in',0x388))
for binary in ('VMDOS.COM','FMTEST.COM'):
    for bad in (' /FMX',' /FM /SB',' /F M',' /MPU /FM'):
        assert run(bad,'opl',binary)==(1,[],[])
    for block in ('dos','nodpmi'):
        assert run(' /FM',block,binary)==(1,[],[])
        assert run('',block,binary)==(1,[],[])
    for case,pair,code in [('opl','00/C0',0),('ff','E0/E0',2),('flat','00/00',2),
                           ('partial','00/40',2),('stale','C0/C0',2)]:
        report=[]
        assert run(' /fM \t',case,binary,report)[0]==code
        assert report[0]==expected
        assert 'masked E0h: '+pair in report[1], report[1]
        if case=='opl': assert 'raw: 06/C6' in report[1]
for arg in ('',' \t '):
    report=[]
    assert run(arg,'ff','FMTEST.COM',report)==(0,[],list(range(0x388,0x38c)))
    assert report[0]==sweep and 'FF FF FF FF' in report[1]
for bad in (' /SB',' /MPU'):
    assert run(bad,'opl','FMTEST.COM')==(1,[],[])
print('FM read sweep, timer I/O sequence, cleanup, signatures and refusal checks passed')
