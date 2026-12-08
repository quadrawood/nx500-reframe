.syntax unified
.arm

.section .boot_ready,"ax",%progbits
.global nx500_boot_log
.type nx500_boot_log,%function
nx500_boot_log:
    adr ip, boot_log_thumb + 1
    bx ip

.thumb
boot_log_thumb:
    blx stock_boot_prepare
    blx stock_boot_capture
    ldr r4, =0x37f9c0
    ldr r3, =0x4abda8
    ldr r3, [r3]
    ldr r3, [r3, #0x7c]
    str r3, [sp]
    movs r0, #3
    movs r1, #4
    mov r2, r4
    ldr r3, =0x388428
    blx stock_log
    movw r0, #0x7d9
    blx stock_get
    mov r5, r0
    blx stock_boot_time
    mov r6, r0
    mov r0, r5
    blx stock_name_of_mode
    str r0, [sp]
    movs r0, #3
    movs r1, #4
    mov r2, r4
    ldr r3, =0x388450
    blx stock_log
    ldr r3, =0x49d0f4
    ldr r7, [r3]
    mov r0, r5
    blx stock_name_of_mode
    ldr r3, =0x431bde83
    umull r2, r3, r3, r6
    lsrs r3, #0x12
    ldr ip, =1000000
    str r4, [sp]
    str r0, [sp, #4]
    mov r0, r7
    ldr r1, =0x388474
    mov r2, r3
    mls r3, ip, r3, r6
    blx stock_boot_printf
    movw r0, #0x822
    movs r1, #1
    blx stock_set
    movs r0, #3
    movs r1, #4
    mov r2, r4
    ldr r3, =0x3884b0
    blx stock_log
    blx stock_boot_initialize
    movs r0, #1
    mov r1, r0
    movs r2, #0
    mov r3, r2
    blx stock_boot_initialize_state
    mov.w r0, #-1
    movs r1, #0
    blx stock_boot_initial_resolution
    movs r0, #0
    mov r1, r0
    blx stock_boot_pipeline
    ldr r3, =0x130600
    bx r3
.balign 4
.ltorg
.size nx500_boot_log, .-nx500_boot_log

.arm
.section .boot_tail,"ax",%progbits
.global nx500_boot_tail
.type nx500_boot_tail,%function
nx500_boot_tail:
    add sp, sp, #0x110
    b restore_tail_arm
.size nx500_boot_tail, .-nx500_boot_tail

.section .boot_restore_tail,"ax",%progbits
.arm
restore_tail_arm:
    adr ip, restore_tail + 1
    bx ip
.thumb
restore_tail:
    ldr r3, =nx500_restore_silent
    ldr r1, [r3]
    ldr r2, =0xe92d4010
    cmp r1, r2
    bne stock_return
    ldr r1, [r3, #4]
    ldr r2, =0xe3a01000
    cmp r1, r2
    bne stock_return
    blx r3
stock_return:
    pop.w {r4-r8, pc}
.balign 4
.ltorg
