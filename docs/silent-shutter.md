# 静音快门

手动开启后，兼容模块将原厂 `ADJUSTSHUTTERTYPE` 发送到普通单张拍摄链路。设置偏好与当前快门类型分别保存，实机观测到手动启用后 P7 `USERDATA[0x75]` 从 `0x00750000` 变为 `0x00750001`。

- [开关和下发逻辑](../src/work/nx500-integrated/native_rows.c)处理设置与原厂命令。[早期恢复入口](../src/work/nx500-integrated/silent_boot.S)和[旧菜单入口](../src/work/nx500-resume-menu/resume_menu.S)展示兼容层的接合方式。V1.53 继续使用 1.50 镜像内的 `libnx500_124_native.so`。
- 1.50 实测中，存在设置文件的快启场景仍可能回到机械快门。V1.53 撤回 1.51／1.52 的恢复试验，需要静音时可在重启后手动打开。[回退实现](v153-rollback.md)
