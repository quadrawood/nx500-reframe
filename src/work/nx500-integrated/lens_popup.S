.syntax unified
.arm

.section .lens_popup,"ax",%progbits
.global nx500_lens_popup
.type nx500_lens_popup,%function
nx500_lens_popup:
    push {r4-r8, lr}
    adr ip, lens_filter + 1
    bx ip

.thumb
lens_filter:
    mov r4, r0
    mov r5, r1
    mov r6, r2
    mov r7, r3
    cmp r0, #12
    bne ordinary
    cmp r1, #90
    beq check_no_lens
    cmp r1, #98
    bne ordinary
check_no_lens:
    movw r0, #0x9d0
    blx stock_get
    cmp r0, #1
    beq suppress
ordinary:
    sub sp, #0x110
    mov r0, r4
    mov r1, r5
    mov r2, r6
    mov r3, r7
    blx stock_popup_context
    cbz r0, display
    cmp r4, #0x16
    beq display
    cmp r4, #0x10
    beq display
    cmp r4, #0xd
    bne log_popup
    cmp r5, #0x57
    beq display
log_popup:
    ldr r3, =0x39c000
    ldm r3!, {r0,r1}
    str r0, [sp, #0x10]
    strh r1, [sp, #0x14]
    add r0, sp, #0x16
    movs r1, #0
    movs r2, #0xfa
    blx stock_memset
    add.w r0, sp, #0x15
    movs r1, #0xf6
    ldr r2, =0x39c420
    mov r3, r4
    blx stock_snprintf
    add r0, sp, #0x10
    blx stock_strlen
    subs r0, #1
    add r2, sp, #0x10
    ldrb r3, [r2,r0]
    cmp r3, #10
    bne suffix
    movs r3, #0
    strb r3, [r2,r0]
suffix:
    add r4, sp, #0x10
    mov r0, r4
    blx stock_strlen
    mov r2, r0
    adds r1, r4, r0
    ldr r3, =0x36a7c0
    ldr r0, [r3]
    str r0, [r4,r2]
    ldrb r3, [r3, #4]
    strb r3, [r1, #4]
    ldr r3, =0x1b9e40
    bx r3
display:
    ldr r3, =0x1b9e7c
    bx r3
suppress:
    movs r0, #0
    pop.w {r4-r8, pc}
.balign 4
.ltorg
.size nx500_lens_popup, .-nx500_lens_popup
