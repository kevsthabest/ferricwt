#!/usr/bin/env bash
set -euo pipefail

CFLAGS="-march=pentium -Os -Wall -Wextra -Wno-unused-function \
  -fno-builtin -fno-stack-protector -fno-asynchronous-unwind-tables \
  -fno-unwind-tables -fno-tree-loop-distribute-patterns -nostdlib"

# 1. Build FERRICWT.VXD (static Win98 SE LE VxD)
i686-w64-mingw32-gcc $CFLAGS -c ferricwt_entry.S -o ferricwt_entry.o
i686-w64-mingw32-gcc $CFLAGS -c ferricwt.c -o ferricwt.o
i686-w64-mingw32-ld -T ferricwt.ld --image-base 0x10000 --dynamicbase --nxcompat \
  -e _ferricwt_control ferricwt_entry.o ferricwt.o -o ferricwt.pe
python3 pe2vxd.py --static ferricwt.pe FERRICWT.VXD FERRICWT

# 2. Build ALIPROBE.EXE (Win98 console tool, 0 MSVCRT, OS/Subsys 4.0)
i686-w64-mingw32-gcc $CFLAGS -Wl,--entry,_start@0 -Wl,--subsystem,console \
  -s aliprobe.c -lkernel32 -luser32 -o ALIPROBE.EXE

# 3. Build ALISF2.EXE (Win98 SF2 + MIDI hardware synth player, 0 MSVCRT, OS/Subsys 4.0)
i686-w64-mingw32-gcc $CFLAGS -Wl,--entry,_start@0 -Wl,--subsystem,console \
  -s alisf2.c -lkernel32 -lgcc -o ALISF2.EXE

i686-w64-mingw32-gcc $CFLAGS -Wl,--entry,_start@0 -Wl,--subsystem,windows \
  -s ferricplay.c -lcomctl32 -lshell32 -lgdi32 -luser32 -lkernel32 -lgcc -o FERRICPLAY.EXE

python3 mkdrv.py
i686-w64-mingw32-gcc $CFLAGS -Wl,--entry,_start@0 -Wl,--subsystem,windows -s fwhost.c -luser32 -lkernel32 -lgcc -o FWHOST.EXE
i686-w64-mingw32-gcc $CFLAGS -Wl,--entry,_start@0 -Wl,--subsystem,console -s fwcheck.c -lwinmm -luser32 -lkernel32 -o FWCHECK.EXE

i686-w64-mingw32-gcc $CFLAGS -Wl,--entry,_start@0 -Wl,--subsystem,console -s vmwatch.c -lwinmm -luser32 -lkernel32 -o VMWATCH.EXE
nasm -f bin vmdos.asm -o VMDOS.COM
nasm -DFM_ONLY -f bin vmdos.asm -o FMTEST.COM

# Separate DOS-session MIDI candidate, never linked into FERRICWT.
i686-w64-mingw32-gcc $CFLAGS -c mpu_entry.S -o mpu_entry.o
i686-w64-mingw32-gcc $CFLAGS -c mpuvxd.c -o mpuvxd.o
i686-w64-mingw32-ld -T ferricwt.ld --image-base 0x10000 --dynamicbase --nxcompat \
  -e _mpu_control mpu_entry.o mpuvxd.o -o ferrimpu.pe
python3 pe2vxd.py --static ferrimpu.pe FERRIMPU.VXD FERRIMPU
i686-w64-mingw32-gcc $CFLAGS -Wl,--entry,_start@0 -Wl,--subsystem,console -s fmpu.c -lwinmm -luser32 -lkernel32 -o FMPU.EXE

i686-w64-mingw32-windres fam.rc -O coff -o fam_res.o
i686-w64-mingw32-gcc $CFLAGS -Wl,--entry,_start@0 -Wl,--subsystem,windows \
  -s fam.c fam_res.o -lshell32 -ladvapi32 -lwinmm -lgdi32 -luser32 -lkernel32 -lgcc -o FAM.EXE

# 4. Normalize PE headers of Win32 tools to Win98 OS/Subsys 4.0
python3 - <<'PY'
import struct
for name in ('ALIPROBE.EXE', 'ALISF2.EXE', 'FERRICPLAY.EXE','FWHOST.EXE','FWCHECK.EXE','VMWATCH.EXE','FMPU.EXE','FAM.EXE'):
    b = bytearray(open(name, 'rb').read())
    pe = struct.unpack_from('<I', b, 60)[0]
    opt = pe + 24
    assert b[opt:opt+2] == b'\x0b\x01', name
    struct.pack_into('<HH', b, opt + 40, 4, 0)
    struct.pack_into('<HH', b, opt + 48, 4, 0)
    struct.pack_into('<H', b, opt + 70, 0)
    struct.pack_into('<II', b, opt + 72, 262144, 4096)
    open(name, 'wb').write(b)
PY

