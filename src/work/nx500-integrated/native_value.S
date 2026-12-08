.syntax unified
.arm

.section .native_value,"ax",%progbits
.global nx500_get_value
.type nx500_get_value,%function
nx500_get_value:
    movw r3, #0x9d8
    cmp r0, r3
    beq silent_value
    sub r3, r0, #0xc8
    cmp r3, #0x240
    bls stock_value_camera
    sub r3, r0, #0x3e8
    cmp r3, #0xba
    bls stock_value_misc
    sub r3, r0, #1
    cmp r3, #0x62
    bls stock_value_general
    sub r3, r0, #0x7d0
    cmp r3, #0x6b
    bls stock_value_mode
    sub r3, r0, #0x9c0
    sub r3, r3, #4
    cmp r3, #0x3c
    bls stock_value_extended
    sub r3, r0, #0xc10
    sub r3, r3, #0xc
    cmp r3, #0x4c
    bls stock_value_playback
    mov r0, #0
    bx lr
silent_value:
    movw r3, #0xcff0
    movt r3, #0x47
    ldm r3, {r0, r1}
    cmp r0, #26
    ldreq r0, [r1, #0x60c]
    movne r0, #0
    bx lr
.size nx500_get_value, .-nx500_get_value
