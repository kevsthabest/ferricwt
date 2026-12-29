/* ferricwt.c - FERRICWT.VXD 0.2.0 (Ask 2 Milestone 1B).
 * Static Win98 SE LE VxD for ALi M5451 (PCI 10B9:5451) hardware wavetable:
 *   - Read-only PCI + M5451 register probe (IOCTL_FERRICWT_PROBE)
 *   - Physically contiguous <1 GiB DMA slab allocator via VMM _PageAllocate
 *   - Hardware voice control strictly isolated to channels 1..30
 *     (0=stock playback, 31=stock capture excluded in ring 0)
 *     (Phase 1A hardware probe proved stock ALi51WDM.sys only uses channel 0)
 *   - Atomic GC_CIR low-byte save/restore under cli/sti so stock Wave/Mixer
 *     state is never disturbed. */
#include "ferricwt_proto.h"

extern u32 __cdecl vx_page_allocate(u32 nPages, u32 pType, u32 hVM,
                                    u32 alignMask, u32 minPhys, u32 maxPhys,
                                    u32 *physAddr, u32 flags);
extern u32 __cdecl vx_page_free(u32 hMem, u32 flags);
extern u32 __cdecl irq_save(void);
extern void __cdecl irq_restore(u32 flags);
extern u8 __cdecl io_in8(u32 port);
extern void __cdecl io_out8(u32 port, u32 val);
extern void __cdecl io_out16(u32 port, u32 val);
extern u32 __cdecl io_in32(u32 port);
extern void __cdecl io_out32(u32 port, u32 val);
extern u32 __cdecl pci_cfg_read32(u32 addr);

/* VMM _PageAllocate constants (Win98 DDK VMM.H) */
#define PG_SYS          1u
#define PAGEZEROINIT    0x00000001u
#define PAGEUSEALIGN    0x00000002u
#define PAGECONTIG      0x00000004u
#define PAGEFIXED       0x00000008u

/* ALi M5451 register offsets */
#define ALI_START       0x80u
#define ALI_STOP        0x84u
#define ALI_AINT        0x98u
#define ALI_GC_CIR      0xA0u
#define ALI_AINTEN      0xA4u
#define ALI_VOLUME      0xA8u
#define ALI_MISCINT     0xB0u
#define ALI_STIMER      0xC8u
#define ALI_CSO_ALPHA   0xE0u
#define ALI_LBA         0xE4u
#define ALI_ESO_DELTA   0xE8u
#define ALI_GVSEL_CTRL  0xF0u
#define ALI_EBUF1       0xF4u
#define ALI_EBUF2       0xF8u

#pragma pack(push, 1)
struct dioc_params {
  u32 internal1;
  u32 vmHandle;
  u32 internal2;
  u32 ioctlCode;
  u32 inBuf;
  u32 inLen;
  u32 outBuf;
  u32 outLen;
  u32 bytesRetPtr;
  u32 overlapped;
};
#pragma pack(pop)

typedef struct {
  u32 linAddr;
  u32 physAddr;
  u32 sizeBytes;
} DmaSlab;

static u32 g_found;
static u32 g_bus, g_dev, g_func;
static u32 g_rev, g_pciCmd, g_bar0, g_irq;

static DmaSlab g_slabs[FERRICWT_MAX_SLABS];
static u32 g_slabCount;
static u32 g_totalBytes;

static u32 pci_addr(u32 bus, u32 dev, u32 fn, u32 reg) {
  return 0x80000000u | ((bus & 0xFFu) << 16) | ((dev & 0x1Fu) << 11) |
         ((fn & 0x07u) << 8) | (reg & 0xFCu);
}

static u32 refresh_bar0(void) {
  if (!g_found)
    return 0;
  u32 cmd = pci_cfg_read32(pci_addr(g_bus, g_dev, g_func, 0x04));
  u32 bar0 = pci_cfg_read32(pci_addr(g_bus, g_dev, g_func, 0x10));
  g_pciCmd = cmd & 0xFFFFu;
  if (bar0 & 1u)
    g_bar0 = bar0 & 0xFFFCu;
  return g_bar0;
}

static void stop_upper_voices(void) {
  if (g_found && g_bar0)
    io_out32(g_bar0 + ALI_STOP, FERRICWT_UPPER_MASK);
}

static void free_all_slabs(void) {
  /* Always stop upper hardware voices before releasing DMA memory. */
  stop_upper_voices();
  for (u32 i = 0; i < FERRICWT_MAX_SLABS; i++) {
    if (g_slabs[i].linAddr) {
      vx_page_free(g_slabs[i].linAddr, 0);
      g_slabs[i].linAddr = 0;
      g_slabs[i].physAddr = 0;
      g_slabs[i].sizeBytes = 0;
    }
  }
  g_slabCount = 0;
  g_totalBytes = 0;
}

static int phys_range_valid(u32 physStart, u32 byteLen) {
  if (byteLen == 0 || physStart + byteLen < physStart)
    return 0;
  u32 physEnd = physStart + byteLen;
  if (physEnd >= 0x40000000u)
    return 0;
  for (u32 i = 0; i < FERRICWT_MAX_SLABS; i++) {
    if (!g_slabs[i].linAddr)
      continue;
    u32 s0 = g_slabs[i].physAddr;
    u32 s1 = s0 + g_slabs[i].sizeBytes;
    if (physStart >= s0 && physEnd <= s1)
      return 1;
  }
  return 0;
}

void __cdecl ferricwt_init(void) {
  g_found = 0;
  g_slabCount = 0;
  g_totalBytes = 0;
  for (u32 dev = 0; dev < 32; dev++) {
    for (u32 fn = 0; fn < 8; fn++) {
      u32 id = pci_cfg_read32(pci_addr(0, dev, fn, 0x00));
      if (id == 0xFFFFFFFFu || id == 0) {
        if (fn == 0)
          break;
        continue;
      }
      if (id == 0x545110B9u) {
        u32 cmd = pci_cfg_read32(pci_addr(0, dev, fn, 0x04));
        u32 rev = pci_cfg_read32(pci_addr(0, dev, fn, 0x08)) & 0xFFu;
        u32 bar0 = pci_cfg_read32(pci_addr(0, dev, fn, 0x10));
        u32 irq = pci_cfg_read32(pci_addr(0, dev, fn, 0x3C)) & 0xFFu;
        g_found = 1;
        g_bus = 0;
        g_dev = dev;
        g_func = fn;
        g_rev = rev;
        g_pciCmd = cmd & 0xFFFFu;
        g_bar0 = (bar0 & 1u) ? (bar0 & 0xFFFCu) : 0u;
        g_irq = irq;
        return;
      }
      if (fn == 0) {
        u32 hdr = (pci_cfg_read32(pci_addr(0, dev, 0, 0x0C)) >> 16) & 0xFFu;
        if (!(hdr & 0x80u))
          break;
      }
    }
  }
}

void __cdecl ferricwt_shutdown(void) {
  /* Silence upper voices cleanly on Windows shutdown. */
  stop_upper_voices();
}

static u32 handle_probe(struct dioc_params *p) {
  if (!p->outBuf || p->outLen < sizeof(FerricWtProbe))
    return 122; /* ERROR_INSUFFICIENT_BUFFER */

  FerricWtProbe out;
  fwt_zero(&out, sizeof(out));
  out.magic = FERRICWT_MAGIC;
  out.version = FERRICWT_VER;
  out.found = g_found;
  out.bus = g_bus;
  out.dev = g_dev;
  out.func = g_func;
  out.rev = g_rev;
  out.irq = g_irq;

  if (g_found) {
    u32 base = refresh_bar0();
    out.pciCmd = g_pciCmd;
    out.bar0 = base;
    if (base) {
      out.regStart = io_in32(base + ALI_START);
      out.regStop = io_in32(base + ALI_STOP);
      out.regAint = io_in32(base + ALI_AINT);
      out.regGcCir = io_in32(base + ALI_GC_CIR);
      out.regAinten = io_in32(base + ALI_AINTEN);
      out.regVolume = io_in32(base + ALI_VOLUME);
      out.regMiscInt = io_in32(base + ALI_MISCINT);
      out.regSTimer = io_in32(base + ALI_STIMER);
    }
  }

  fwt_copy((void *)p->outBuf, &out, sizeof(out));
  if (p->bytesRetPtr)
    *(u32 *)p->bytesRetPtr = sizeof(out);
  return 0;
}

static u32 handle_alloc_slab(struct dioc_params *p) {
  if (!p->inBuf || p->inLen < sizeof(FerricWtAllocIn) ||
      !p->outBuf || p->outLen < sizeof(FerricWtAllocOut))
    return 87;

  FerricWtAllocIn in;
  fwt_copy(&in, (const void *)p->inBuf, sizeof(in));
  if (in.sizeBytes == 0 || in.sizeBytes > FERRICWT_MAX_SLAB_BYTES)
    return 87;

  u32 nPages = (in.sizeBytes + 4095u) >> 12;
  u32 allocBytes = nPages << 12;
  if (g_totalBytes + allocBytes > FERRICWT_MAX_TOTAL_BYTES)
    return 8; /* ERROR_NOT_ENOUGH_MEMORY */

  u32 slot = FERRICWT_MAX_SLABS;
  for (u32 i = 0; i < FERRICWT_MAX_SLABS; i++) {
    if (!g_slabs[i].linAddr) {
      slot = i;
      break;
    }
  }
  if (slot >= FERRICWT_MAX_SLABS)
    return 8;

  /* Allocate contiguous fixed physical RAM below 1 GiB (30-bit M5451 LBA). */
  u32 phys = 0;
  u32 lin = vx_page_allocate(nPages, PG_SYS, 0, 0, 0, 0x3FFFFu, &phys,
                             PAGEZEROINIT | PAGEUSEALIGN | PAGECONTIG |
                                 PAGEFIXED);
  if (!lin)
    return 8;
  if (!phys || phys + allocBytes < phys || phys + allocBytes >= 0x40000000u) {
    vx_page_free(lin, 0);
    return 8;
  }

  g_slabs[slot].linAddr = lin;
  g_slabs[slot].physAddr = phys;
  g_slabs[slot].sizeBytes = allocBytes;
  g_slabCount++;
  g_totalBytes += allocBytes;

  FerricWtAllocOut out;
  out.slabId = slot;
  out.physAddr = phys;
  out.sizeBytes = allocBytes;
  out.totalSlabs = g_slabCount;
  fwt_copy((void *)p->outBuf, &out, sizeof(out));
  if (p->bytesRetPtr)
    *(u32 *)p->bytesRetPtr = sizeof(out);
  return 0;
}

static u32 handle_write_slab(struct dioc_params *p) {
  if (!p->inBuf || p->inLen < sizeof(FerricWtWriteIn))
    return 87;

  FerricWtWriteIn hdr;
  fwt_copy(&hdr, (const void *)p->inBuf, sizeof(hdr));
  if (hdr.slabId >= FERRICWT_MAX_SLABS || !g_slabs[hdr.slabId].linAddr)
    return 87;
  if (hdr.length == 0)
    return 0;
  if (p->inLen < sizeof(FerricWtWriteIn) + hdr.length)
    return 87;
  if (hdr.offset + hdr.length < hdr.offset ||
      hdr.offset + hdr.length > g_slabs[hdr.slabId].sizeBytes)
    return 87;

  const u8 *src = (const u8 *)p->inBuf + sizeof(FerricWtWriteIn);
  u8 *dst = (u8 *)g_slabs[hdr.slabId].linAddr + hdr.offset;
  fwt_copy(dst, src, hdr.length);
  return 0;
}

static u32 handle_voice_on(struct dioc_params *p) {
  if (!p->inBuf || p->inLen < sizeof(FerricWtVoiceOn))
    return 87;
  u32 base = g_bar0 ? g_bar0 : refresh_bar0();
  if (!g_found || !base)
    return 21; /* ERROR_NOT_READY */

  FerricWtVoiceOn v;
  fwt_copy(&v, (const void *)p->inBuf, sizeof(v));
  if (v.voice < FERRICWT_VOICE_MIN || v.voice > FERRICWT_VOICE_MAX)
    return 87;
  if (v.eso < 3 || v.delta == 0)
    return 87;
  u32 byteLen = ((u32)v.eso + 1u) * 2u;
  if (!phys_range_valid(v.lbaPhys, byteLen))
    return 87;

  u32 mask = 1u << v.voice;
  u32 ctrl = 0x0Au | (v.looping ? 0x01u : 0u); /* 16-bit signed mono */
  u32 r0 = ((u32)v.cso) << 16;
  u32 r1 = v.lbaPhys;
  u32 r2 = (((u32)v.eso) << 16) | (u32)v.delta;
  u32 r3 = (1u << 31) | ((u32)(v.pan & 0x7Fu) << 24) |
           ((u32)v.volAtten << 16) | (ctrl << 12);

  u32 flags = irq_save();
  io_out32(base + ALI_STOP, mask);
  u8 savedCir = io_in8(base + ALI_GC_CIR);
  io_out8(base + ALI_GC_CIR, (u8)v.voice);
  io_out32(base + ALI_CSO_ALPHA, r0);
  io_out32(base + ALI_LBA, r1);
  io_out32(base + ALI_ESO_DELTA, r2);
  io_out32(base + ALI_GVSEL_CTRL, r3);
  io_out32(base + ALI_EBUF1, 0x30000000u);
  io_out32(base + ALI_EBUF2, 0x30000000u);
  io_out8(base + ALI_GC_CIR, savedCir);
  io_out32(base + ALI_START, mask);
  irq_restore(flags);
  return 0;
}

static u32 handle_voice_off(struct dioc_params *p) {
  if (!p->inBuf || p->inLen < sizeof(FerricWtVoiceOff))
    return 87;
  u32 base = g_bar0 ? g_bar0 : refresh_bar0();
  if (!g_found || !base)
    return 21;

  FerricWtVoiceOff v;
  fwt_copy(&v, (const void *)p->inBuf, sizeof(v));
  if (v.voice < FERRICWT_VOICE_MIN || v.voice > FERRICWT_VOICE_MAX)
    return 87;

  io_out32(base + ALI_STOP, 1u << v.voice);
  return 0;
}

static u32 handle_voice_update(struct dioc_params *p) {
  if (!p->inBuf || p->inLen < sizeof(FerricWtVoiceUpdate))
    return 87;
  u32 base = g_bar0 ? g_bar0 : refresh_bar0();
  if (!g_found || !base)
    return 21;

  FerricWtVoiceUpdate v;
  fwt_copy(&v, (const void *)p->inBuf, sizeof(v));
  if (v.voice < FERRICWT_VOICE_MIN || v.voice > FERRICWT_VOICE_MAX)
    return 87;

  u32 flags = irq_save();
  u8 savedCir = io_in8(base + ALI_GC_CIR);
  io_out8(base + ALI_GC_CIR, (u8)v.voice);
  if ((v.flags & FERRICWT_UPD_DELTA) && v.delta != 0)
    io_out16(base + ALI_ESO_DELTA, v.delta);
  if (v.flags & FERRICWT_UPD_VOL_PAN) {
    u32 cur = io_in32(base + ALI_GVSEL_CTRL);
    cur &= 0x8000FFFFu; /* keep GVSEL, CTRL, EC */
    cur |= ((u32)(v.pan & 0x7Fu) << 24) | ((u32)v.volAtten << 16);
    io_out32(base + ALI_GVSEL_CTRL, cur);
  }
  io_out8(base + ALI_GC_CIR, savedCir);
  irq_restore(flags);
  return 0;
}

u32 __cdecl ferricwt_w32_ioctl(struct dioc_params *p) {
  if (!p)
    return 87;
  if (p->ioctlCode == 0 || p->ioctlCode == 0xFFFFFFFFu)
    return 0; /* DIOC_OPEN / DIOC_CLOSEHANDLE */

  switch (p->ioctlCode) {
  case IOCTL_FERRICWT_PROBE:
    return handle_probe(p);
  case IOCTL_FERRICWT_ALLOC_SLAB:
    return handle_alloc_slab(p);
  case IOCTL_FERRICWT_WRITE_SLAB:
    return handle_write_slab(p);
  case IOCTL_FERRICWT_FREE_ALL:
    free_all_slabs();
    return 0;
  case IOCTL_FERRICWT_VOICE_ON:
    return handle_voice_on(p);
  case IOCTL_FERRICWT_VOICE_OFF:
    return handle_voice_off(p);
  case IOCTL_FERRICWT_VOICE_UPDATE:
    return handle_voice_update(p);
  case IOCTL_FERRICWT_ALL_OFF:
    stop_upper_voices();
    return 0;
  default:
    return 50; /* ERROR_NOT_SUPPORTED */
  }
}
