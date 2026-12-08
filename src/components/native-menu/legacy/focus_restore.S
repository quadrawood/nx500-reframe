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
    bl first_half_press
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

first_half_press:
    push {r4,lr}
    ldr r4, =0x47cff0
    ldr r0, [r4]
    cmp r0, #26
    beq apply_saved
    ldr r3, =nx500_restore_silent
    ldr r0, [r3]
    ldr r1, =0xe92d4008
    cmp r0, r1
    bne return_to_keys
    ldr r0, [r3, #4]
    ldr r1, =0xe3a01000
    cmp r0, r1
    bne return_to_keys
    blx r3
    ldr r0, [r4]
    cmp r0, #26
    bne return_to_keys
apply_saved:
    ldr r2, [r4, #4]
    ldr r0, [r2, #0x610]
    ldr r1, =0x4e583230
    cmp r0, r1
    bne return_to_keys
    ldr r3, [r2, #0x614]
    movw r0, #0x9d8
    movs r1, #2
    blx r3
return_to_keys:
    pop {r4,pc}
.balign 4
.ltorg
