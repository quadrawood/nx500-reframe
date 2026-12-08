ENTRY(nx500_recover_entry)
SECTIONS
{
    .menu_loader 0x3216f8 : { KEEP(*(.entry)) *(.text .text.*) *(.rodata .rodata.*) }
    /DISCARD/ : { *(.ARM.exidx* .ARM.extab* .note* .comment) }
}
ASSERT(SIZEOF(.menu_loader) <= 0x1d4, "NX500 menu loader out of existing RX range")
