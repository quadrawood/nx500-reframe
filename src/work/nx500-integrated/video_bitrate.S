.syntax unified
.arm

.section .video_bitrate,"ax",%progbits
.global nx500_video_bitrate
.type nx500_video_bitrate,%function
nx500_video_bitrate:
    push {r4, r5, lr}
    sub sp, sp, #0x14
    add ip, sp, #0x10
    stmdb ip, {r0-r3}
    cmp r0, #13
    beq mode_25k

    cmp r0, #14
    adr r5, stock_categories
    ldrbls r5, [r5, r0]
    movhi r5, #1
    ldr r0, [sp, #8]
    bl stock_quality
    mov r4, r0
    ldr r0, [sp, #12]
    bl stock_profile
    mov r3, r0
    mov r0, r5
    ldr r1, [sp, #4]
    mov r2, r4
    bl stock_encoder_bitrate
    b done

mode_25k:
    adr r0, rates
    cmp r2, #2
    movhi r2, #0
    ldr r0, [r0, r2, lsl #2]
done:
    add sp, sp, #0x14
    pop {r4, r5, pc}
stock_categories:
    .byte 8,7,4,4,4,4,3,3,3,1,1,1,1,6,4
.balign 4
rates:
    .word 12000000,24000000,30000000
.size nx500_video_bitrate, .-nx500_video_bitrate
