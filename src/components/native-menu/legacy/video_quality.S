.syntax unified
.arm

.section .video_quality,"ax",%progbits
.global nx500_video_quality
.type nx500_video_quality,%function
nx500_video_quality:
    adr ip, quality_thumb + 1
    bx ip

.thumb
quality_thumb:
    movw r0, #0x10a
    mov.w r1, #-1
    blx stock_reset_choices
    movs r0, #0
    blx stock_controller_state
    mov r4, r0
    movw r0, #0x7d1
    blx stock_get
    cmp r0, #1
    bne check_size
    cmp r4, #0x21
    bne check_size
    movw r0, #0x10a
    mov.w r1, #-1
    blx stock_remove_choice
check_size:
    movw r0, #0x109
    blx stock_get
    cmp r0, #5
    ble finish
    cmp r0, #13
    beq finish
    movw r0, #0x10a
    movs r1, #2
    blx stock_remove_choice
finish:
    ldr r3, =0x4aee30
    ldr r0, [r3]
    ldr r3, =0x27c160
    bx r3
.balign 4
.ltorg
.size nx500_video_quality, .-nx500_video_quality
