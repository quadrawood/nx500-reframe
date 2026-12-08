OUTPUT_FORMAT("elf32-littlearm")
ENTRY(nx500_resume_menu)
nx500_load_122 = 0x3214d8;
stock_detach = 0xc2fa4;
stock_delete = 0x31f3cc;
stock_set_menu_list = 0x32137c;
stock_resume = 0x2ad950;
SECTIONS {
    .resume_menu 0x2ad878 : { KEEP(*(.resume_menu)) }
    /DISCARD/ : { *(.ARM.exidx*) *(.ARM.attributes) *(.comment) }
}
ASSERT(SIZEOF(.resume_menu) <= 0xd8, "menu entry exceeds the original logging block")
