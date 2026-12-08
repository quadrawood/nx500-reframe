.syntax unified
.arm

.section .liveview_notice,"ax",%progbits
.global nx500_liveview_notice
.type nx500_liveview_notice,%function
nx500_liveview_notice:
    adr ip, lens_notice_thumb + 1
    bx ip

.thumb
lens_notice_thumb:
    /* Stock detach event updates state and delivers its regular notification. */
    movw r0, #0x27a
    movs r1, #1
    blx stock_set
    movs r3, #0
    str r3, [sp]
    movs r0, #0x64
    mov r1, r3
    mov r2, r3
    blx stock_popup
    blx stock_detach_state

    movw r0, #0x2c2
    blx stock_get
    cbnz r0, stock_liveview_tail
    movw r0, #0x9d0
    blx stock_get
    cmp r0, #1
    beq stock_liveview_tail
    movs r3, #0
    str r3, [sp]
    movs r0, #12
    movs r1, #90
    mov r2, r3
    blx stock_popup
stock_liveview_tail:
    adr r3, liveview_tail_arm
    bx r3

.org 0x50
liveview_tail_arm:
.size nx500_liveview_notice, .-nx500_liveview_notice
