.syntax unified
.arm

.section .focus_restore,"ax",%progbits
.global nx500_focus_restore
nx500_focus_restore:
    adr ip, keys_thumb + 1
    bx ip

.thumb
keys_thumb:
    cmp r2, #8
    bne key_s2
    cmp r3, #1
    bne release_s1
    bl shutter_kick_thumb
    movs r1, #1
    b shutter
release_s1:
    cmp r3, #2
    bne done
    movs r0, #0xe3
    blx stock_get
    cmp r0, #1
    bne release_attribute
    movs r0, #5
    blx stock_check_activity
    cbz r0, release_attribute
    movs r0, #0xfa
    blx stock_get
    cmp r0, #1
    bgt done
release_attribute:
    movs r1, #0
    b shutter
key_s2:
    cmp r2, #9
    bne key_other
    cmp r3, #1
    beq full_attribute
    cmp r3, #2
    bne done
    movs r1, #1
    b shutter
full_attribute:
    movs r1, #2
shutter:
    movs r0, #0x37
    blx stock_camera_attribute
    b done
key_other:
    cmp r2, #0x25
    bne done
    cmp r3, #1
    beq other_push
    cmp r3, #2
    bne done
    movs r1, #0
    b other_attribute
other_push:
    movs r1, #1
other_attribute:
    movs r0, #0x38
    blx stock_camera_attribute
done:
    ldr r3, =0x26c2e4
    bx r3

/* Callable both from half-press and the live-view transition. */
.org 0x74
.arm
.global nx500_shutter_kick
nx500_shutter_kick:
    adr ip, shutter_kick_thumb + 1
    bx ip
.thumb
shutter_kick_thumb:
    ldr r3, =0x47cff0
    ldm r3, {r0,r2}
    subs r0, #28
    cmp r0, #2
    bls active_shutter_menu
    adds r0, #4
    bne kick_return
    ldr r3, =nx500_restore_silent
    ldm r3, {r0,r1}
    ldr r2, =0xe92d4010
    cmp r0, r2
    bne kick_return
    ldr r2, =0xe3a01000
    cmp r1, r2
    bne kick_return
    bx r3
active_shutter_menu:
    cbz r2, kick_return
    ldr.w r0, [r2,#0x610]
    ldr r1, =0x4e583230
    cmp r0,r1
    bne kick_return
    ldr.w r3, [r2,#0x614]
    cbz r3,kick_return
    movw r0, #0x9d8
    movs r1, #2
    bx r3
kick_return:
    bx lr
.balign 4
.ltorg
