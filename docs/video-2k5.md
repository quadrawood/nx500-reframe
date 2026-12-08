# 2.5K 视频

「短片尺寸」增加 2560 × 1440，PAL 为 25p，NTSC 为 30p。普通、高画质、专业三档的编码请求分别为 12、24、30 Mb/s，成片码率随编码和场景变化。

- [原生菜单目录](../src/components/native-menu/legacy/menu_choices.S)与[短片尺寸入口](../src/components/native-menu/legacy/size_submenu.S)把 PAL 与 NTSC 选项接到实机绘制路径。
- [视频质量](../src/components/native-menu/legacy/video_quality.S)和[码率请求](../src/components/native-menu/legacy/video_bitrate.S)交给原厂录制链路，原厂对数字防抖等组合的能力约束继续生效。

V1.53 沿用通过机身测试的 2.5K 录制实现。三档逐档实拍码率尚无独立测量记录。
