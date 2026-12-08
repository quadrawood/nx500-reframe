# 原生菜单与快启

原生相机程序的扩展菜单同时考虑磁盘 rootfs 和休眠保存页。原厂 MENU 重建时接入扩展表，在原厂 UI 线程检查已发布的表指针和行数，并在快启恢复时重用同一表。修改过的指令页按原始字节唯一匹配到 SLP 第 9 段保存页。

- [MENU 接入](../src/components/native-menu/fast-start/resume_menu.S)负责重建时的菜单刷新。[挂接代码构建](../src/tools/menu_hooks.py)编译并检查指令段边界，[保存页工具](../src/tools/snapshot.py)按原字节查找对应页。
- [应用装载入口](../src/components/native-menu/fast-start/menu_recovery_137.S)选择菜单模块，[装载器](../src/components/native-menu/legacy/native_loader.c)连接原生菜单库，[行数及降级判断](../src/components/native-menu/native_menu.c#L126)核对驻留指令。仅缺 LUT 页时继续提供无线相簿和对焦的 28 行路径，LUT 条件齐全时增至 29 行。

开发时曾遇到仅更新磁盘页导致快启回到旧菜单的问题。对齐匹配页后恢复了扩展项。另有插诊断卡后功能菜单缺失、取卡启动正常的报告，原因仍未定位。
