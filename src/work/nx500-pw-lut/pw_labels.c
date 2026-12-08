/* 1.36 Picture Wizard view data. Call on the UI thread after the ISP commits. */
#include <stdint.h>

#ifndef NX500_PW_BANK_143
static const char positive[] = "理光正片";
static const char negative[] = "理光负片";
static const char pos_list[] = "list icon/picture_wizard/icon_pw_gr2.png";
static const char pos_list_b[] = "list icon/picture_wizard/icon_pw_gr2_b.png";
static const char neg_list[] = "list icon/picture_wizard/icon_pw_grneg.png";
static const char neg_list_b[] = "list icon/picture_wizard/icon_pw_grneg_b.png";
static const char pos_gadget[] = "08.hotkey/08_hotkey_pw_gr2.png";
static const char neg_gadget[] = "08.hotkey/08_hotkey_pw_grneg.png";
#endif

struct replacement {
    uint32_t address, original;
    const char *custom;
};

/* The labels and images are display-only fields. Row IDs and PW values stay intact. */
static const struct replacement display[] = {
#ifdef NX500_PW_BANK_143
#include "pw_labels143.h"
#else
    {0x47f8a0,0x404808,positive},
    {0x47f8a4,0x3d89fc,pos_list_b},
    {0x47f8b8,0x3d8a2c,pos_list},
    {0x47f8bc,0x3d8a2c,pos_list},
    {0x47f8c4,0x404ec4,negative},
    {0x47f8c8,0x3d8594,neg_list_b},
    {0x47f8dc,0x3d85c4,neg_list},
    {0x47f8e0,0x3d85c4,neg_list},
    {0x49562c,0x3e3f80,pos_gadget},
    {0x495634,0x404808,positive},
    {0x495648,0x3e3d88,neg_gadget},
    {0x495650,0x404ec4,negative},
#endif
};

#ifdef NX500_PW_BANK_143
/* Fn copies its original 276-byte rows into a working table on opening.
 * Only these four .rodata pages need a temporary private writable mapping.
 * The app's executable sections and saved snapshot are untouched. */
static int protect(uint32_t base, int permissions)
{
    register uint32_t r0 __asm__("r0")=base;
    register uint32_t r1 __asm__("r1")=0x2000;
    register int r2 __asm__("r2")=permissions;
    register unsigned r7 __asm__("r7")=125;
    __asm__ volatile("svc 0" : "+r"(r0) : "r"(r1),"r"(r2),"r"(r7) : "memory","cc");
    return (int)r0;
}
#endif

__attribute__((visibility("default"))) int nx500_pw_update_display(int enabled)
{
    if ((unsigned)enabled > 1u) return 0;
    for (unsigned i=0; i<sizeof display / sizeof *display; ++i) {
        const struct replacement *item = &display[i];
        const uint32_t current = *(const volatile uint32_t *)(uintptr_t)item->address;
        if (current != item->original && current != (uintptr_t)item->custom) return 0;
    }
#ifdef NX500_PW_BANK_143
    if (protect(0x414000,3)) return 0;
    if (protect(0x41f000,3)) {
        (void)protect(0x414000,5);
        return 0;
    }
#endif
    for (unsigned i=0; i<sizeof display / sizeof *display; ++i) {
        const struct replacement *item = &display[i];
        *(volatile uint32_t *)(uintptr_t)item->address = enabled ? (uintptr_t)item->custom : item->original;
    }
#ifdef NX500_PW_BANK_143
    const int restore_a=protect(0x414000,5);
    const int restore_b=protect(0x41f000,5);
    return !restore_a && !restore_b;
#else
    return 1;
#endif
}
