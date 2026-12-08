# 原生菜单与快启

原生相机程序的扩展菜单同时考虑磁盘 rootfs 和休眠保存页。原厂 MENU 重建时接入扩展表，在原厂 UI 线程检查已发布的表指针和行数，并在快启恢复时重用同一表。修改过的指令页按原始字节唯一匹配到 SLP 第 9 段保存页。

- [早期 MENU 接入](../src/work/nx500-resume-menu/resume_menu.S)和[构建与保存页同步](../src/work/nx500-resume-menu/build_resume_menu.py)记录启动接入与快照重打包。
- [应用装载入口](../src/work/nx500-pw-lut/menu_recovery_137.S)选择菜单模块，[装载器](../src/work/nx500-integrated/native_loader.c)连接原生菜单库，[行数及降级判断](../src/work/nx500-lut144/native_menu.c#L126)核对驻留指令。仅缺 LUT 页时继续提供无线相簿和对焦的 28 行路径，LUT 条件齐全时增至 29 行。

1.37 仅更新磁盘页时导致快启回到旧菜单。1.38 对齐匹配页后恢复扩展项。1.50 另有插诊断卡后功能菜单缺失的报告，取卡启动正常，原因仍未定位。
