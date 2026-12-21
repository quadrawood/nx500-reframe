/* Reuse the entry event for the Fn panel to initialize the existing native
 * menu library even when Fn is the first menu opened after boot.
 * The replaced block formerly emitted a Smart Pro debug message.
 */
.syntax unified
.arm
.section .fn_bootstrap,"ax",%progbits
.global nx500_fn_bootstrap
.type nx500_fn_bootstrap,%function
nx500_fn_bootstrap:
    b smart_pro_continue

.global nx500_fn_prepare
.type nx500_fn_prepare,%function
nx500_fn_prepare:
    push {r4,lr}
    ldr r4, =native_menu_bootstrap
    ldr r0, [r4]
    ldr r1, =0xe30c3ff4
    cmp r0, r1
    bne fn_original
    ldr r0, [r4,#0x2c]
    ldr r1, =0xea00007b
    cmp r0, r1
    bne fn_original
    ldr r2, =native_menu_loader
    ldm r2, {r0,r1}
    ldr r2, =0xe28fc001
    cmp r0, r2
    ldreq r2, =0xe12fff1c
    cmpeq r1, r2
    blxeq r4
fn_original:
    pop {r4,lr}
    b stock_clear_translation
.ltorg
.size nx500_fn_prepare, .-nx500_fn_prepare
