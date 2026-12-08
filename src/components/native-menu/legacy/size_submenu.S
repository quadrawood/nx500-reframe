.syntax unified
.arm

.section .size_submenu,"ax",%progbits
.global nx500_size_submenu
nx500_size_submenu:
    adr ip, submenu_thumb + 1
    bx ip

.thumb
submenu_thumb:
    ldr r1, [sp, #0x28]
    ldr.w sb, [r1, #8]
    movw r0, #0x109
    cmp sb, r0
    bne stock_rows
    ldr r0, =0x448000
    cmp r1, r0
    blo stock_rows
    ldr r0, =0x5bc614
    cmp r1, r0
    bhi stock_rows
    ldr r0, [r1, #12]
    subs r0, #12
    cmp r0, #1
    bhi stock_rows
    ldr r3, =0x47cff0
    ldm r3!, {r0,r4}
    cmp r0, #26
    bne stock_rows
    ldr.w r0, [r4, #0x610]
    ldr r3, =0x4e583230
    cmp r0, r3
    bne stock_rows
    movs r0, #0x1a
    blx stock_get
    cmp r0, #0
    ite eq
    addweq r2, r4, #0x7f4
    addwne r2, r4, #0x620
    ldr r1, [sp, #0x28]
    movs r0, #13
    str r0, [r1, #12]
    str r2, [r1, #16]
stock_rows:
    ldr r4, =0x534e2c
    ldr r1, [sp, #0x28]
    ldr r2, [r1, #16]
    str r2, [r4, #0x54]
    ldr r6, [r1, #12]
    mov r0, sb
    blx stock_get
    mov r5, r0
    mov r0, sb
    blx nx500_choice_live
    str r0, [sp, #0x1c]
    movw r0, #0x7d9
    blx stock_get
    mov r1, r0
    mov r0, sb
    blx nx500_choice_default
    movw r3, #0x109
    cmp sb, r3
    bne use_mask
    cmp r6, #13
    it eq
    orreq r0, r0, #0x1000
use_mask:
    str r0, [sp, #0x18]
    movw r3, #0x106
    cmp sb, r3
    bne log_start
    ldr r2, [r4, #0x54]
    ldr r3, =0x3dbde0
    str r3, [r2, #0x64]
    str r3, [r2, #0x60]
log_start:
    ldr r3, =0x006d5b1b
    str r3, [sp, #0x40]
    add r0, sp, #0x44
    movs r1, #0
    movs r2, #0xfc
    blx stock_memset
    ldr r0, [sp, #0x1c]
    blx stock_menu_mask_name
    mov r3, r0
    str r5, [sp]
    str.w sb, [sp, #4]
    add.w r0, sp, #0x43
    movs r1, #0xf8
    ldr r2, =0x4094f4
    blx stock_snprintf
    add r0, sp, #0x40
    blx stock_strlen
    subs r0, #1
    add r2, sp, #0x40
    ldrb r3, [r2,r0]
    cmp r3, #10
    bne log_suffix
    movs r3, #0
    strb r3, [r2,r0]
log_suffix:
    add r4, sp, #0x40
    mov r0, r4
    blx stock_strlen
    mov r2, r0
    adds r1, r4, r0
    ldr r3, =0x36a7c0
    ldr r0, [r3]
    str r0, [r4,r2]
    ldrb r3, [r3, #4]
    strb r3, [r1, #4]
    ldr r3, =0x4092c9
    str r3, [sp]
    ldr r3, =0x407fdc
    str r3, [sp, #4]
    movw r3, #0x5c9
    str r3, [sp, #8]
    str r4, [sp, #12]
    movs r0, #3
    movs r1, #4
    ldr r2, =0x3f4924
    ldr r3, =0x36a7d0
    blx stock_log
    ldr r3, =0x006d5b1b
    str r3, [sp, #0x40]
    add r0, sp, #0x44
    movs r1, #0
    movs r2, #0xfc
    blx stock_memset
    ldr r3, =0x32095c
    bx r3
.balign 4
.ltorg
