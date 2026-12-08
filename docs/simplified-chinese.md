# 简体中文

固件开放原厂简体中文语言选项。新增设置菜单使用简体标签，相簿的机内说明、错误提示和浏览器界面也使用简体中文。

- [原厂语言可见性脚本](../src/work/build_nx500_zh_visibility.py)处理原厂语言入口。[新增菜单标签](../src/work/nx500-lut144/native_menu.c#L14)由 native menu 模块提供。
- 相簿把繁体来源转为简体，并在编译前核对新增字形覆盖及面板文案宽度。V1.53 构建在 1.27 面板上应用 1.28 的 5 GHz 标题修订。[本地化脚本](../src/work/nx500-gallery-127/zh-Hans/localize.py) · [新增字形](../src/work/nx500-gallery-127/zh-Hans/simplified-glyphs.txt) · [简体面板](../src/work/nx500-gallery-127-zh/panel-source/base/nx-lut-lite/src/menu_wifi.inc) · [构建入口](../src/build.py)

用户确认 1.27 CN 简体相簿可用，V1.53 继承此本地化。
