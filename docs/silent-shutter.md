# 静音快门

手动开启后，兼容模块将原厂 `ADJUSTSHUTTERTYPE` 发送到普通单张拍摄链路。设置偏好与当前快门类型分别保存，实机观测到手动启用后 P7 `USERDATA[0x75]` 从 `0x00750000` 变为 `0x00750001`。

- V1.57 由当前菜单统一管理后台任务。进入实时取景时会检查 P7 的实际快门状态，正常半按可补触发。机身偏好为开启且实际仍为机械快门时，后台会重新提交电子快门命令。重复请求合并处理。[静音状态管理](../src/components/native-menu/silent_shutter.h) · [P7 状态读取](../src/components/native-menu/shutter_state.c) · [取景入口](../src/components/native-menu/shutter_liveview_hook.S) · [半按入口](../src/components/native-menu/shutter_focus_hook.S)
- 带电正常重启后的修复已有实机确认。直接全按的首张尚未单独验收。
