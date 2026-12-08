.syntax unified
.arm

.section .menu_commit,"ax",%progbits
.global nx500_menu_event
.type nx500_menu_event,%function
nx500_menu_event:
    push {r4-r7, lr}
    sub sp, sp, #0x124
    adr ip, commit_thumb + 1
    bx ip

.thumb
commit_thumb:
    ldm r0!, {r1-r4}
    add r0, sp, #0x110
    stmia r0!, {r1-r4}
    mov r3, r4
    ldr r4, [sp, #0x118]
    cmp r1, #5
    bne stock_event
    cmp r2, #2
    bne stock_event
    bic r0, r4, #8
    cmp.w r0, #0x9d0
    beq change_native_setting

stock_event:
    movs r6, #0
    cmp r1, #8
    bne standard_dispatch
    subs.w r2, r4, #0x48
    cmp r2, #4
    bls flagged
    cmp r4, #28
    bhi standard_dispatch
    movw r6, #0x0602
    movt r6, #0x1800
    lsrs r6, r4
    and r6, r6, #1
    b standard_dispatch
flagged:
    movs r6, #1
standard_dispatch:
    movw r0, #0x7d9
    blx stock_get
    subs r0, #0x22
    cmp r0, #14
    it hi
    movhi r0, #1
    adr r1, offsets
    ldrh r0, [r1, r0, lsl #1]
    adr r1, nx500_menu_event
    adds r0, r0, r1
    bx r0
change_native_setting:
    cmp r3, #1
    bhi commit_return
    mov r1, r3
    movw r2, #0xcff0
    movt r2, #0x47
    ldm r2!, {r0, r3}
    cmp r0, #26
    bne commit_return
    ldr r0, [r3, #0x610]
    ldr r2, =0x4e583230
    cmp r0, r2
    bne commit_return
    mov r2, r3
    ldr r3, [r3, #0x614]
    mov r0, r4
    blx r3
commit_return:
    ldr r0, =0x1b95c0
    bx r0

.balign 4
offsets:
    .hword 0x0578,0x0598,0x05a4,0x0598,0x00cc,0x05a4,0x0558,0x0598
    .hword 0x05a4,0x0568,0x0568,0x0598,0x0598,0x0598,0x05a4
.ltorg
.size nx500_menu_event, .-nx500_menu_event
