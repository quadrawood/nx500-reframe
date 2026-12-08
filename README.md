# NX500 Reframe

NX500 Reframe 是基于三星 NX500 原厂 1.12 的民间固件修改项目。它把十一档照片 LUT、YuNet 人脸与人眼对焦、双频无线相簿和 2.5K 录像接进机身原生菜单，同时提供无镜头释放、静音快门和简体中文界面。

**V1.53 CN 是回退版。** 1.52 在实机快启中使原厂后处理返回 126。V1.53 沿用 1.50 的全部十段固件内容，仅将发布版本从 1.50 更新至 1.53，便于从 1.51／1.52 走相机常规更新流程回退。1.50 的 LUT 重启恢复有实机验收记录，V1.53 镜像已通过离线回读，刷入 V1.53 后的机身验收尚无记录。静音快门可手动开启，重启后可能回到机械快门。

## 下载与使用

1. 从 [V1.53 GitHub Release](https://github.com/quadrawood/nx500-reframe/releases/tag/v1.53) 下载 `NX500-Reframe-V1.53-CN.zip`，并用 Release 的 `SHA256SUMS.txt` 校验 ZIP。
2. 解压后核对包内 `SHA256SUMS.txt`，只将 `nx500.bin` 放到 SD 卡根目录。使用电量充足的 NX500，进入机身固件更新流程并等待完成。
3. 更新完成后从卡上移走 `nx500.bin`，再正常重启检查取景、菜单、LUT 和拍摄。包内「首刷诊断」是可选的单独诊断卡材料。

该包面向三星 NX500。CN 版包含地区配置修改，5 GHz 相簿按 CN 配置运行。机身的版本页可能仍显示原厂 1.12，发布镜像以 SHA-256 标识。

## 功能和源码

| 功能 | 入口或用途 | 实现与源码位置 |
| --- | --- | --- |
| 十一档画面向导 LUT | 设置 → 画面向导 LUT 覆盖，随后从画面向导或 Fn 选色 | [画面向导 LUT](docs/picture-wizard-lut.md) |
| YuNet 人脸与人眼 | 设置 → 人脸与人眼对焦 | [人脸与人眼](docs/face-eye-af.md) |
| 2.4／5 GHz 无线相簿 | 设置 → 无线相簿，手机或电脑浏览器下载 | [无线相簿](docs/wireless-gallery.md) |
| 2560 × 1440 视频 | 短片尺寸，PAL 25p／NTSC 30p | [2.5K 视频](docs/video-2k5.md) |
| 无镜头释放 | 设置中打开，适合无电子触点的转接镜头 | [无镜头释放](docs/lensless-release.md) |
| 静音快门 | 设置中手动启用电子快门 | [静音快门](docs/silent-shutter.md) |
| 简体中文 | 原厂语言设置，另含相簿和新增菜单的简体文案 | [简体中文](docs/simplified-chinese.md) |
| 快启后的原生菜单 | MENU 与快启保存页同步 | [原生菜单与快启](docs/native-menu-fast-start.md) |
| V1.53 回退 | 经过常规更新恢复 1.50 基线 | [V1.53 回退实现](docs/v153-rollback.md) |

[`src/` 构建说明](src/README.md)给出 ARM 组件编译和 V1.53 镜像复现命令。原厂闭源程序、系统库和硬件资源仍由相应的三星固件提供。代码及各组件的许可和资源来源见 [LICENSE](LICENSE) 和 [NOTICE](NOTICE.md)。

## 软砖救援

如果 NX500 开机后进不了原厂界面、USB 无法连接或卡灯持续闪烁，先停止重复安装。若相机仍显示固件更新进度，等更新完成，保持电池和 SD 卡原样。以下是 NX500 原厂按键恢复流程，适用于引导程序和内置恢复内核仍可运行的软砖。

1. 准备一张独立的 FAT32 SD 卡。将**未修改的三星 NX500 官方 1.12** 的 `nx500.bin` 放到卡根目录，保留原卡用于备份。[NX500 官方固件存档镜像](https://nxfiles.nx.tc/files/NX500/Firmware/)
2. 关机取电池，插入恢复卡，将后屏完全翻起到自拍位置，再把充足电的电池装回。保持电源开关在 OFF。
3. 同时按住 **MOBILE／Wi-Fi、AEL 和全按快门**，保持三键按下，将电源拨到 ON。进入蓝色恢复界面后放开。
4. 按屏幕提示长按快门开始刷写。到 `Update Finish` 前保持供电和 SD 卡连接。完成后取出恢复卡、正常重启，检查原厂界面和拍摄。

Metol 的 UI、LUT、V-Log 模组排障与原厂固件救援适用于不同的故障阶段。机身能启动且还能进入 Metol 时，可查其排障与回滚说明。机身进不了相机界面时，按上面的原厂按键恢复流程操作。[NX500-metol 排障](https://github.com/NoireSchwarz/NX500-metol#排障先看日志再动手) · [中文原厂恢复说明](https://github.com/NoireSchwarz/NX500_SRW_reprocessing_6.5K-oversampling/blob/main/release/0.4.0/RECOVERY_zh.md) · [Boot0 恢复入口的逆向记录](https://github.com/WApaperplane/nx500-dnloader/blob/main/docs/BOOT0_ANATOMY.md)

## 致谢

- 感谢 **NoireSchwarz / NX500-metol** 及其上游 **WApaperplane**。Metol 提供了 LUT 格式与转换工具、滤镜风格和取景／成片选表的参考。项目在原厂画面向导中实现独立的选色链路，并参考了 Metol 的回滚和排障经验。[NX500-metol](https://github.com/NoireSchwarz/NX500-metol)
- 感谢 **NoireSchwarz / NX500 SRW Reprocessing and 6.5K Oversampling Research**。NX LUT Lite 0.4.1 的 SoftAP 就绪流程、双频相簿面板、网页服务和 Portrait6 YuNet 源码支持了本项目的无线相簿与人眼对焦移植。其中文原厂恢复说明也记录了实机软砖恢复流程。[NX500_SRW_reprocessing_6.5K-oversampling](https://github.com/NoireSchwarz/NX500_SRW_reprocessing_6.5K-oversampling)
- 感谢 **Otto Kiksmaler、Vasile Dumitrescu 和社区贡献者**。上游项目记录了 NX500／NX1 按键、相机命令、休眠映像和 SD 卡模块接入，并提供了无镜头释放、电子快门、视频规格及 `nx-on-wake` 的研究起点。[ottokiksmaler/nx500_nx1_modding](https://github.com/ottokiksmaler/nx500_nx1_modding)
