#!/usr/bin/env bash
# Run after build.sh. Run with "dll" in extracted OPLSRC.zip to rebuild just the DLL.
set -euo pipefail
cc=i686-w64-mingw32-gcc
flags="-march=pentium -Os -Wall -Wextra -Wno-unused-function -fno-builtin
 -fno-stack-protector -fno-asynchronous-unwind-tables -fno-unwind-tables
 -fno-tree-loop-distribute-patterns -nostdlib -Ifmdep -s
 -Wl,--major-os-version,4,--minor-os-version,0,--major-subsystem-version,4,--minor-subsystem-version,0,--disable-dynamicbase,--disable-nxcompat"
if [[ $@ != dll ]]; then
  rev=9518b9b4be2399d0573fe787c25f65f35ff16d13
  tmp=$(mktemp -d)
  trap 'rm -rf "$tmp"' EXIT
  git init -q "$tmp"
  git -C "$tmp" fetch --depth=1 https://github.com/sdz-mods/VOPL3.git "$rev"
  test "$(git -C "$tmp" rev-parse FETCH_HEAD)" = "$rev"
  mkdir -p fmdep
  for file in LICENSE opl3.c opl3.h wf_rom.h; do
    git -C "$tmp" show "$rev:nuked-opl3-fast/$file" > "fmdep/$file"
  done
fi
$cc $flags -shared -Wl,--entry,_DllMain@12,--out-implib,libopl.a,--subsystem,windows \
   fmdep/opl3.c fmshim.c fm.def -lgcc -o OPLFAST.DLL
if [[ $@ == dll ]]; then exit 0; fi
$cc $flags -DFERRIC_FM -Wl,--entry,_start@0,--subsystem,windows fam.c fam_res.o libopl.a \
  -lshell32 -ladvapi32 -lwinmm -lgdi32 -luser32 -lkernel32 -lgcc -o FAMFM.EXE
$cc $flags -Wl,--entry,_start@0,--subsystem,console fmbench.c libopl.a -luser32 -lkernel32 -lgcc -o FMBENCH.EXE
nasm -f bin fmnote.asm -o FMNOTE.COM
$cc $flags -c fm_entry.S -o fm_entry.o
$cc $flags -c fmvxd.c -o fmvxd.o
i686-w64-mingw32-ld -T ferricwt.ld --image-base 0x10000 --dynamicbase --nxcompat \
  -e _fm_control fm_entry.o fmvxd.o -o ferricfm.pe
python3 pe2vxd.py --static ferricfm.pe FERRICFM.VXD FERRICFM
gcc -O2 -Ifmdep fmbench.c fmdep/opl3.c -o fmbench
./fmbench
gcc -O2 -Ifmdep -fsanitize=address fm_integration.c fmdep/opl3.c -o fm_integration
./fm_integration
gcc -O2 -fsanitize=address,undefined fm_test.c -o fm_test
./fm_test
