.syntax unified
.arm
.section .entry,"ax",%progbits
.global nx500_recover_entry
.type nx500_recover_entry,%function
nx500_recover_entry:
    adr ip, thumb_jump + 1
    bx ip
.thumb
thumb_jump:
    push {r4-r7,lr}
    sub sp,#4
    cbz r0,refuse
    cbz r1,refuse
    mov r4,r1
    ldr r1,[r0]
    cmp r1,#1
    bne refuse
    ldr r1,[r0,#12]
    cbnz r1,refuse
    ldr r5,[r0,#4]
    movs r7,#192
    ldr r6,=0xae290
next:
    cbz r5,refuse
    ldr r0,[r5,#4]
    cbz r0,skip
    mov r1,r0
    movs r2,#192
basename:
    ldrb r3,[r1],#1
    cbz r3,compare_name
    cmp r3,#47
    it eq
    moveq r0,r1
    subs r2,#1
    bne basename
    b skip
compare_name:
    str r0,[sp]
    adr r1,libdl_versioned
    blx r6
    cbz r0,found
    ldr r0,[sp]
    adr r1,libdl_soname
    blx r6
    cbz r0,found
skip:
    ldr r5,[r5,#12]
    subs r7,#1
    bne next
refuse:
    movs r0,#0
    mvns r0,r0
done:
    add sp,#4
    pop {r4-r7,pc}
found:
    ldr r5,[r5]
    cmp r5,#0
    beq refuse
    lsls r0,r5,#20
    bne refuse
    ldr r0,[r5]
    ldr r1,=0x464c457f
    cmp r0,r1
    bne refuse
    ldr.w r0,[r5,#0xac8]
    ldr r1,=0xe59f305c
    cmp r0,r1
    bne refuse
    ldr.w r0,[r5,#0xbbc]
    ldr r1,=0xe59f308c
    cmp r0,r1
    bne refuse
    ldr.w r0,[r5,#0xb5c]
    ldr r1,=0xe92d4008
    cmp r0,r1
    bne refuse
    mov r0,r4
    bl install
    adds r1,r0,#3
    cmp r1,#1
    bhi done
    adr r0,alternate
    bl install
    adds r1,r0,#3
    cmp r1,#1
    bhi done
#ifdef NX500_STABLE_MENU_PATH
    adr r0,stable
    bl install
    adds r1,r0,#3
    cmp r1,#1
    bhi done
#endif
    adr r0,legacy
    bl install
    b done

install:
    push {r4,r6,lr}
    sub sp,#4
    movs r1,#2
    movw r2,#0xac8
    adds r2,r5
    blx r2
    cbz r0,no_file
    mov r4,r0
    adr r1,install_name
    movw r2,#0xbbc
    adds r2,r5
    blx r2
    cbz r0,no_symbol
    blx r0
    cbz r0,installed
    mov r6,r0
    b close_handle
no_symbol:
    movs r6,#2
    mvns r6,r6
close_handle:
    mov r0,r4
    movw r2,#0xb5c
    adds r2,r5
    blx r2
    mov r0,r6
    b installed
no_file:
    movs r0,#1
    mvns r0,r0
installed:
    add sp,#4
    pop {r4,r6,pc}

.balign 4
libdl_versioned: .asciz "libdl-2.13.so"
.balign 4
libdl_soname: .asciz "libdl.so.2"
.balign 4
install_name: .asciz "nx500_install_native_rows"
.balign 4
alternate: .asciz "/usr/lib/nx-menu.so"
.balign 4
#ifdef NX500_STABLE_MENU_PATH
stable: .asciz "/usr/lib/nx-base.so"
.balign 4
#endif
legacy: .asciz "/usr/lib/libnx500_124_native.so"
.ltorg
