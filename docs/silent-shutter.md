# 静音快门

手动开启后，兼容模块将原厂 `ADJUSTSHUTTERTYPE` 发送到普通单张拍摄链路。设置偏好与当前快门类型分别保存，实机观测到手动启用后 P7 `USERDATA[0x75]` 从 `0x00750000` 变为 `0x00750001`。

- [开关和下发逻辑](../src/components/native-menu/legacy/native_rows.c)处理设置与原厂命令。[早期恢复入口](../src/components/native-menu/legacy/silent_boot.S)和[旧菜单入口](../src/components/native-menu/fast-start/resume_menu.S)展示兼容层的接合方式。V1.53 使用 `libnx500_124_native.so` 提供这一兼容层。
- 快启时，设置文件存在仍可能回到机械快门。需要静音时，可在重启后进入菜单重新开启。
