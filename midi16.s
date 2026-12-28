# Win16 FAR PASCAL. NE relocations are emitted by mkdrv.py.
.intel_syntax noprefix
.code16
.text
.global init,driverproc,modmessage,wep,dsfix,findfix,sendfix,callbackfix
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
# instance, callback flags, host HWND.
.equ handle,16
.equ cb,18
.equ inst,22
.equ flags16,26
.equ host,28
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
 jae ok
 cmp word ptr [bp+20],0
 jne badid
 cmp bx,2
 je caps
 cmp bx,3
 je open
 cmp word ptr [host],0
 je invalid
 cmp bx,4
 je close
 cmp bx,7
 je send
 cmp bx,9
 je send
 cmp bx,8
 je sysex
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
open:
 cmp word ptr [host],0
 jne busy
 push cs
 push offset classname
 push 0
 push 0
 .byte 0x9a
findfix: .word 0xffff,0
 or ax,ax
 jz missing
 mov [host],ax
 mov bx,3
 call dispatch
 cmp ax,1
 jne refused
 les di,[bp+14]
 mov dword ptr es:[di],1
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
refused:
 mov word ptr [host],0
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
 cmp ax,1
 je ok
 mov ax,1
 jmp out
close:
 call dispatch
 mov word ptr [host],0
 mov bx,0x3c8
 jmp notify
sysex:
 # Only forward recognized reset, acknowledge other unsupported SysEx.
 les di,[bp+10]
 test word ptr es:[di+16],2
 jz unprepared
 cmp dword ptr es:[di+4],6
 jne complete
 les si,es:[di]
 cmp word ptr es:[si],0x7ef0
 jne complete
 cmp word ptr es:[si+3],0x0109
 jne complete
 cmp byte ptr es:[si+5],0xf7
 jne complete
 mov bx,9
 call dispatch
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
 push word ptr [host]
 push 0x470
 push bx
 xor eax,eax
 cmp bx,7
 jne packet
 mov eax,[bp+10]
packet:
 push eax
 .byte 0x9a
sendfix: .word 0xffff,0
 ret
classname: .asciz "FerricWT.M2"
cap:
 .word 0xffff,1,0x0100
name: .asciz "FerricWT ALi M5451"
 .fill 32-(.-name),1,0
 .word 2,16,16,0xffff
 .long 0
capend:
