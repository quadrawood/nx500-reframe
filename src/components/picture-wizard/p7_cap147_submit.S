#include "cap147_contract.h"
.syntax unified
.arm
.section .lut_submit,"ax",%progbits
.global nx500_lut_submit
nx500_lut_submit:
    cmp r0, #0
    mvneq r0, #0
    bxeq lr
    ldr ip, .Lcontract
    ldr r3, [ip, #4]
    ldr ip, .Lsignature
    cmp r3, ip
    beq nx500_cap_route
    b stock_lut_load
.Lcontract: .word NX500_CAP_CTL
.Lsignature: .word NX500_CAP_SIGNATURE
.global nx500_cap_native_tables
nx500_cap_native_tables:
    .word 0x81101e00,0x81115200,0x81119f00,0x8111ec00,0x8116c000
    .word 0x81175a00,0x81188e00,0x81162600,0x8117f400
