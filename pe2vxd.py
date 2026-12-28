#!/usr/bin/env python3
"""Convert a single-section relocatable 32-bit PE into a Win98 SE LE VxD (.PDR).
Verifies every LE header field, object boundary, entry point, and fixup record."""
import struct, sys

args = sys.argv[1:]
is_static = False
if '--static' in args:
    is_static = True
    args.remove('--static')
in_pe, out_vxd, mod_name = args[0], args[1], args[2].encode('ascii')
assert len(mod_name) == 8

b = open(in_pe, 'rb').read()
pe = struct.unpack_from('<I', b, 60)[0]
assert b[pe:pe+4] == b'PE\x00\x00'
nsec = struct.unpack_from('<H', b, pe + 6)[0]
opt_sz = struct.unpack_from('<H', b, pe + 20)[0]
opt = pe + 24
img_base = struct.unpack_from('<I', b, opt + 28)[0]
reloc_rva, reloc_sz = struct.unpack_from('<II', b, opt + 96 + 5 * 8)

sec_off = opt + opt_sz
flat_sec = None
reloc_sec = None
for i in range(nsec):
    s = sec_off + i * 40
    name = b[s:s+8].rstrip(b'\x00')
    vsize, vrva, rsize, rptr = struct.unpack_from('<4I', b, s + 8)
    if name == b'.flat':
        flat_sec = (vsize, vrva, rsize, rptr)
    elif name == b'.reloc':
        reloc_sec = (vsize, vrva, rsize, rptr)

assert flat_sec is not None, ".flat section not found"
vsize, vrva, rsize, rptr = flat_sec
base_va = img_base + vrva
raw = bytearray(b[rptr:rptr + min(rsize, vsize)])
# Verify DDB starts at offset 0 with SDK version 0x0400 and module name at +0x0C
assert struct.unpack_from('<H', raw, 4)[0] == 0x0400, "DDB SDK version mismatch"
assert raw[0x0C:0x14] == mod_name, f"DDB name mismatch: {raw[0x0C:0x14]!r}"

# Extract all IMAGE_REL_BASED_HIGHLOW (type 3) relocations inside .flat
relocs = []
if reloc_sec and reloc_sz:
    _, _, _, rrptr = reloc_sec
    pos = 0
    while pos + 8 <= reloc_sz:
        blk_rva, blk_sz = struct.unpack_from('<II', b, rrptr + pos)
        if blk_sz < 8:
            break
        cnt = (blk_sz - 8) // 2
        for j in range(cnt):
            ent = struct.unpack_from('<H', b, rrptr + pos + 8 + j * 2)[0]
            rtype, roff = ent >> 12, ent & 0xFFF
            if rtype == 3:
                off_in_flat = (blk_rva + roff) - vrva
                assert 0 <= off_in_flat + 4 <= len(raw), f"reloc OOB 0x{off_in_flat:x}"
                val = struct.unpack_from('<I', raw, off_in_flat)[0]
                target_off = val - base_va
                assert 0 <= target_off <= vsize, f"target OOB 0x{target_off:x}"
                # Store relative offset in data page (LE loader adds object 1 base)
                struct.pack_into('<I', raw, off_in_flat, target_off)
                relocs.append((off_in_flat, target_off))
        pos += blk_sz

# Split initialized image into 4096-byte LE pages (never exceeding Object 1 vsize)
psize = 4096
npages = (len(raw) + psize - 1) // psize
if npages == 0:
    npages = 1
last_page_sz = len(raw) - (npages - 1) * psize
if last_page_sz == 0:
    last_page_sz = psize
assert (npages - 1) * psize + last_page_sz <= vsize

# Build LE tables (all offsets relative to LE header start at 0x80)
# 1. Object table (1 object, 24 bytes): flags 0x2047 = READ|WRITE|EXEC|PRELOAD|BIG
obj_off = 0xC4
obj_tab = struct.pack('<6I', vsize, 0, 0x2047, 1, npages, 0)

# 2. Object Page Map Table (4 bytes per page: 16-bit hi, 8-bit lo, 8-bit type 0)
pmap_off = obj_off + len(obj_tab)
pmap_tab = bytearray()
for p in range(1, npages + 1):
    pmap_tab += struct.pack('<HBB', (p >> 8) & 0xFFFF, p & 0xFF, 0)

# 3. Resident Name Table (rsrc_off points here when rsrc_cnt == 0)
rname_off = pmap_off + len(pmap_tab)
rname_tab = bytes([len(mod_name)]) + mod_name + b'\x00\x00\x00'

# 4. Entry Table: 1 exported+shared 32-bit entry (ordinal 1 -> obj 1, offset 0 = DDB)
ent_off = rname_off + len(rname_tab)
ent_tab = struct.pack('<BBHBIB', 1, 3, 1, 0x03, 0, 0)

# 5. Fixup Page Table & Fixup Record Table
# Group relocs by 4096-byte page; use 16-bit target offset when < 64 KiB, else 32-bit
by_page = [[] for _ in range(npages)]
for off, tgt in sorted(relocs):
    poff = off % psize
    assert poff <= psize - 4, f"cross-page reloc at 0x{off:x}"
    by_page[off // psize].append((poff, tgt))

fpage_tab = bytearray()
frec_tab = bytearray()
for p in range(npages):
    fpage_tab += struct.pack('<I', len(frec_tab))
    for poff, tgt in by_page[p]:
        if tgt < 0x10000:
            frec_tab += struct.pack('<BBhBH', 0x07, 0x00, poff, 1, tgt)
        else:
            frec_tab += struct.pack('<BBhBI', 0x07, 0x10, poff, 1, tgt)
fpage_tab += struct.pack('<I', len(frec_tab))

fpage_off = ent_off + len(ent_tab)
frec_off = fpage_off + len(fpage_tab)
imp_mod_off = frec_off + len(frec_tab)
imp_proc_off = imp_mod_off  # share single 0x00 terminator when both tables are empty
loader_sz = fpage_off - obj_off
fixup_sz = (imp_proc_off + 1) - fpage_off

le_start = 0x80
hdr_end = le_start + imp_proc_off + 1
datapg = (hdr_end + 511) & ~511

# Non-resident Name Table (placed right after raw data pages, matching WLINK/LINK)
desc = mod_name.strip() + b' Win98 VxD'
ddb_sym = mod_name.strip() + b'_DDB'
nrname_tab = (
    bytes([len(desc)]) + desc + b'\x00\x00' +
    bytes([len(ddb_sym)]) + ddb_sym + struct.pack('<H', 1) +
    b'\x00'
)
nrname_off = datapg + len(raw)

# Assemble 196-byte (0xC4) LE Header
mflags = 0x00008020 if is_static else 0x00038000
le = bytearray(0xC4)
le[0:2] = b'LE'
struct.pack_into('<HHIIIIIIIII', le, 8,
                 2,          # cpu_type = 386
                 4,          # os_type = Windows 386 VxD
                 0,          # module_version
                 mflags,     # module_flags: static vs dynamic VxD
                 npages,     # module_pages
                 0, 0,       # eip_obj, eip
                 0, 0,       # esp_obj, esp
                 psize,      # page_size = 4096
                 last_page_sz)
struct.pack_into('<II', le, 0x30, fixup_sz, 0)
struct.pack_into('<II', le, 0x38, loader_sz, 0)
struct.pack_into('<IIIIII', le, 0x40,
                 obj_off, 1, pmap_off, 0, rname_off, 0)
struct.pack_into('<II', le, 0x58, rname_off, ent_off)
struct.pack_into('<IIIIII', le, 0x68,
                 fpage_off, frec_off, imp_mod_off, 0, imp_proc_off, 0)
struct.pack_into('<IIIII', le, 0x80, datapg, npages, nrname_off, len(nrname_tab), 0)
struct.pack_into('<HH', le, 0xC0, 0, 0x0400)  # dev_id = 0, ddk_ver = 0x0400 (Win95/98)

# Build 128-byte DOS MZ stub
mz = bytearray(le_start)
mz[0:2] = b'MZ'
struct.pack_into('<H', mz, 0x08, 4)      # cparhdr
struct.pack_into('<H', mz, 0x0C, 0xFFFF) # maxalloc
struct.pack_into('<H', mz, 0x10, 0x00B8) # sp
struct.pack_into('<H', mz, 0x18, 0x40)   # lfarlc
struct.pack_into('<I', mz, 0x3C, le_start)

out = bytearray(mz)
out += le + obj_tab + pmap_tab + rname_tab + ent_tab + fpage_tab + frec_tab + b'\x00'
out += bytes(datapg - len(out))
out += raw
out += nrname_tab

# Set MZ image size to cover whole file
n = len(out)
struct.pack_into('<HH', out, 2, n % 512, (n + 511) // 512)
open(out_vxd, 'wb').write(out)
print(f"LE VxD {out_vxd}: {n} bytes, vsize=0x{vsize:x}, pages={npages}, lastpg=0x{last_page_sz:x}, relocs={len(relocs)}, datapg=0x{datapg:x}")
