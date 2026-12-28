/* ferricwt.c - FERRICWT.VXD Phase 1A (Read-Only Probe Build 0.1.0).
 * Static Win98 SE LE VxD that passively locates the ALi M5451 (PCI 10B9:5451)
 * BAR0 and exposes a strictly read-only register snapshot over \\.\FERRICWT
 * so ALIPROBE.EXE can observe which hardware channels (0..31) stock
 * ALi51WDM.sys actually uses during Wave playback before any voice engine
 * touches channels 16..31. Writes ZERO M5451 registers. */
#include "ferricwt_proto.h"

extern u32 __cdecl io_in32(u32 port);
extern u32 __cdecl pci_cfg_read32(u32 addr);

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

static u32 g_found;
static u32 g_bus, g_dev, g_func;
static u32 g_rev, g_pciCmd, g_bar0, g_irq;

static u32 pci_addr(u32 bus, u32 dev, u32 fn, u32 reg) {
  return 0x80000000u | ((bus & 0xFFu) << 16) | ((dev & 0x1Fu) << 11) |
         ((fn & 0x07u) << 8) | (reg & 0xFCu);
}

void __cdecl ferricwt_init(void) {
  g_found = 0;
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

u32 __cdecl ferricwt_w32_ioctl(struct dioc_params *p) {
  if (!p)
    return 87; /* ERROR_INVALID_PARAMETER */
  if (p->ioctlCode == 0 || p->ioctlCode == 0xFFFFFFFFu)
    return 0; /* DIOC_OPEN / DIOC_CLOSEHANDLE */

  if (p->ioctlCode == IOCTL_FERRICWT_PROBE) {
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
    out.pciCmd = g_pciCmd;
    out.bar0 = g_bar0;
    out.irq = g_irq;

    if (g_found) {
      /* Refresh PCI command/BAR0 in case PnP assigned BAR0 after Device_Init */
      u32 cmd = pci_cfg_read32(pci_addr(g_bus, g_dev, g_func, 0x04));
      u32 bar0 = pci_cfg_read32(pci_addr(g_bus, g_dev, g_func, 0x10));
      out.pciCmd = cmd & 0xFFFFu;
      if (bar0 & 1u)
        out.bar0 = bar0 & 0xFFFCu;
      if (out.bar0) {
        u32 base = out.bar0;
        out.regStart = io_in32(base + 0x80u);
        out.regStop = io_in32(base + 0x84u);
        out.regAint = io_in32(base + 0x98u);
        out.regGcCir = io_in32(base + 0xA0u);
        out.regAinten = io_in32(base + 0xA4u);
        out.regVolume = io_in32(base + 0xA8u);
        out.regMiscInt = io_in32(base + 0xB0u);
        out.regSTimer = io_in32(base + 0xC8u);
      }
    }

    fwt_copy((void *)p->outBuf, &out, sizeof(out));
    if (p->bytesRetPtr)
      *(u32 *)p->bytesRetPtr = sizeof(out);
    return 0;
  }

  return 50; /* ERROR_NOT_SUPPORTED */
}
