.syntax unified
.arm

.section .liveview_restore,"ax",%progbits
.global nx500_liveview_restore
nx500_liveview_restore:
    adr ip, liveview_thumb + 1
    bx ip

.thumb
liveview_thumb:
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
    add r7, sp, #0x10
    mov r0, r7
    blx stock_strlen
    mov r2, r0
    adds r1, r7, r0
    ldr r3, =0x36a7c0
    ldr r0, [r3]
    str r0, [r7,r2]
    ldrb r3, [r3, #4]
    strb r3, [r1, #4]
    ldr r3, =0x3c6a29
    str r3, [sp]
    ldr r3, =0x3c66a4
    str r3, [sp, #4]
    movw r3, #530
    str r3, [sp, #8]
    str r7, [sp, #12]
    movs r0, #3
    movs r1, #4
    ldr r2, =0x36cd6c
    ldr r3, =0x36a7d0
    blx stock_log

    str r6, [r5]
    ldr.w r3, [r8]
    cmp r6, #1
    bne leaving_liveview
    cbnz r3, done
    /* Original logs show INVALID -> LIVEVIEW on cold boot and fast start. */
    ldr r3, =nx500_restore_silent
    ldr r0, [r3]
    ldr r1, =0xe92d4010
    cmp r0, r1
    bne done
    ldr r0, [r3, #4]
    ldr r1, =0xe3a01000
    cmp r0, r1
    bne done
    blx r3
    b done
leaving_liveview:
    cmp r3, #1
    bne done
    blx stock_leave_liveview
done:
    ldr r3, =0x281cb4
    bx r3
.balign 4
.ltorg
