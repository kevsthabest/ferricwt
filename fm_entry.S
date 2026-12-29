.intel_syntax noprefix

.section .ddb,"awx"
.globl _FERRICFM_DDB
_FERRICFM_DDB:
    .long 0                     /* +0x00 DDB_Next */
    .word 0x0400                /* +0x04 DDB_SDK_Version (Win95/98) */
    .word 0                     /* +0x06 DDB_Req_Device_Number (undefined) */
    .byte 0, 1                  /* +0x08 DDB_Dev_Major_Version, Minor */
    .word 0                     /* +0x0A DDB_Flags */
    .ascii "FERRICFM"           /* +0x0C DDB_Name (8 bytes) */
    .long 0xfffffffe            /* +0x14 DDB_Init_Order (late Device_Init) */
    .long _fm_control     /* +0x18 DDB_Control_Proc */
    .long 0, 0                  /* +0x1C DDB_V86_API_Proc, DDB_PM_API_Proc */
    .long 0, 0                  /* +0x24 DDB_V86_API_CSIP, DDB_PM_API_CSIP */
    .long 0                     /* +0x2C DDB_Reference_Data */
    .long 0, 0                  /* +0x30 DDB_Service_Table_Ptr, Size */
    .long 0                     /* +0x38 DDB_Win32_Service_Table */
    .long 0x50726576            /* +0x3C 'Prev' */
    .long 80                    /* +0x40 DDB_Size */
    .long 0x52737631, 0x52737632, 0x52737633 /* +0x44 'Rsv1' 'Rsv2' 'Rsv3' */

.text
.globl _fm_control
_fm_control:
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
    cmp eax,1
    jne lifecycle
    pushad
    cld
    mov [_system_vm],ebx
    xor edi,edi
register_port:
    movzx edx,word ptr [ports+edi*2]
    mov esi,offset trap
    push edi
    int 0x20
    .long 0x00010096
    pop edi
    jc conflict
    inc edi
    cmp edi,6
    jb register_port
    mov dword ptr [_installed],1
    jmp done
conflict:
    movzx eax,word ptr [ports+edi*2]
    mov [_installed],eax
undo:
    test edi,edi
    jz done
    dec edi
    movzx edx,word ptr [ports+edi*2]
    mov esi,offset trap
    push edi
    int 0x20
    .long 0x00010116
    pop edi
    jnc undo
    or dword ptr [_installed],0x10000
    jmp undo
ports:
    .word 0x388,0x389,0x38a,0x38b,0x228,0x229
done:
    popad
    clc
    ret
lifecycle:
    cmp eax,0x23
    je ioctl
    cmp eax,0x0a                /* VM_Terminate */
    je exiting
    cmp eax,0x0b                /* VM_Not_Executable */
    je exiting
    cmp eax,0x0c                /* Destroy_VM */
    jne ignored
exiting:
    pushad
    cld
    push ebx
    call _fm_exit
    add esp,4
    jmp done
ignored:
    clc
    ret
ioctl:
    pushad
    cld
    push esi
    call _fm_ioctl
    add esp,4
    mov [esp+28],eax
    jmp done

/* VMM byte I/O: EBX VM, EDX port, ECX 0/4, AL data.
 * Keep upper EAX intact. Leave complex operations to Simulate_IO. */
trap:
    test ecx,ecx
    jz simple
    cmp ecx,4
    je simple
    int 0x20
    .long 0x00018094
simple:
    pushfd
    cli
    cld
    pushad
    push eax
    push ecx
    push edx
    push ebx
    call _fm_io
    add esp,16
    mov [esp+28],al
    popad
    popfd
    ret

.globl _lock_irq, _unlock_irq
_lock_irq:
    pushfd
    pop eax
    cli
    ret
_unlock_irq:
    push dword ptr [esp+4]
    popfd
    ret

.globl _fm_time
_fm_time:
    push ebx
    push esi
    push edi
    push ebp
    int 0x20
    .long 0x00050007 /* VTD_Get_Real_Time, low PIT ticks */
    pop ebp
    pop edi
    pop esi
    pop ebx
    ret
