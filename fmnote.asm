; FMNOTE.COM — minimal DOS-box AdLib single-note diagnostic (388h/389h).
; Matches fm_render.h tone(&chip, 0) so hardware runs can separate
; register-mapping faults from game timing/scheduling faults.
bits 16
org 0x100

start:
    cld
    mov ax, 0x1600
    int 0x2f
    and al, 0x7f
    cmp al, 4
    jb not_win

    mov dx, 0x388
    in al, dx
    test al, 0xe0
    jnz not_ready

    mov si, seq_on
    mov cx, seq_on_count
.write_on:
    lodsw
    call opl_write
    loop .write_on

    mov cx, 15                  ; ~820 ms at 18.2 Hz
    call wait_ticks

    mov ax, 0x11b0              ; reg 0xB0 = 0x11 (key off)
    call opl_write

    mov cx, 5                   ; ~275 ms release tail
    call wait_ticks

    mov dx, msg_ok
    mov ah, 9
    int 0x21
    mov ax, 0x4c00
    int 0x21

not_win:
    mov dx, msg_nowin
    jmp fail
not_ready:
    mov dx, msg_noready
fail:
    mov ah, 9
    int 0x21
    mov ax, 0x4c01
    int 0x21

; AL = register, AH = value
opl_write:
    push cx
    mov dx, 0x388
    out dx, al
    mov cx, 6
.d1:
    in al, dx
    loop .d1
    inc dx
    mov al, ah
    out dx, al
    dec dx
    mov cx, 35
.d2:
    in al, dx
    loop .d2
    pop cx
    ret

; CX = number of 18.2 Hz BIOS ticks to wait, yielding to Windows VM scheduler
wait_ticks:
    push es
    xor ax, ax
    mov es, ax
.next_tick:
    mov bx, [es:0x046c]
.spin:
    mov ax, 0x1680
    int 0x2f
    cmp bx, [es:0x046c]
    je .spin
    loop .next_tick
    pop es
    ret

seq_on:
    db 0x20, 0x21
    db 0x23, 0x21
    db 0x40, 0x20
    db 0x43, 0x0c
    db 0x60, 0xf0
    db 0x63, 0xf0
    db 0x80, 0x07
    db 0x83, 0x07
    db 0xc0, 0x30
    db 0xa0, 0x98
    db 0xb0, 0x31
seq_on_count equ ($ - seq_on) / 2

msg_ok:      db "FMNOTE: 1 voice played on 388h/389h.", 13, 10, "$"
msg_nowin:   db "FMNOTE: run inside a Windows 98 DOS session.", 13, 10, "$"
msg_noready: db "FMNOTE: OPL status not ready on 388h.", 13, 10, "$"
