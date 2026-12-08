stock_save = 0x804a5cf8;
stock_logger = 0x80173c88;
stock_log = 0x80173f34;
stock_get = 0x80063eb4;
stock_first_send = 0x80051b20;
stock_color_space = 0x800f1a80;
stock_profile_context = 0x800d69cc;
stock_var_send = 0x800d6b20;
stock_lut_load = 0x804a5c44;

SECTIONS
{
  .pw_start 0x80051ab8 : { *(.pw_start) }
  .pw_dispatch 0x80051b78 : { *(.pw_dispatch) }
  .pw_get 0x80051d7c : { *(.pw_get) }
  .lut_submit 0x80179314 : { *(.lut_submit) }
  /DISCARD/ : { *(.comment) *(.note*) *(.ARM.attributes) }
}

ASSERT(SIZEOF(.pw_start) <= 0x68, "overlaps stock profile application")
ASSERT(SIZEOF(.pw_dispatch) <= 0x204, "overlaps PW getter")
ASSERT(SIZEOF(.pw_get) <= 0xbc, "overlaps stock profile log literal")
ASSERT(SIZEOF(.lut_submit) <= 0xe0, "overlaps neighboring P7 function")
