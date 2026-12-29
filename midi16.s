# Win16 FAR PASCAL. NE relocations are emitted by mkdrv.py.
.intel_syntax noprefix
.code16
.text
.global init,driverproc,modmessage,wep,dsfix,findfix,openfix,sendfix,postfix,volgetfix,volsetfix,callbackfix
init:
 mov ax,1
 retf
wep:
 mov ax,1
 retf 2
driverproc:
 push bp
 mov bp,sp
 mov ax,[bp+14]
 cmp ax,1
 jb drvno
 cmp ax,6
 jbe drvyes
 cmp ax,9
 je drvyes
 cmp ax,10
 je drvyes
drvno:
 xor ax,ax
 jmp drvend
drvyes:
 mov ax,1
drvend:
 xor dx,dx
 pop bp
 retf 16

# Shared auto-data segment: reserved bytes 0..15, handle, callback,
# instance, callback flags, host HWND, session, cached WinMM volume.
.equ handle,16
.equ cb,18
.equ inst,22
.equ flags16,26
.equ host,28
.equ session,30
.equ vol,32
modmessage:
 push bp
 mov bp,sp
 push ds
 push si
 push di
 push bx
 .byte 0xb8
dsfix: .word 0xffff
 mov ds,ax
 mov bx,[bp+18]
 cmp bx,1
 je count
 cmp bx,0x64
 jb normal
 cmp bx,0x67
 jbe ok
 cmp bx,0x801
 je ok
 jmp unsupported
normal:
 cmp bx,11
 ja unsupported
 cmp bx,5
 je unsupported
 cmp bx,6
 je unsupported
 test bx,bx
 jz unsupported
 cmp word ptr [bp+20],0
 jne badid
 cmp bx,2
 je caps
 cmp bx,10
 je getvol
 cmp bx,11
 je setvol
 cmp bx,3
 je open
 cmp word ptr [host],0
 je invalid
 mov ax,[session]
 cmp ax,[bp+14]
 jne invalid
 cmp bx,4
 je close
 cmp bx,7
 je send
 cmp bx,9
 je send
 cmp bx,8
 je sysex
unsupported:
 mov ax,8
 jmp out
count:
 mov ax,1
 jmp out
caps:
 les di,[bp+10]
 mov cx,[bp+6]
 cmp cx,capend-cap
 jbe copy
 mov cx,capend-cap
copy:
 mov si,offset cap
 cld
 cs rep movsb
 jmp ok
getvol:
 mov ax,[bp+10]
 or ax,[bp+12]
 jz invalparam
 call find_host
 test ax,ax
 jz getvol_cached
 push ax
 push 0x47a
 push 0
 push 0
 push 0
 .byte 0x9a
volgetfix: .word 0xffff,0
 cmp dx,1
 jne getvol_cached
 mov dx,ax
 mov [vol],ax
 mov [vol+2],dx
 jmp getvol_write
getvol_cached:
 mov ax,[vol]
 mov dx,[vol+2]
getvol_write:
 les di,[bp+10]
 mov es:[di],ax
 mov es:[di+2],dx
 jmp ok
setvol:
 mov eax,[bp+10]
 mov [vol],eax
 call find_host
 test ax,ax
 jz ok
 push ax
 push 0x47b
 push 0
 push dword ptr [bp+10]
 .byte 0x9a
volsetfix: .word 0xffff,0
 jmp ok
invalparam:
 mov ax,11
 jmp out
open:
 # Re-find the host on every open. A live host arbitrates ownership.
 call find_host
 test ax,ax
 jz missing
 push ax
 push ax
 push 0x470
 push 3
 push 0
 push 0
 .byte 0x9a
openfix: .word 0xffff,0
 pop dx
 test ax,ax
 jz busy
 mov [host],dx
 mov [session],ax
 les di,[bp+14]
 movzx eax,ax
 mov es:[di],eax
 les di,[bp+10]
 mov ax,es:[di]
 mov [handle],ax
 mov eax,es:[di+2]
 mov [cb],eax
 mov eax,es:[di+6]
 mov [inst],eax
 mov ax,[bp+8]
 mov [flags16],ax
 mov bx,0x3c7
 jmp notify
busy:
 mov ax,4
 jmp out
missing:
 mov ax,6
 jmp out
badid:
 mov ax,2
 jmp out
invalid:
 mov ax,5
 jmp out
send:
 call dispatch
 test ax,ax
 jnz ok
post_failed:
 mov ax,1
 jmp out
close:
 push word ptr [host]
 push 0x470
 push 4
 push 0
 push word ptr [session]
 .byte 0x9a
sendfix: .word 0xffff,0
 mov word ptr [host],0
 mov bx,0x3c8
 jmp notify
sysex:
 # Only forward recognized GM/GS/XG reset, acknowledge other SysEx.
 les di,[bp+10]
 test word ptr es:[di+16],2
 jz unprepared
 mov eax,es:[di+4]
 les si,es:[di]
 cmp eax,6
 je sysex_gm
 cmp eax,9
 je sysex_xg
 cmp eax,11
 je sysex_gs
 jmp complete
sysex_gm:
 cmp word ptr es:[si],0x7ef0
 jne complete
 cmp word ptr es:[si+3],0x0109
 jne complete
 cmp byte ptr es:[si+5],0xf7
 jne complete
 jmp sysex_reset
sysex_xg:
 cmp word ptr es:[si],0x43f0
 jne complete
 cmp word ptr es:[si+3],0x004c
 jne complete
 cmp word ptr es:[si+5],0x7e00
 jne complete
 cmp word ptr es:[si+7],0xf700
 jne complete
 jmp sysex_reset
sysex_gs:
 cmp word ptr es:[si],0x41f0
 jne complete
 cmp word ptr es:[si+3],0x1242
 jne complete
 cmp word ptr es:[si+5],0x0040
 jne complete
 cmp word ptr es:[si+7],0x007f
 jne complete
 cmp word ptr es:[si+9],0xf741
 jne complete
sysex_reset:
 mov bx,9
 call dispatch
 test ax,ax
 jz post_failed
complete:
 les di,[bp+10]
 and word ptr es:[di+16],0xfffb
 or word ptr es:[di+16],1
 mov bx,0x3c9
notify:
 cmp word ptr [flags16],0
 je ok
 push dword ptr [cb]
 push word ptr [flags16]
 push word ptr [handle]
 push bx
 push dword ptr [inst]
 xor eax,eax
 cmp bx,0x3c9
 jne zero
 mov eax,[bp+10]
zero:
 push eax
 push 0
 push 0
 .byte 0x9a
callbackfix: .word 0xffff,0
ok:
 xor ax,ax
 jmp out
unprepared:
 mov ax,64
out:
 xor dx,dx
 pop bx
 pop di
 pop si
 pop ds
 pop bp
 retf 16
dispatch:
 # Timer path. Only post scalar data, never pointers.
 push word ptr [host]
 add bx,0x470
 push bx
 push word ptr [session]
 xor eax,eax
 cmp bx,0x477
 jne packet
 mov eax,[bp+10]
packet:
 push eax
 .byte 0x9a
postfix: .word 0xffff,0
 ret
find_host:
 push cs
 push offset classname
 push 0
 push 0
 .byte 0x9a
findfix: .word 0xffff,0
 ret
classname: .asciz "FerricWT.M2"
cap:
 .word 0xffff,1,0x0100
name: .asciz "FerricWT ALi M5451"
 .fill 32-(.-name),1,0
 .word 2,16,16,0xffff
 .long 1
capend:
