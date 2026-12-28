/* ferricwt_entry.S - Win98 SE static LE VxD (FERRICWT.VXD) DDB, control
 * dispatch (Sys_Critical_Init, Device_Init, System_Exit, W32_DEVICEIOCONTROL),
 * VMM _PageAllocate/_PageFree thunks, and port I/O helpers.
 * Linked at offset 0 of Object 1 via ferricwt.ld. */
.intel_syntax noprefix

.section .ddb,"awx"
.globl _FERRICWT_DDB
_FERRICWT_DDB:
    .long 0                     /* +0x00 DDB_Next */
    .word 0x0400                /* +0x04 DDB_SDK_Version (Win95/98) */
    .word 0                     /* +0x06 DDB_Req_Device_Number (undefined) */
    .byte 0, 2                  /* +0x08 DDB_Dev_Major_Version, Minor */
    .word 0                     /* +0x0A DDB_Flags */
    .ascii "FERRICWT"           /* +0x0C DDB_Name (8 bytes) */
    .long 0x80000000            /* +0x14 DDB_Init_Order (Undefined_Init_Order) */
    .long _ferricwt_control     /* +0x18 DDB_Control_Proc */
    .long 0, 0                  /* +0x1C DDB_V86_API_Proc, DDB_PM_API_Proc */
    .long 0, 0                  /* +0x24 DDB_V86_API_CSIP, DDB_PM_API_CSIP */
    .long 0                     /* +0x2C DDB_Reference_Data */
    .long 0, 0                  /* +0x30 DDB_Service_Table_Ptr, Size */
    .long 0                     /* +0x38 DDB_Win32_Service_Table */
    .long 0x50726576            /* +0x3C 'Prev' */
    .long 80                    /* +0x40 DDB_Size */
    .long 0x52737631, 0x52737632, 0x52737633 /* +0x44 'Rsv1' 'Rsv2' 'Rsv3' */

.text
.globl _ferricwt_control
_ferricwt_control:
    cmp eax, 0                  /* Sys_Critical_Init: zero BSS */
    jne 1f
    push edi
    push ecx
    push eax
    mov edi, offset __bss_begin
    mov ecx, offset __bss_end
    sub ecx, edi
    xor eax, eax
    cld
    rep stosb
    pop eax
    pop ecx
    pop edi
    clc
    ret
1:
    cmp eax, 1                  /* Device_Init */
    jne 2f
    pushad
    cld
    call _ferricwt_init
    popad
    clc
    ret
2:
    cmp eax, 5                  /* System_Exit */
    jne 3f
    pushad
    cld
    call _ferricwt_shutdown
    popad
    clc
    ret
3:
    cmp eax, 0x23               /* W32_DEVICEIOCONTROL (ESI -> DIOCParams) */
    jne 4f
    push ebx
    push ecx
    push edx
    push esi
    push edi
    push ebp
    cld
    push esi
    call _ferricwt_w32_ioctl
    add esp, 4
    pop ebp
    pop edi
    pop esi
    pop edx
    pop ecx
    pop ebx
    clc
    ret
4:
    clc
    ret

/* VMM cdecl services via VMMJmp (service | 0x8000) */
.globl _vx_page_allocate
_vx_page_allocate:
    int 0x20
    .long 0x00018053            /* VMMJmp _PageAllocate (0x00010053) */

.globl _vx_page_free
_vx_page_free:
    int 0x20
    .long 0x00018055            /* VMMJmp _PageFree (0x00010055) */

/* u32 irq_save(void) / void irq_restore(u32 flags) */
.globl _irq_save
_irq_save:
    pushfd
    pop eax
    cli
    ret

.globl _irq_restore
_irq_restore:
    push dword ptr [esp+4]
    popfd
    ret

/* u8 io_in8(u32 port) */
.globl _io_in8
_io_in8:
    mov dx, word ptr [esp+4]
    xor eax, eax
    in al, dx
    ret

/* void io_out8(u32 port, u32 val) */
.globl _io_out8
_io_out8:
    mov dx, word ptr [esp+4]
    mov al, byte ptr [esp+8]
    out dx, al
    ret

/* void io_out16(u32 port, u32 val) */
.globl _io_out16
_io_out16:
    mov dx, word ptr [esp+4]
    mov ax, word ptr [esp+8]
    out dx, ax
    ret

/* u32 io_in32(u32 port) */
.globl _io_in32
_io_in32:
    mov dx, word ptr [esp+4]
    in eax, dx
    ret

/* void io_out32(u32 port, u32 val) */
.globl _io_out32
_io_out32:
    mov dx, word ptr [esp+4]
    mov eax, dword ptr [esp+8]
    out dx, eax
    ret

/* u32 pci_cfg_read32(u32 addr): atomic CF8/CFC read under cli/sti */
.globl _pci_cfg_read32
_pci_cfg_read32:
    pushfd
    cli
    mov dx, 0x0CF8
    mov eax, dword ptr [esp+8]
    out dx, eax
    mov dx, 0x0CFC
    in eax, dx
    popfd
    ret
