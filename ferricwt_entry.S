/* ferricwt_entry.S - Win98 SE static LE VxD (FERRICWT.VXD) DDB, control
 * dispatch (Sys_Critical_Init, Device_Init, W32_DEVICEIOCONTROL), and
 * port I/O helpers. Linked at offset 0 of Object 1 via ferricwt.ld. */
.intel_syntax noprefix

.section .ddb,"awx"
.globl _FERRICWT_DDB
_FERRICWT_DDB:
    .long 0                     /* +0x00 DDB_Next */
    .word 0x0400                /* +0x04 DDB_SDK_Version (Win95/98) */
    .word 0                     /* +0x06 DDB_Req_Device_Number (undefined) */
    .byte 0, 1                  /* +0x08 DDB_Dev_Major_Version, Minor */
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
    cmp eax, 0x23               /* W32_DEVICEIOCONTROL (ESI -> DIOCParams) */
    jne 3f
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
3:
    clc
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
