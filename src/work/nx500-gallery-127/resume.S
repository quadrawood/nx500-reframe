.syntax unified
.arm

.section .resume_menu,"ax",%progbits
.global nx500_resume_menu
.type nx500_resume_menu,%function
nx500_resume_menu:
    /* The original onEnter prologue has already saved LR and allocated its frame. */
    ldr r4, =0x47cff0
    ldm r4, {r0, r1}
    cmp r0, #24
    bne resume_stock

    /* The restored page can run before a file-backed menu page is current. */
    ldr r0, =0x3214d8
    ldr r1, [r0]
    ldr r2, =0xe30c3ff4
    cmp r1, r2
    ldr r1, [r0, #44]
    ldreq r2, =0xea00007b
    cmpeq r1, r2
    bne resume_stock
    ldr r1, =0x32137c
    ldr r2, [r1, #8]
    ldr r3, =0xeb000053
    cmp r2, r3
    bne resume_stock

    ldr r0, =0x3214f4
    ldr r1, [r0]
    ldr r2, =0xe3080a58
    cmp r1, r2
    bne resume_stock
    bl nx500_load_retained
    /* 2 means the already retained DSO repaired its existing rows. */
    bic r0, r0, #2
    cmp r0, #0
    bne resume_stock
    ldm r4, {r0, r1}
    bic r0, r0, #1
    cmp r0, #26
    bne resume_stock
    ldr r0, =0x53c448
    cmp r1, r0
    beq resume_stock

    /* Use the same detach/delete sequence as an OEM language change. */
    mov r0, #0x5f0
    bl stock_detach
    bl stock_delete
    bl stock_set_menu_list

resume_stock:
    add r4, sp, #0x18
    b stock_resume
.ltorg
.size nx500_resume_menu, .-nx500_resume_menu
