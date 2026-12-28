bits 16
org 100h
; Windows 98 DOS box only. VMDOS defaults to no port access.
; The separate FMTEST build defaults to four reads and accepts only /FM.
mov ax,1600h
int 2fh
cmp al,4
jne outside
mov ax,3306h
xor bx,bx
int 21h
cmp bx,0a07h
jne outside
mov ax,1687h
int 2fh
test ax,ax
jnz nodpmi
test bx,1
jz nodpmi
mov dx,inside
call print
xor cx,cx
mov cl,[80h]
mov si,81h
cld
; COMMAND.COM may leave whitespace before a removed redirection.
; Trim within the counted PSP tail before exact switch validation.
mov di,si
add di,cx
trim:
jcxz passive
dec di
cmp byte [di],' '
je shorter
cmp byte [di],9
jne skip
shorter:
dec cx
jmp trim
skip:
jcxz passive
lodsb
dec cx
cmp al,' '
je skip
cmp al,9
je skip
cmp al,'/'
jne usage
cmp cx,2
jb usage
lodsw
and ax,0dfdfh
cmp ax,'FM'
jne other
cmp cx,2
jne usage
jmp fm_timer
other:
%ifndef FM_ONLY
cmp ax,'SB'
je sbarg
cmp ax,'MP'
jne usage
cmp cx,3
jne usage
lodsb
and al,0dfh
cmp al,'U'
je mpu
%endif
usage:
mov dx,help
jmp fail
sbarg:
cmp cx,2
je sb
jmp usage
passive:
%ifdef FM_ONLY
call fm_sweep
mov dx,read_only
%else
mov dx,quiet
%endif
jmp success
outside:
mov dx,wrong
jmp fail
nodpmi:
mov dx,dpmi
jmp fail

%ifndef FM_ONLY
; Pulse reset, wait for AA, request E1. No DMA, mixer or IRQ changes.
sb:
mov dx,226h
mov al,1
out dx,al
mov cx,16
.delay:
in al,dx
loop .delay
xor al,al
out dx,al
call dsp_read
jc sbfail
cmp al,0aah
jne sbfail
mov dx,22ch
mov cx,4096
.wait:
in al,dx
test al,80h
jz .ready
loop .wait
jmp sbfail
.ready:
mov al,0e1h
out dx,al
call dsp_read
jc sbfail
mov [major],al
call dsp_read
jc sbfail
mov [minor],al
mov dx,dsp
call print
mov al,[major]
call hex
mov dl,'.'
mov ah,2
int 21h
mov al,[minor]
call hex
mov dx,crlf
jmp success
sbfail:
mov dx,nosb
jmp fail
dsp_read:
mov dx,22eh
mov cx,4096
.poll:
in al,dx
test al,80h
jnz .read
loop .poll
stc
ret
.read:
mov dx,22ah
in al,dx
clc
ret

; UART handshake followed by exactly one diagnostic note.
mpu:
mov al,0ffh
call command
jc mpufail
mov al,3fh
call command
jc mpufail
mov si,tone
call packet
jc broken
mov ah,0
int 1ah
mov bx,dx
mov bp,0ffffh
.wait:
mov ah,0
int 1ah
sub dx,bx
cmp dx,18
jae .release
dec bp
jnz .wait
.release:
mov si,release_note
call packet
jc broken
mov dx,accepted
jmp success
broken:
mov al,0ffh
call command
mpufail:
mov dx,nompu
jmp fail
packet:
mov bx,3
.next:
lodsb
call writable
jc .end
dec dx
out dx,al
dec bx
jnz .next
clc
.end:
ret
command:
call writable
jc .end
out dx,al
mov cx,4096
.poll:
in al,dx
test al,80h
jz .reply
loop .poll
stc
ret
.reply:
dec dx
in al,dx
cmp al,0feh
je .end
stc
.end:
ret
writable:
push ax
mov dx,331h
mov cx,4096
.poll:
in al,dx
test al,40h
jz .ready
loop .poll
stc
.ready:
pop ax
ret

%endif

; Snapshot first, before any console output for this leg.
fm_sweep:
mov dx,388h
mov si,ports
mov cx,4
.read:
in al,dx
mov [si],al
inc si
inc dx
loop .read
mov dx,sweep
call print
mov si,ports
.show:
mov al,[si]
call hex
inc si
cmp si,ports+4
je .done
mov ah,2
mov dl,' '
int 21h
jmp .show
.done:
mov dx,crlf
jmp print

; AH = register, BL = data. Conventional OPL2 bus delays.
fm_write:
mov dx,388h
mov al,ah
out dx,al
mov cx,6
.addr:
in al,dx
loop .addr
inc dx
mov al,bl
out dx,al
dec dx
mov cx,35
.data:
in al,dx
loop .data
ret

fm_clear:
mov ah,4
mov bl,60h
call fm_write
mov bl,80h
jmp fm_write

; No DOS calls, key checks or early exits while Timer 1 is running.
fm_timer:
call fm_sweep
call fm_clear
in al,dx
mov [s1],al
mov ah,2
mov bl,0ffh
call fm_write
mov ah,4
mov bl,21h
call fm_write
; Target ~200 us or longer at 750 MHz. No PIT or BIOS timer changes.
mov ecx,150000
.delay:
dec ecx
jnz .delay
in al,dx
mov [s2],al
call fm_clear
mov dx,raw
call print
mov al,[s1]
call hex
mov dl,'/'
mov ah,2
int 21h
mov al,[s2]
call hex
mov dx,masked
call print
and byte [s1],0e0h
and byte [s2],0e0h
mov al,[s1]
call hex
mov dl,'/'
mov ah,2
int 21h
mov al,[s2]
call hex
mov dx,crlf
call print
cmp byte [s1],0
jne .miss
cmp byte [s2],0c0h
jne .miss
mov dx,match
jmp success
.miss:
mov dx,miss
call print
mov ax,4c02h
int 21h

ports times 4 db 0
s1 db 0
s2 db 0
sweep db '388 389 38A 38B (hex): push ax
shr al,4
call nibble
pop ax
nibble:
and al,15
add al,'0'
cmp al,'9'
jbe .write
add al,7
.write:
mov dl,al
mov ah,2
int 21h
ret
success:
call print
mov ax,4c00h
int 21h
fail:
call print
mov ax,4c01h
int 21h
print:
mov ah,9
int 21h
ret
major db 0
minor db 0
tone db 90h,60,64
release_note db 80h,60,0
inside db 'Windows 4.x / DOS 7.10 DOS session, 32-bit DPMI advertised.',13,10,'$'
wrong db 'Refused: Windows 4.x / DOS 7.10 DOS session required.',13,10,'$'
dpmi db 'Refused: no 32-bit DPMI host.',13,10,'$'
quiet db 'Passive check only. No audio ports accessed.',13,10,'$'
%ifdef FM_ONLY
help db 'Usage: FMTEST [/FM]',13,10,'
dsp db 'DSP reset AA at 220h, E1 version (hex) $'
crlf db 13,10,'$'
nosb db 'No complete DSP handshake at 220h.',13,10,'$'
accepted db '330h reset and UART acknowledged. Test note sent and released.',13,10,'$'
nompu db '330h handshake or send failed. Check for stuck sound.',13,10,'$'

read_only db 'Read sweep only. No port writes.',13,10,'push ax
shr al,4
call nibble
pop ax
nibble:
and al,15
add al,'0'
cmp al,'9'
jbe .write
add al,7
.write:
mov dl,al
mov ah,2
int 21h
ret
success:
call print
mov ax,4c00h
int 21h
fail:
call print
mov ax,4c01h
int 21h
print:
mov ah,9
int 21h
ret
major db 0
minor db 0
tone db 90h,60,64
release_note db 80h,60,0
inside db 'Windows 4.x / DOS 7.10 DOS session, 32-bit DPMI advertised.',13,10,'$'
wrong db 'Refused: Windows 4.x / DOS 7.10 DOS session required.',13,10,'$'
dpmi db 'Refused: no 32-bit DPMI host.',13,10,'$'
quiet db 'Passive check only. No audio ports accessed.',13,10,'$'
help db 'Usage: VMDOS [/SB or /MPU]',13,10,'$'
dsp db 'DSP reset AA at 220h, E1 version (hex) $'
crlf db 13,10,'$'
nosb db 'No complete DSP handshake at 220h.',13,10,'$'
accepted db '330h reset and UART acknowledged. Test note sent and released.',13,10,'$'
nompu db '330h handshake or send failed. Check for stuck sound.',13,10,'$'

raw db 'Timer s1/s2 raw: push ax
shr al,4
call nibble
pop ax
nibble:
and al,15
add al,'0'
cmp al,'9'
jbe .write
add al,7
.write:
mov dl,al
mov ah,2
int 21h
ret
success:
call print
mov ax,4c00h
int 21h
fail:
call print
mov ax,4c01h
int 21h
print:
mov ah,9
int 21h
ret
major db 0
minor db 0
tone db 90h,60,64
release_note db 80h,60,0
inside db 'Windows 4.x / DOS 7.10 DOS session, 32-bit DPMI advertised.',13,10,'$'
wrong db 'Refused: Windows 4.x / DOS 7.10 DOS session required.',13,10,'$'
dpmi db 'Refused: no 32-bit DPMI host.',13,10,'$'
quiet db 'Passive check only. No audio ports accessed.',13,10,'$'
help db 'Usage: VMDOS [/SB or /MPU]',13,10,'$'
dsp db 'DSP reset AA at 220h, E1 version (hex) $'
crlf db 13,10,'$'
nosb db 'No complete DSP handshake at 220h.',13,10,'$'
accepted db '330h reset and UART acknowledged. Test note sent and released.',13,10,'$'
nompu db '330h handshake or send failed. Check for stuck sound.',13,10,'$'

masked db '  masked E0h: push ax
shr al,4
call nibble
pop ax
nibble:
and al,15
add al,'0'
cmp al,'9'
jbe .write
add al,7
.write:
mov dl,al
mov ah,2
int 21h
ret
success:
call print
mov ax,4c00h
int 21h
fail:
call print
mov ax,4c01h
int 21h
print:
mov ah,9
int 21h
ret
major db 0
minor db 0
tone db 90h,60,64
release_note db 80h,60,0
inside db 'Windows 4.x / DOS 7.10 DOS session, 32-bit DPMI advertised.',13,10,'$'
wrong db 'Refused: Windows 4.x / DOS 7.10 DOS session required.',13,10,'$'
dpmi db 'Refused: no 32-bit DPMI host.',13,10,'$'
quiet db 'Passive check only. No audio ports accessed.',13,10,'$'
help db 'Usage: VMDOS [/SB or /MPU]',13,10,'$'
dsp db 'DSP reset AA at 220h, E1 version (hex) $'
crlf db 13,10,'$'
nosb db 'No complete DSP handshake at 220h.',13,10,'$'
accepted db '330h reset and UART acknowledged. Test note sent and released.',13,10,'$'
nompu db '330h handshake or send failed. Check for stuck sound.',13,10,'$'

match db 'OPL timer signature detected. Playback untested.',13,10,'push ax
shr al,4
call nibble
pop ax
nibble:
and al,15
add al,'0'
cmp al,'9'
jbe .write
add al,7
.write:
mov dl,al
mov ah,2
int 21h
ret
success:
call print
mov ax,4c00h
int 21h
fail:
call print
mov ax,4c01h
int 21h
print:
mov ah,9
int 21h
ret
major db 0
minor db 0
tone db 90h,60,64
release_note db 80h,60,0
inside db 'Windows 4.x / DOS 7.10 DOS session, 32-bit DPMI advertised.',13,10,'$'
wrong db 'Refused: Windows 4.x / DOS 7.10 DOS session required.',13,10,'$'
dpmi db 'Refused: no 32-bit DPMI host.',13,10,'$'
quiet db 'Passive check only. No audio ports accessed.',13,10,'$'
help db 'Usage: VMDOS [/SB or /MPU]',13,10,'$'
dsp db 'DSP reset AA at 220h, E1 version (hex) $'
crlf db 13,10,'$'
nosb db 'No complete DSP handshake at 220h.',13,10,'$'
accepted db '330h reset and UART acknowledged. Test note sent and released.',13,10,'$'
nompu db '330h handshake or send failed. Check for stuck sound.',13,10,'$'

miss db 'No standard OPL timer signature. Port ownership unknown.',13,10,'push ax
shr al,4
call nibble
pop ax
nibble:
and al,15
add al,'0'
cmp al,'9'
jbe .write
add al,7
.write:
mov dl,al
mov ah,2
int 21h
ret
success:
call print
mov ax,4c00h
int 21h
fail:
call print
mov ax,4c01h
int 21h
print:
mov ah,9
int 21h
ret
major db 0
minor db 0
tone db 90h,60,64
release_note db 80h,60,0
inside db 'Windows 4.x / DOS 7.10 DOS session, 32-bit DPMI advertised.',13,10,'$'
wrong db 'Refused: Windows 4.x / DOS 7.10 DOS session required.',13,10,'$'
dpmi db 'Refused: no 32-bit DPMI host.',13,10,'$'
quiet db 'Passive check only. No audio ports accessed.',13,10,'$'
help db 'Usage: VMDOS [/SB or /MPU]',13,10,'$'
dsp db 'DSP reset AA at 220h, E1 version (hex) $'
crlf db 13,10,'$'
nosb db 'No complete DSP handshake at 220h.',13,10,'$'
accepted db '330h reset and UART acknowledged. Test note sent and released.',13,10,'$'
nompu db '330h handshake or send failed. Check for stuck sound.',13,10,'$'


hex:
push ax
shr al,4
call nibble
pop ax
nibble:
and al,15
add al,'0'
cmp al,'9'
jbe .write
add al,7
.write:
mov dl,al
mov ah,2
int 21h
ret
success:
call print
mov ax,4c00h
int 21h
fail:
call print
mov ax,4c01h
int 21h
print:
mov ah,9
int 21h
ret
major db 0
minor db 0
tone db 90h,60,64
release_note db 80h,60,0
inside db 'Windows 4.x / DOS 7.10 DOS session, 32-bit DPMI advertised.',13,10,'$'
wrong db 'Refused: Windows 4.x / DOS 7.10 DOS session required.',13,10,'$'
dpmi db 'Refused: no 32-bit DPMI host.',13,10,'$'
quiet db 'Passive check only. No audio ports accessed.',13,10,'$'
help db 'Usage: VMDOS [/SB or /MPU]',13,10,'$'
dsp db 'DSP reset AA at 220h, E1 version (hex) $'
crlf db 13,10,'$'
nosb db 'No complete DSP handshake at 220h.',13,10,'$'
accepted db '330h reset and UART acknowledged. Test note sent and released.',13,10,'$'
nompu db '330h handshake or send failed. Check for stuck sound.',13,10,'$'

%else
help db 'Usage: VMDOS [/SB or /MPU or /FM]',13,10,'
dsp db 'DSP reset AA at 220h, E1 version (hex) $'
crlf db 13,10,'$'
nosb db 'No complete DSP handshake at 220h.',13,10,'$'
accepted db '330h reset and UART acknowledged. Test note sent and released.',13,10,'$'
nompu db '330h handshake or send failed. Check for stuck sound.',13,10,'$'

read_only db 'Read sweep only. No port writes.',13,10,'push ax
shr al,4
call nibble
pop ax
nibble:
and al,15
add al,'0'
cmp al,'9'
jbe .write
add al,7
.write:
mov dl,al
mov ah,2
int 21h
ret
success:
call print
mov ax,4c00h
int 21h
fail:
call print
mov ax,4c01h
int 21h
print:
mov ah,9
int 21h
ret
major db 0
minor db 0
tone db 90h,60,64
release_note db 80h,60,0
inside db 'Windows 4.x / DOS 7.10 DOS session, 32-bit DPMI advertised.',13,10,'$'
wrong db 'Refused: Windows 4.x / DOS 7.10 DOS session required.',13,10,'$'
dpmi db 'Refused: no 32-bit DPMI host.',13,10,'$'
quiet db 'Passive check only. No audio ports accessed.',13,10,'$'
help db 'Usage: VMDOS [/SB or /MPU]',13,10,'$'
dsp db 'DSP reset AA at 220h, E1 version (hex) $'
crlf db 13,10,'$'
nosb db 'No complete DSP handshake at 220h.',13,10,'$'
accepted db '330h reset and UART acknowledged. Test note sent and released.',13,10,'$'
nompu db '330h handshake or send failed. Check for stuck sound.',13,10,'$'

raw db 'Timer s1/s2 raw: push ax
shr al,4
call nibble
pop ax
nibble:
and al,15
add al,'0'
cmp al,'9'
jbe .write
add al,7
.write:
mov dl,al
mov ah,2
int 21h
ret
success:
call print
mov ax,4c00h
int 21h
fail:
call print
mov ax,4c01h
int 21h
print:
mov ah,9
int 21h
ret
major db 0
minor db 0
tone db 90h,60,64
release_note db 80h,60,0
inside db 'Windows 4.x / DOS 7.10 DOS session, 32-bit DPMI advertised.',13,10,'$'
wrong db 'Refused: Windows 4.x / DOS 7.10 DOS session required.',13,10,'$'
dpmi db 'Refused: no 32-bit DPMI host.',13,10,'$'
quiet db 'Passive check only. No audio ports accessed.',13,10,'$'
help db 'Usage: VMDOS [/SB or /MPU]',13,10,'$'
dsp db 'DSP reset AA at 220h, E1 version (hex) $'
crlf db 13,10,'$'
nosb db 'No complete DSP handshake at 220h.',13,10,'$'
accepted db '330h reset and UART acknowledged. Test note sent and released.',13,10,'$'
nompu db '330h handshake or send failed. Check for stuck sound.',13,10,'$'

masked db '  masked E0h: push ax
shr al,4
call nibble
pop ax
nibble:
and al,15
add al,'0'
cmp al,'9'
jbe .write
add al,7
.write:
mov dl,al
mov ah,2
int 21h
ret
success:
call print
mov ax,4c00h
int 21h
fail:
call print
mov ax,4c01h
int 21h
print:
mov ah,9
int 21h
ret
major db 0
minor db 0
tone db 90h,60,64
release_note db 80h,60,0
inside db 'Windows 4.x / DOS 7.10 DOS session, 32-bit DPMI advertised.',13,10,'$'
wrong db 'Refused: Windows 4.x / DOS 7.10 DOS session required.',13,10,'$'
dpmi db 'Refused: no 32-bit DPMI host.',13,10,'$'
quiet db 'Passive check only. No audio ports accessed.',13,10,'$'
help db 'Usage: VMDOS [/SB or /MPU]',13,10,'$'
dsp db 'DSP reset AA at 220h, E1 version (hex) $'
crlf db 13,10,'$'
nosb db 'No complete DSP handshake at 220h.',13,10,'$'
accepted db '330h reset and UART acknowledged. Test note sent and released.',13,10,'$'
nompu db '330h handshake or send failed. Check for stuck sound.',13,10,'$'

match db 'OPL timer signature detected. Playback untested.',13,10,'push ax
shr al,4
call nibble
pop ax
nibble:
and al,15
add al,'0'
cmp al,'9'
jbe .write
add al,7
.write:
mov dl,al
mov ah,2
int 21h
ret
success:
call print
mov ax,4c00h
int 21h
fail:
call print
mov ax,4c01h
int 21h
print:
mov ah,9
int 21h
ret
major db 0
minor db 0
tone db 90h,60,64
release_note db 80h,60,0
inside db 'Windows 4.x / DOS 7.10 DOS session, 32-bit DPMI advertised.',13,10,'$'
wrong db 'Refused: Windows 4.x / DOS 7.10 DOS session required.',13,10,'$'
dpmi db 'Refused: no 32-bit DPMI host.',13,10,'$'
quiet db 'Passive check only. No audio ports accessed.',13,10,'$'
help db 'Usage: VMDOS [/SB or /MPU]',13,10,'$'
dsp db 'DSP reset AA at 220h, E1 version (hex) $'
crlf db 13,10,'$'
nosb db 'No complete DSP handshake at 220h.',13,10,'$'
accepted db '330h reset and UART acknowledged. Test note sent and released.',13,10,'$'
nompu db '330h handshake or send failed. Check for stuck sound.',13,10,'$'

miss db 'No standard OPL timer signature. Port ownership unknown.',13,10,'push ax
shr al,4
call nibble
pop ax
nibble:
and al,15
add al,'0'
cmp al,'9'
jbe .write
add al,7
.write:
mov dl,al
mov ah,2
int 21h
ret
success:
call print
mov ax,4c00h
int 21h
fail:
call print
mov ax,4c01h
int 21h
print:
mov ah,9
int 21h
ret
major db 0
minor db 0
tone db 90h,60,64
release_note db 80h,60,0
inside db 'Windows 4.x / DOS 7.10 DOS session, 32-bit DPMI advertised.',13,10,'$'
wrong db 'Refused: Windows 4.x / DOS 7.10 DOS session required.',13,10,'$'
dpmi db 'Refused: no 32-bit DPMI host.',13,10,'$'
quiet db 'Passive check only. No audio ports accessed.',13,10,'$'
help db 'Usage: VMDOS [/SB or /MPU]',13,10,'$'
dsp db 'DSP reset AA at 220h, E1 version (hex) $'
crlf db 13,10,'$'
nosb db 'No complete DSP handshake at 220h.',13,10,'$'
accepted db '330h reset and UART acknowledged. Test note sent and released.',13,10,'$'
nompu db '330h handshake or send failed. Check for stuck sound.',13,10,'$'


hex:
push ax
shr al,4
call nibble
pop ax
nibble:
and al,15
add al,'0'
cmp al,'9'
jbe .write
add al,7
.write:
mov dl,al
mov ah,2
int 21h
ret
success:
call print
mov ax,4c00h
int 21h
fail:
call print
mov ax,4c01h
int 21h
print:
mov ah,9
int 21h
ret
major db 0
minor db 0
tone db 90h,60,64
release_note db 80h,60,0
inside db 'Windows 4.x / DOS 7.10 DOS session, 32-bit DPMI advertised.',13,10,'$'
wrong db 'Refused: Windows 4.x / DOS 7.10 DOS session required.',13,10,'$'
dpmi db 'Refused: no 32-bit DPMI host.',13,10,'$'
quiet db 'Passive check only. No audio ports accessed.',13,10,'$'
help db 'Usage: VMDOS [/SB or /MPU]',13,10,'$'
dsp db 'DSP reset AA at 220h, E1 version (hex) $'
crlf db 13,10,'$'
nosb db 'No complete DSP handshake at 220h.',13,10,'$'
accepted db '330h reset and UART acknowledged. Test note sent and released.',13,10,'$'
nompu db '330h handshake or send failed. Check for stuck sound.',13,10,'$'

%endif
dsp db 'DSP reset AA at 220h, E1 version (hex) $'
crlf db 13,10,'$'
nosb db 'No complete DSP handshake at 220h.',13,10,'$'
accepted db '330h reset and UART acknowledged. Test note sent and released.',13,10,'$'
nompu db '330h handshake or send failed. Check for stuck sound.',13,10,'$'

read_only db 'Read sweep only. No port writes.',13,10,'push ax
shr al,4
call nibble
pop ax
nibble:
and al,15
add al,'0'
cmp al,'9'
jbe .write
add al,7
.write:
mov dl,al
mov ah,2
int 21h
ret
success:
call print
mov ax,4c00h
int 21h
fail:
call print
mov ax,4c01h
int 21h
print:
mov ah,9
int 21h
ret
major db 0
minor db 0
tone db 90h,60,64
release_note db 80h,60,0
inside db 'Windows 4.x / DOS 7.10 DOS session, 32-bit DPMI advertised.',13,10,'$'
wrong db 'Refused: Windows 4.x / DOS 7.10 DOS session required.',13,10,'$'
dpmi db 'Refused: no 32-bit DPMI host.',13,10,'$'
quiet db 'Passive check only. No audio ports accessed.',13,10,'$'
help db 'Usage: VMDOS [/SB or /MPU]',13,10,'$'
dsp db 'DSP reset AA at 220h, E1 version (hex) $'
crlf db 13,10,'$'
nosb db 'No complete DSP handshake at 220h.',13,10,'$'
accepted db '330h reset and UART acknowledged. Test note sent and released.',13,10,'$'
nompu db '330h handshake or send failed. Check for stuck sound.',13,10,'$'

raw db 'Timer s1/s2 raw: push ax
shr al,4
call nibble
pop ax
nibble:
and al,15
add al,'0'
cmp al,'9'
jbe .write
add al,7
.write:
mov dl,al
mov ah,2
int 21h
ret
success:
call print
mov ax,4c00h
int 21h
fail:
call print
mov ax,4c01h
int 21h
print:
mov ah,9
int 21h
ret
major db 0
minor db 0
tone db 90h,60,64
release_note db 80h,60,0
inside db 'Windows 4.x / DOS 7.10 DOS session, 32-bit DPMI advertised.',13,10,'$'
wrong db 'Refused: Windows 4.x / DOS 7.10 DOS session required.',13,10,'$'
dpmi db 'Refused: no 32-bit DPMI host.',13,10,'$'
quiet db 'Passive check only. No audio ports accessed.',13,10,'$'
help db 'Usage: VMDOS [/SB or /MPU]',13,10,'$'
dsp db 'DSP reset AA at 220h, E1 version (hex) $'
crlf db 13,10,'$'
nosb db 'No complete DSP handshake at 220h.',13,10,'$'
accepted db '330h reset and UART acknowledged. Test note sent and released.',13,10,'$'
nompu db '330h handshake or send failed. Check for stuck sound.',13,10,'$'

masked db '  masked E0h: push ax
shr al,4
call nibble
pop ax
nibble:
and al,15
add al,'0'
cmp al,'9'
jbe .write
add al,7
.write:
mov dl,al
mov ah,2
int 21h
ret
success:
call print
mov ax,4c00h
int 21h
fail:
call print
mov ax,4c01h
int 21h
print:
mov ah,9
int 21h
ret
major db 0
minor db 0
tone db 90h,60,64
release_note db 80h,60,0
inside db 'Windows 4.x / DOS 7.10 DOS session, 32-bit DPMI advertised.',13,10,'$'
wrong db 'Refused: Windows 4.x / DOS 7.10 DOS session required.',13,10,'$'
dpmi db 'Refused: no 32-bit DPMI host.',13,10,'$'
quiet db 'Passive check only. No audio ports accessed.',13,10,'$'
help db 'Usage: VMDOS [/SB or /MPU]',13,10,'$'
dsp db 'DSP reset AA at 220h, E1 version (hex) $'
crlf db 13,10,'$'
nosb db 'No complete DSP handshake at 220h.',13,10,'$'
accepted db '330h reset and UART acknowledged. Test note sent and released.',13,10,'$'
nompu db '330h handshake or send failed. Check for stuck sound.',13,10,'$'

match db 'OPL timer signature detected. Playback untested.',13,10,'push ax
shr al,4
call nibble
pop ax
nibble:
and al,15
add al,'0'
cmp al,'9'
jbe .write
add al,7
.write:
mov dl,al
mov ah,2
int 21h
ret
success:
call print
mov ax,4c00h
int 21h
fail:
call print
mov ax,4c01h
int 21h
print:
mov ah,9
int 21h
ret
major db 0
minor db 0
tone db 90h,60,64
release_note db 80h,60,0
inside db 'Windows 4.x / DOS 7.10 DOS session, 32-bit DPMI advertised.',13,10,'$'
wrong db 'Refused: Windows 4.x / DOS 7.10 DOS session required.',13,10,'$'
dpmi db 'Refused: no 32-bit DPMI host.',13,10,'$'
quiet db 'Passive check only. No audio ports accessed.',13,10,'$'
help db 'Usage: VMDOS [/SB or /MPU]',13,10,'$'
dsp db 'DSP reset AA at 220h, E1 version (hex) $'
crlf db 13,10,'$'
nosb db 'No complete DSP handshake at 220h.',13,10,'$'
accepted db '330h reset and UART acknowledged. Test note sent and released.',13,10,'$'
nompu db '330h handshake or send failed. Check for stuck sound.',13,10,'$'

miss db 'No standard OPL timer signature. Port ownership unknown.',13,10,'push ax
shr al,4
call nibble
pop ax
nibble:
and al,15
add al,'0'
cmp al,'9'
jbe .write
add al,7
.write:
mov dl,al
mov ah,2
int 21h
ret
success:
call print
mov ax,4c00h
int 21h
fail:
call print
mov ax,4c01h
int 21h
print:
mov ah,9
int 21h
ret
major db 0
minor db 0
tone db 90h,60,64
release_note db 80h,60,0
inside db 'Windows 4.x / DOS 7.10 DOS session, 32-bit DPMI advertised.',13,10,'$'
wrong db 'Refused: Windows 4.x / DOS 7.10 DOS session required.',13,10,'$'
dpmi db 'Refused: no 32-bit DPMI host.',13,10,'$'
quiet db 'Passive check only. No audio ports accessed.',13,10,'$'
help db 'Usage: VMDOS [/SB or /MPU]',13,10,'$'
dsp db 'DSP reset AA at 220h, E1 version (hex) $'
crlf db 13,10,'$'
nosb db 'No complete DSP handshake at 220h.',13,10,'$'
accepted db '330h reset and UART acknowledged. Test note sent and released.',13,10,'$'
nompu db '330h handshake or send failed. Check for stuck sound.',13,10,'$'


hex:
push ax
shr al,4
call nibble
pop ax
nibble:
and al,15
add al,'0'
cmp al,'9'
jbe .write
add al,7
.write:
mov dl,al
mov ah,2
int 21h
ret
success:
call print
mov ax,4c00h
int 21h
fail:
call print
mov ax,4c01h
int 21h
print:
mov ah,9
int 21h
ret
major db 0
minor db 0
tone db 90h,60,64
release_note db 80h,60,0
inside db 'Windows 4.x / DOS 7.10 DOS session, 32-bit DPMI advertised.',13,10,'$'
wrong db 'Refused: Windows 4.x / DOS 7.10 DOS session required.',13,10,'$'
dpmi db 'Refused: no 32-bit DPMI host.',13,10,'$'
quiet db 'Passive check only. No audio ports accessed.',13,10,'$'
help db 'Usage: VMDOS [/SB or /MPU]',13,10,'$'
dsp db 'DSP reset AA at 220h, E1 version (hex) $'
crlf db 13,10,'$'
nosb db 'No complete DSP handshake at 220h.',13,10,'$'
accepted db '330h reset and UART acknowledged. Test note sent and released.',13,10,'$'
nompu db '330h handshake or send failed. Check for stuck sound.',13,10,'$'
