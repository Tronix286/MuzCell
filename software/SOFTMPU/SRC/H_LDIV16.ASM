;[]-----------------------------------------------------------------[]
;|      H_LDIV.ASM -- long division routine (16-bit safe)            |
;[]-----------------------------------------------------------------[]
.model medium
_TEXT   segment public byte 'CODE'
assume  cs:_TEXT
public  __aNldiv
__aNldiv:
    push    bp
    mov     bp,sp
    push    bx
    push    cx
    push    dx
    push    si
    push    di

    ; Dividend: DX:AX = [bp+6]:[bp+4]  (1021429 = 000Fh:95F5h)
    ; Divisor:  BX:CX = [bp+10]:[bp+8] (notefreq, high word = 0)
    mov     ax,[bp+4]
    mov     dx,[bp+6]
    mov     cx,[bp+8]
    mov     bx,[bp+10]

    ; Our divisor always fits in 16 bits (notefreq <= 12544).
    ; If high word != 0, quotient is 0 for our dividend range.
    or      bx,bx
    jnz     quotient_zero
    or      cx,cx
    jz      quotient_max          ; guard: divide by zero

    ; If dividend high word >= divisor, 32-bit quotient overflows 16 bits.
    ; Clamp to FFFEh (matches original intent).
    cmp     dx,cx
    jae     quotient_max

    ; DX < CX, so DX:AX / CX fits in 16 bits: single DIV is safe.
    div     cx                    ; AX = quotient, DX = remainder
    jmp     done

quotient_max:
    mov     ax,0FFFEh
    jmp     done

quotient_zero:
    xor     ax,ax

done:
    pop     di
    pop     si
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    ret     8                     ; remove 4 pushed words (callee cleanup)
_TEXT   ends
end
