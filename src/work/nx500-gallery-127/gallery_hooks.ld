ENTRY(nx500_menu_event)
stock_get = 0x1ff988;
stock_access = 0xac0e8;
stock_log = 0xad114;
stock_camera_attribute = 0x1e9d04;
stock_check_activity = 0x280154;
stock_set = 0x1ffaec;
stock_value_camera = 0x281f80;
stock_value_misc = 0x2006f8;
stock_value_general = 0x289e44;
stock_value_mode = 0x1fe21c;
stock_value_extended = 0x28833c;
stock_value_playback = 0x1fad94;
stock_popup_context = 0x12d6f0;
stock_memset = 0xac8bc;
stock_snprintf = 0xae188;
stock_strlen = 0xac478;
stock_copy_tabs = 0x321a1c;
stock_menu_mask_name = 0x2ff384;
stock_quality = 0x1d9778;
stock_profile = 0x1d9730;
stock_encoder_bitrate = 0xad5b8;
stock_choice_misc = 0x202978;
stock_choice_general_live = 0x28a758;
stock_choice_extended_live = 0x288d20;
stock_choice_camera_live = 0x279284;
stock_choice_camera_secondary = 0x27c2d8;
stock_choice_general_secondary = 0x28af18;
stock_choice_general_default = 0x28b4f0;
stock_choice_camera_default = 0x27e674;
stock_reset_choices = 0x1ffc18;
stock_controller_state = 0xd1f78;
stock_remove_choice = 0x1f9f8c;

nx500_load_122 = 0x3214d8;
stock_detach = 0xc2fa4;
stock_delete = 0x31f3cc;
stock_set_menu_list = 0x32137c;
stock_resume = 0x2ad950;
nx500_load_retained = 0x3214f4;
SECTIONS
{
    .radio_country 0x12b5a0 : { KEEP(*(.radio_country)) }
    .menu_commit 0x1b901c : { KEEP(*(.menu_commit)) }
    .lens_popup 0x1b9d78 : { KEEP(*(.lens_popup)) }
    .video_bitrate 0x1d9944 : { KEEP(*(.video_bitrate)) }
    .native_value 0x1ff988 : { KEEP(*(.native_value)) }
    .choice_live 0x1ffb70 : { KEEP(*(.choice_live)) }
    .choice_secondary 0x1ffbd0 : { KEEP(*(.choice_secondary)) }
    .choice_default 0x1ffc50 : { KEEP(*(.choice_default)) }
    .focus_restore 0x26c210 : { KEEP(*(.focus_restore)) }
    .video_quality 0x27ae8c : { KEEP(*(.video_quality)) }
    .resume_menu 0x2ad878 : { KEEP(*(.resume_menu)) }
    .size_submenu 0x3207fc : { KEEP(*(.size_submenu)) }
    .menu_switch 0x32137c : { *(.menu_switch) *(.rodata .rodata.*) }
    .menu_loader 0x3216f8 : { *(.text .text.*) }
    .menu_restore 0x3218cc : { KEEP(*(.menu_restore)) }
    /DISCARD/ : { *(.ARM.exidx* .comment .note*) }
}

ASSERT(ADDR(.focus_restore) + SIZEOF(.focus_restore) <= 0x26c2e4,
       "focus restore overlaps the original key dispatcher")
ASSERT(ADDR(.size_submenu) + SIZEOF(.size_submenu) <= 0x32095c,
       "movie submenu overlaps the stock renderer")
ASSERT(ADDR(.menu_commit) + SIZEOF(.menu_commit) <= 0x1b90e8,
       "menu commit overlaps the stock special-mode case")
ASSERT(ADDR(.lens_popup) + SIZEOF(.lens_popup) <= 0x1b9e40,
       "popup filter overlaps stock diagnostic path")
ASSERT(ADDR(.video_bitrate) + SIZEOF(.video_bitrate) <= 0x1d99fc,
       "rate selection overlaps the next stock function")
ASSERT(ADDR(.native_value) + SIZEOF(.native_value) <= 0x1ffa14,
       "native settings getter overlaps stock code")
ASSERT(ADDR(.choice_live) + SIZEOF(.choice_live) <= 0x1ffbd0,
       "live choices overlap stock code")
ASSERT(ADDR(.choice_secondary) + SIZEOF(.choice_secondary) <= 0x1ffc18,
       "secondary choices overlap stock code")
ASSERT(ADDR(.choice_default) + SIZEOF(.choice_default) <= 0x1ffc94,
       "default choices overlap stock code")
ASSERT(ADDR(.video_quality) + SIZEOF(.video_quality) <= 0x27aef8,
       "video quality selection overlaps the next stock menu case")
ASSERT(ADDR(.menu_switch) + SIZEOF(.menu_switch) <= 0x321548,
       "menu switch overlaps stock special-mode path")
ASSERT(ADDR(.menu_loader) + SIZEOF(.menu_loader) <= 0x3218cc,
       "menu loader overlaps stock special-mode path")
ASSERT(ADDR(.menu_restore) + SIZEOF(.menu_restore) <= 0x3218fc,
       "silent restore overlaps stock special-mode path")
