#include "camera_settings.h"
.syntax unified
.arm

.section .menu_switch,"ax",%progbits
.global nx500_menu_switch
.type nx500_menu_switch,%function
nx500_menu_switch:
    push {r4-r11, lr}
    sub sp, sp, #0x344

    bl ensure_native_rows
    movw r0, #0x7d9
    bl stock_get
    cmp r0, #47
    adr r3, mode_table
    addls r3, r3, r0, lsl #1
    ldrhls r1, [r3]
    movwhi r1, #0x1098
    tst r1, #0x8000
    movw r3, #0x1000
    movt r3, #0x32
    bicne r1, r1, #0x8000
    addne pc, r3, r1
    movw r3, #0xc7a0
    movt r3, #0x47
    movw r2, #0xc000
    movt r2, #0x47
    add r1, r2, r1
    movw r2, #0x4e48
    movt r2, #0x53
    str r1, [r2]
    mov r2, #4
    str r2, [r3]
    b stock_copy_tabs

narrow_tab:
    movw r0, #0x804
    bl stock_get
    cmp r0, #0
    movwne r1, #0xdbd8
    bne 2f
    movw r0, #0x825
    bl stock_get
    cmp r0, #1
    movweq r1, #0xdbfc
    movwne r1, #0xdc20
2:
    movt r1, #0x47
    movw r2, #0x4e48
    movt r2, #0x53
    str r1, [r2]
    movw r3, #0xc7a0
    movt r3, #0x47
    mov r2, #1
    str r2, [r3]
    b stock_copy_tabs

.balign 4
mode_table:
    .hword 0x0f78,0x1008,0x1008,0x1098,0x1128,0x1128,0x1a28,0x1098
    .hword 0x16c8,0x1908,0x15a8,0x15a8,0x1758,0x15a8,0x1878,0x15a8
    .hword 0x15a8,0x15a8,0x15a8,0x17e8,0x1638,0x1998,0x1098,0x1098
    .hword 0x1098,0x1098,0x1098,0x1a28,0x1ab8,0x1098,0x1248,0x88fc
    .hword 0x88fc,0x1b48,0x1098,0x1098,0x1098,0x1098,0x8548,0x1098
    .hword 0x8000|(narrow_tab-nx500_menu_switch+0x37c),0x1098,0x1098,0x1098,0x1098,0x1098,0x1098,0x11b8
module_path:
    .asciz "/usr/lib/libnx500_native_features.so"
.balign 4
silent_path:
    .asciz NX500_SHUTTER_FILE
.balign 4
ensure_native_rows:
    movw r3, #0xcff4
    movt r3, #0x47
    ldr r3, [r3]
    movw r2, #0xc448
    movt r2, #0x53
    cmp r3, r2
    bxne lr
    movw r0, #0x8a58
    movt r0, #0x44
    ldr r0, [r0]
    adr r1, module_path
    b nx500_load_native_rows
.size nx500_menu_switch, .-nx500_menu_switch

.section .menu_restore,"ax",%progbits
.global nx500_restore_silent
.type nx500_restore_silent,%function
nx500_restore_silent:
    push {r3,lr}
    mov r1, #0
    ldr r0, =silent_path
    bl stock_access
    cmp r0, #0
    bleq ensure_native_rows
    pop {r3,pc}
.ltorg
.size nx500_restore_silent, .-nx500_restore_silent
