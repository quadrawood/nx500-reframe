# YuNet 人脸与人眼对焦

设置菜单提供原厂人脸、YuNet 人脸、YuNet 人脸加人眼三档。菜单通过原厂动态加载入口取得 Portrait6 的模式函数，将档位单独保存到 `/opt/usr/.nx500-eye-af`。[菜单和模块装载](../src/work/nx500-lut144/native_menu.c#L84) · [档位偏好](../src/work/nx500-portrait131/eye_preference.h)

Portrait6 读取原厂取景亮度帧。纯人脸档做四向采样与中央小脸窗口，用旧脸纹理引导转向重锁，并把脸数、有效位、主脸索引、矩形和测光信息同步给原厂系统。组合档提供候选脸与眼点，原厂负责主脸选择、对焦区和镜头驱动。部分局部扫描保留给原厂跟踪，避免半按时脸框回中心。[模型入口](../src/work/nx500-portrait136/portrait6/portrait_attach.c) · [原厂对接](../src/work/nx500-portrait136/portrait6/portrait/native/face-bridge.c) · [转向](../src/work/nx500-portrait136/portrait6/portrait/native/face-turn.h) · [眼点选择](../src/work/nx500-portrait136/portrait6/portrait/native/portrait-eyes.c)

1.36 将提前试探限制为最多五次，试探失败保留原检测节奏。离线对照中 96 组冷启动的命中组数相同，首框中位数从第 11 次回调提前到第 8 次。1.30 的人眼档实机开启已确认，1.36 的提速效果来自离线回放。[脸框稳定与提速](../src/work/nx500-portrait136/portrait6/portrait/native/face-stability.h) · [对焦验证记录](../src/work/nx500-portrait136/对焦验证记录.txt)
