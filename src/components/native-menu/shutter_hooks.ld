ENTRY(nx500_focus_restore)
stock_get = 0x1ff988;
stock_camera_attribute = 0x1e9d04;
stock_check_activity = 0x280154;
nx500_restore_silent = 0x3218cc;
stock_strlen = 0xac478;
stock_log = 0xad114;
stock_leave_liveview = 0xf50a0;
SECTIONS {
  .focus_restore 0x26c210 : { KEEP(*(.focus_restore)) }
  .liveview_restore 0x281c0c : { KEEP(*(.liveview_restore)) }
  /DISCARD/ : { *(.ARM.exidx* .comment .note*) }
}
ASSERT(nx500_shutter_kick == 0x26c284, "live-view helper moved")
ASSERT(ADDR(.focus_restore)+SIZEOF(.focus_restore)<=0x26c2e4, "key hook overflow")
ASSERT(ADDR(.liveview_restore)+SIZEOF(.liveview_restore)<=0x281cb4, "live-view hook overflow")
