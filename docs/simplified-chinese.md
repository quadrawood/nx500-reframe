# 简体中文

固件开放原厂简体中文语言选项。新增设置菜单使用简体标签，相簿的机内说明、错误提示和浏览器界面也使用简体中文。

- [原厂语言可见性脚本](../src/components/native-menu/legacy/language_visibility.py)处理原厂语言入口。[新增菜单标签](../src/components/native-menu/native_menu.c#L14)由 native menu 模块提供。
- 相簿使用简体菜单和新增的点阵字形。面板源码已经包含 V1.53 的中文文案与 5 GHz 标题。[面板构建](../src/components/wireless-gallery/build.py) · [新增字形](../src/components/wireless-gallery/simplified-glyphs.txt) · [简体面板](../src/components/wireless-gallery/panel/base/nx-lut-lite/src/menu_wifi.inc)

用户确认 1.27 CN 简体相簿可用，V1.53 继承此本地化。
