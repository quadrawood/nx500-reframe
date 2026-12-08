.syntax unified
.arm

.section .choice_live,"ax",%progbits
.global nx500_choice_live
.type nx500_choice_live,%function
nx500_choice_live:
    bic r3, r0, #8
    cmp r3, #0x9d0
    beq boolean_choices
    sub r3, r0, #0xc8
    cmp r3, #0x240
    bls live_camera_choice
    sub r3, r0, #0x3e8
    cmp r3, #0xba
    bls stock_choice_misc
    sub r3, r0, #1
    cmp r3, #0x62
    bls stock_choice_general_live
    sub r3, r0, #0x9c0
    sub r3, r3, #4
    cmp r3, #0x3c
    bls stock_choice_extended_live
    mvn r0, #0
    bx lr
live_camera_choice:
    movw r3, #0x109
    cmp r0, r3
    bne stock_choice_camera_live
    push {r3, lr}
    bl stock_choice_camera_live
    b include_25k
.size nx500_choice_live, .-nx500_choice_live

/* These stock dispatches only call another selector and return its result. */
.section .choice_secondary,"ax",%progbits
.global nx500_choice_secondary
.type nx500_choice_secondary,%function
nx500_choice_secondary:
    sub r3, r0, #0xc8
    cmp r3, #0x240
    bls stock_choice_camera_secondary
    sub r3, r0, #0x3e8
    cmp r3, #0xba
    bls stock_choice_misc
    sub r3, r0, #1
    cmp r3, #0x62
    bls stock_choice_general_secondary
    mvn r0, #0
    bx lr
.size nx500_choice_secondary, .-nx500_choice_secondary

include_25k:
    tst r0, #2
    orrne r0, r0, #0x1000
    biceq r0, r0, #0x1000
    pop {r3, pc}

boolean_choices:
    mov r0, #3
    bx lr

.section .choice_default,"ax",%progbits
.global nx500_choice_default
.type nx500_choice_default,%function
nx500_choice_default:
    bic r3, r0, #8
    cmp r3, #0x9d0
    beq boolean_choices
    sub r3, r0, #0xc8
    cmp r3, #0x240
    bls default_camera_choice
    sub r3, r0, #1
    cmp r3, #0x62
    bls stock_choice_general_default
    mvn r0, #0
    bx lr
default_camera_choice:
    movw r3, #0x109
    cmp r0, r3
    bne stock_choice_camera_default
    push {r3, lr}
    bl stock_choice_camera_default
    b include_25k
.size nx500_choice_default, .-nx500_choice_default
