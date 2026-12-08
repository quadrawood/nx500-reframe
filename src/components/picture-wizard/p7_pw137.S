#include "p7_lut137.h"
#ifdef NX500_PW_CAP_SAFE
#include "cap147_contract.h"
#endif
.syntax unified
.arm
.section .pw_start,"ax",%progbits

.global nx500_pw_profile
nx500_pw_profile:
#ifdef NX500_PW_REGISTER_TABLES
    push {r4-r8, lr}
#else
    push {r4, lr}
#endif
    sub sp, sp, #8
    bl .Ltarget
    str r0, [sp]
    mov r0, #0xda
    bl nx500_pw_get
    mov r3, #0
    cmp r0, #13
    adr ip, .Lmap
    ldrbls r3, [ip, r0]
    orrls r3, r3, #0x140000
    str r3, [sp, #4]
    b stock_first_send
.Lmap:
    .byte 0,0,8,1,2,3,4,5,6,7,9,10,11,12
.balign 4
.Lpublish:
#ifdef NX500_PW_CAP_SAFE
    b .Lreturn
#elif defined(NX500_PW_REGISTER_TABLES)
    b nx500_pw_publish_tables
#else
    cmp r0, #0
    ldreq r1, [sp]
    movne r1, #0
    add r3, r3, #64
    str r1, [r3]
    mcr p15, 0, r3, c7, c10, 1
    dsb sy
#endif
.Lreturn:
    add sp, sp, #8
#ifdef NX500_PW_REGISTER_TABLES
    pop {r4-r8, pc}
#else
    pop {r4, pc}
#endif

#ifdef NX500_PW_CAP_SAFE
    .org 0x58
    .word 0, NX500_CAP_SIGNATURE
#endif

.section .pw_get,"ax",%progbits
/* Only the nine calls in the OEM PW parameter dispatch use this adapter.
 * On this thread, set the neutral color parameters for the two replaced
 * styles. The saved PW values and other CBackend users still use stock_get. */
.global nx500_pw_get
nx500_pw_get:
    ldr ip, [sp]
    cmp ip, #0
    beq stock_get
#ifdef NX500_PW_NEUTRAL_RGB
    /* This adapter's nine pinned callers use slots 0xda through 0xe2.
     * Samsung stores unity RGB gain as 100, and the four sliders as 10. */
    sub r0, r0, #0xda
    adr ip, .Lneutral_profile
    ldrb r0, [ip, r0]
    bx lr
.Lneutral_profile:
    .byte 1,0,100,100,100,10,10,10,10
.balign 4
#else
    cmp r0, #0xda
    moveq r0, #1
    bxeq lr
    cmp r0, #0xdf
    movlo r0, #0
    movhs r0, #10
    bx lr
#endif

#ifdef NX500_PW_OEM_COLOR_SPACE
#ifdef NX500_PW_CAP_SAFE
.global nx500_cap_profile_target
nx500_cap_profile_target:
#endif
.Ltarget:
    adr ip, .Ltarget_thumb + 1
    bx ip
.thumb
.Ltarget_thumb:
    ldr r1, .Lbox
    mcr p15, 0, r1, c7, c6, 1
    dsb sy
    ldr r2, [r1]
#ifdef NX500_PW_CAP_SAFE
    cbz r2, .Ltarget_denied
    ldr r3, .Lsubmit_marker
    ldr r2, [r3]
    ldr r3, .Lsubmit_signature
    cmp r2,r3
    bne .Ltarget_denied
#else
    ldr r3, .Lmagic
    cmp r2, r3
    bne .Ltarget_denied
#ifdef NX500_PW_BANK_143
    ldr r2, [r1, #4]
    ldr r3, .Lstaged
    cmp r2, r3
    bne .Ltarget_denied
#endif
#endif

    /* The stock View path gets a DataPocket and calls 0x800f1a80.
     * This invokes the native USERDATA_COLORSPACE accessor for key 0x32. */
    ldr r0, .Lpocket
    ldr r0, [r0]
    cbz r0, .Ltarget_denied
    ldrb.w r1, [r0, #0x3a]
    cbnz r1, .Ltarget_denied
    ldr r1, [r0, #0x1c]
    cbz r1, .Ltarget_denied
    ldr r1, [r1, #4]
    cbz r1, .Ltarget_denied
    push {r4, lr}
    blx stock_color_space
    pop.w {r4, lr}
    cbnz r0, .Ltarget_denied

    ldr r3, .Lshared_style
    ldr r3, [r3]
#ifdef NX500_PW_CAP_SAFE
    mov r0, r3
    b.w nx500_cap_target
#else
    subs r2, r3, #2
#ifdef NX500_PW_BANK_143
    cmp r2, #(PW137_MAP_COUNT - 1)
#else
    cmp r2, #1
#endif
    it ls
    movls r0, r3
    bx lr
#endif
.Ltarget_denied:
    movs r0, #0
    bx lr
.balign 4
.arm
#else
.Ltarget:
    mov r0, #0
    ldr r1, .Lbox
    mcr p15, 0, r1, c7, c6, 1
    dsb sy
    ldr r2, [r1]
    ldr r3, .Lmagic
    cmp r2, r3
    bxne lr
    ldr r3, .Lpocket
    ldr r3, [r3]
    cmp r3, #0
    bxeq lr
    ldrb r2, [r3, #0x3a]
    ldr r3, [r3, #0x58]
    orrs r2, r2, r3
    bxne lr
    ldr r3, .Lshared_style
    ldr r3, [r3]
    sub r2, r3, #2
    cmp r2, #1
    movls r0, r3
    bx lr
#endif

.global nx500_pw_profile_done
nx500_pw_profile_done:
#ifdef NX500_PW_CAP_SAFE
    b .Lreturn
.Lbox: .word NX500_CAP_CTL
.Lsubmit_marker: .word 0x8017933c
.Lsubmit_signature: .word NX500_CAP_SIGNATURE
#else
    /* The return address at the final send already belongs to this function.
     * Publish only after the same OEM sender has applied the seven values. */
    ldr r3, .Lbox
    mcr p15, 0, r3, c7, c6, 1
    dsb sy
#ifndef NX500_PW_RETAIN_BANK
    ldr r2, [r3, #4]
    ldr ip, .Lstaged
    cmp r2, ip
    bne .Lreturn
#endif
    b .Lpublish
.Lbox: .word PW137_MAILBOX
.Lmagic: .word PW137_ENABLED
#endif
.Lpocket: .word 0x8142af70
.Lshared_style: .word 0x85440170
#ifndef NX500_PW_CAP_SAFE
.Lstaged: .word PW137_STAGED
#endif

#ifdef NX500_PW_REGISTER_TABLES
.section .pw_dispatch,"ax",%progbits
.arm
/* Factor the original RGB and scalar sends to make space on this same page. */
    mov r5, #0
.Lrgb:
    add r0, r5, #0xdc
    bl nx500_pw_get
    cmp r0, #0
    movwmi r3, #0xff
    movtmi r3, #0x0800
    bmi .Lrgb_send
    movw r3, #0x851f
    movt r3, #0x51eb
    rsb r0, r0, r0, lsl #8
    smull r2, r3, r3, r0
    asr r0, r0, #31
    rsb r3, r0, r3, asr #6
    lsl r3, r3, #20
    orr r3, r3, #0xff
.Lrgb_send:
    str r3, [r4]
    bl stock_profile_context
    add r1, r5, #0x130
    mov r2, r4
    mov r3, #4
    bl stock_var_send
    add r5, r5, #1
    cmp r5, #3
    blo .Lrgb

    mov r5, #0
.Lscalar:
    add r0, r5, #0xdf
    bl nx500_pw_get
    cmp r0, #20
    ldrls ip, .Lscalar_table
    ldrls r3, [ip, r0, lsl #2]
    ldrhi r3, .Lscalar_neutral
    str r3, [r4]
    bl stock_profile_context
    adr r1, .Lscalar_ids
    ldr r1, [r1, r5, lsl #2]
    mov r2, r4
    mov r3, #4
    bl stock_var_send
    add r5, r5, #1
    cmp r5, #4
    blo .Lscalar
    b nx500_pw_profile_done
.Lscalar_ids: .word 0x133,0x10f,0x110,0x111
.Lscalar_table: .word 0x8056d848
.Lscalar_neutral: .word 0x000fd80a

#ifdef NX500_PW_CAP_SAFE
#include "p7_cap147_route.inc"
#else

/* Publish at the stock profile transition. Table contents are immutable
 * while a registered source can be in use; each pointer store is aligned. */
.global nx500_pw_publish_tables
nx500_pw_publish_tables:
    add ip, pc, #1
    bx ip
.thumb
    mov r8, r0
    cbnz r0, .Lrestore
    ldr r6, [sp]
    cbz r6, .Lrestore
#ifdef NX500_PW_RETAIN_BANK
    ldr r2, [r3, #4]
    ldr r0, .Lpublish_staged
    cmp r2, r0
    bne .Lrestore
#endif
    ldr r2, [r3]
    ldr r0, .Lpublish_enabled
    cmp r2, r0
    bne .Lrestore
    ldr r0, .Lpublish_positive
#ifdef NX500_PW_BANK_143
    subs r1, r6, #2
    movw r2, #PW137_STRIDE
    mla r0, r1, r2, r0
#else
    cmp r6, #3
    it eq
    addeq.w r0, r0, #0x5000
#endif
    mov r1, r0
    mov r2, r0
    mov r3, r0
    mov r4, r0
    mov r5, r0
    b .Lwrite_bv
.Lrestore:
    movs r6, #0
    adr r7, .Lfactory_luts
    ldm r7!, {r0-r5}
.Lwrite_bv:
    ldr.w ip, .Lsrgb_bv
    strd r0, r1, [ip]
    strd r2, r3, [ip, #0x18]
    strd r4, r5, [ip, #0x28]
    mcr p15, 0, ip, c7, c10, 1
    add.w ip, ip, #0x28
    mcr p15, 0, ip, c7, c10, 1
    cmp r6, #0
    it eq
    ldmeq r7!, {r0-r2}
    ldr.w ip, .Lsrgb_still
    stmia.w ip, {r0-r2}
    mcr p15, 0, ip, c7, c10, 1
    add.w ip, ip, #8
    mcr p15, 0, ip, c7, c10, 1
    it eq
    ldmeq r7!, {r0, r1}
    ldr r3, .Lsrgb_view
    str r0, [r3]
    str r1, [r3, #8]
    mcr p15, 0, r3, c7, c10, 1
    dsb sy
    ldr r3, .Lpublish_box
    adds r3, #64
    str r6, [r3]
    mcr p15, 0, r3, c7, c10, 1
    dsb sy
    mov r0, r8
    add sp, #8
    pop.w {r4-r8, pc}
.balign 4
.Lpublish_enabled: .word PW137_ENABLED
#ifdef NX500_PW_RETAIN_BANK
.Lpublish_staged: .word PW137_STAGED
#endif
.Lpublish_positive: .word PW137_POSITIVE
.Lpublish_box: .word PW137_MAILBOX
.Lsrgb_bv: .word 0x80382b00
.Lsrgb_still: .word 0x80382c5c
.Lsrgb_view: .word 0x803837f4
.Lfactory_luts:
    .word 0x8116c000,0x81175a00,0x81188e00,0x81101e00,0x81162600,0x8117f400
    .word 0x81119f00,0x81115200,0x8111ec00
    .word 0x81101e00,0x81115200
#endif
#endif
