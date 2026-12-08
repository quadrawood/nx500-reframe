/* Runs within the original picture profile page. Keep candidate addresses
 * out of the stock LUT registries so retained pages cannot republish them. */
.arm
.global nx500_cap_route
nx500_cap_route:
    add ip, pc, #1
    bx ip
.thumb
    cbnz r1, .Lcap_continue
    push {r0-r4,lr}
    ldr r3, .Lcap_native
    movs r2, #9
.Lcap_match:
    ldm r3!, {r4}
    cmp r4, r0
    beq .Lcap_select
    subs r2, #1
    bne .Lcap_match
    b .Lcap_finish
.Lcap_select:
    blx nx500_cap_profile_target
    cbz r0, .Lcap_finish
    str r0, [sp]
.Lcap_finish:
    pop.w {r0-r4,lr}
.Lcap_continue:
    ldr.w ip, .Lcap_submit_native
    bx ip
.balign 4
.Lcap_submit_native: .word 0x804a5c44
.Lcap_native: .word nx500_cap_native_tables

/* Validate the allocator head before dereferencing anything in the CAP pool.
 * The bank remains immutable while enabled and is retained until P7 resets. */
.thumb_func
nx500_cap_target:
    subs r0, #2
    cmp r0, #10
    bhi .Lcap_invalid
    push {r4-r7,lr}
    mov r7, r0
    ldr r3, .Lcap_control
    mcr p15, 0, r3, c7, c6, 1
    dsb sy
    ldr r4, [r3]
#if NX500_CAP_ROM
    ldr r0, .Lrom_base
    cmp r4,r0
    bne .Lcap_reject
#else
    ldr r0, .Lcap_low
    ldr r2, .Lcap_high
    cmp r4, r0
    blo .Lcap_reject
    cmp r4, r2
    bhi .Lcap_reject
    ubfx r1, r4, #0, #14
    cmp r1, #0
    bne .Lcap_reject
    ldr r1, .Lcap_root
    ldr r2, [r1]
    ldr r1, .Lcap_manager
    cmp r2, r1
    bne .Lcap_reject
    ldr r2, [r1,#0x78]
    cmp r4, r2
    blo .Lcap_reject
    ldr r2, .Lcap_bank_end
    ldr r2, [r2]
    subs.w r2, r2, #0x38000
    blo .Lcap_reject
    cmp r4, r2
    bhi .Lcap_reject
    subs r2, r4, r0
    add.w r1, r1, r2, lsr #10
    ldr r2, [r1,#0x108]
    uxtb r2, r2
    cmp r2, #0x23
    bne .Lcap_reject
    ldr r2, [r1,#0x10c]
    cmp r2, #NX500_CAP_BLOCKS
    bne .Lcap_reject
#endif
    movw r0, #NX500_CAP_STRIDE
    mla r4, r7, r0, r4
    add.w r0, r4, #NX500_CAP_TABLE
    mov r3, r4
.Lcap_translation:
    mcr p15, 0, r3, c7, c8, 0
    isb
    mrc p15, 0, r1, c7, c4, 0
    lsls r2, r1, #31
    bmi .Lcap_reject
    lsrs r1, #12
    cmp.w r1, r3, lsr #12
    bne .Lcap_reject
    add.w r3, r3, #0x1000
    cmp r3, r0
    blo .Lcap_translation
    mcr p15, 0, r0, c7, c6, 1
    dsb sy
    ldr r1, [r0]
    ldr r2, .Lcap_cookie
    eors r2, r4
    cmp r1, r2
    bne .Lcap_reject
    /* Invalidate only this firmware's own table lines and compare their
     * contents against the ROM manifest. No CAP bytes are written by P7. */
    mov r3, r4
.Lcap_invalidate:
    mcr p15, 0, r3, c7, c6, 1
    adds r3, #32
    cmp r3, r0
    blo .Lcap_invalidate
    dsb sy
    mov r3, r4
    ldr r1, .Lcap_hash_seed
    ldr r2, .Lcap_hash_prime
.Lcap_hash:
    ldm r3!, {r5}
    eors r1, r5
    muls r1, r2
    cmp r3, r0
    blo .Lcap_hash
    adr r2, .Lcap_hashes
    ldr.w r2, [r2,r7,lsl #2]
    cmp r1, r2
    bne .Lcap_reject
    mov r0, r4
    pop {r4-r7,pc}
.Lcap_reject:
    pop.w {r4-r7,lr}
.Lcap_invalid:
    movs r0, #0
    bx lr
.balign 4
.Lcap_control: .word NX500_CAP_CTL
#if NX500_CAP_ROM
.Lrom_base: .word NX500_ROM_BASE
#else
.Lcap_low: .word NX500_CAP_BASE
.Lcap_high: .word NX500_CAP_LAST
.Lcap_root: .word 0x817dc4bc
.Lcap_manager: .word 0x81dfc800
.Lcap_bank_end: .word 0x81eacda0
#endif
.Lcap_cookie: .word NX500_CAP_COOKIE
.Lcap_hash_seed: .word 0x811c9dc5
.Lcap_hash_prime: .word 0x01000193
.Lcap_hashes:
#include "cap147_table_hashes.inc"
.arm
