smart_pro_continue = 0x2c089c;
native_menu_bootstrap = 0x3214d8;
native_menu_loader = 0x3216f8;
stock_clear_translation = 0x0ad630;
SECTIONS {
    .fn_bootstrap 0x2c07c8 : { KEEP(*(.fn_bootstrap)) }
    /DISCARD/ : { *(.ARM.exidx* .comment .note*) }
}
ASSERT(ADDR(.fn_bootstrap) + SIZEOF(.fn_bootstrap) <= smart_pro_continue,
       "Fn bootstrap exceeds the stock diagnostic block")
