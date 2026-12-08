# NX500 Reframe

NX500 Reframe 是基于三星 NX500 原厂 1.12 的固件修改项目。固件内将实时LUT，人脸与人眼对焦、双频无线相簿和 2.5K 录像接进机身原生菜单，同时提供无镜头释放、静音快门。

**V1.53 是项目稳定版**。

除上述功能外仍然存在以下问题

1. 静音快门开启时，相机重启后需要再次进入菜单开关才可生效
2. 相机拔电池后的第一次重启，新增功能会消失，重启后恢复

## 下载与使用

1. 从 [V1.53 GitHub Release](https://github.com/quadrawood/nx500-reframe/releases/tag/v1.53) 下载 `NX500-Reframe-V1.53-CN.zip`。
2. 解压后，只将 `nx500.bin` 放到 SD 卡根目录。使用电量充足的 NX500，进入机身固件更新流程并等待完成。
3. 更新完成后从卡上移走 `nx500.bin`，再正常重启检查取景、菜单、LUT 和拍摄。包内「首刷诊断」是可选的单独诊断卡材料。

该包面向三星 NX500。机身的版本页可能仍显示原厂 1.12。

## 功能和源码

| 功能 | 入口或用途 | 实现与源码位置 |
| --- | --- | --- |
| 十一档画面向导 LUT | 设置 → 画面向导 LUT 覆盖，随后从画面向导或 Fn 选色 | [画面向导 LUT](docs/picture-wizard-lut.md) |
| YuNet 人脸与人眼 | 设置 → 人脸与人眼对焦 | [人脸与人眼](docs/face-eye-af.md) |
| 2.4／5 GHz 无线相簿 | 设置 → 无线相簿，手机或电脑浏览器下载 | [无线相簿](docs/wireless-gallery.md) |
| 2560 × 1440 视频 | 短片尺寸，PAL 25p／NTSC 30p | [2.5K 视频](docs/video-2k5.md) |
| 无镜头释放 | 设置中打开，适合无电子触点的转接镜头 | [无镜头释放](docs/lensless-release.md) |
| 静音快门 | 设置中手动启用电子快门 | [静音快门](docs/silent-shutter.md) |
| 快启后的原生菜单 | MENU 与快启保存页同步 | [原生菜单与快启](docs/native-menu-fast-start.md) |
| V1.53 回退 | 经过常规更新恢复 1.50 基线 | [V1.53 回退实现](docs/v153-rollback.md) |

[`src/` 构建说明](src/README.md)给出 ARM 组件编译和 V1.53 镜像复现命令。原厂闭源程序、系统库和硬件资源仍由相应的三星固件提供。代码及各组件的许可和资源来源见 [LICENSE](LICENSE) 和 [NOTICE](NOTICE.md)。

## 添加新功能的实现方式

### 1. 新增功能

**开始前**，记录目标机型、底版、用户入口、预期效果和失败时的原厂行为。开发以实际刷入的镜像为准，机身版本页可能仍显示 1.12。留一份已验收底版和一张独立的原厂恢复卡。[构建输入](src/README.md) · [软砖救援](#软砖救援)

1. **先沿原厂路径找入口。** 从原生设置、Fn、短片尺寸或按键事件开始，分别确认绘制、选中状态、设置提交、后台模块装载和实际生效位置。若原厂已有接口，沿用现有调用。对焦、网络服务和色彩应用的慢操作放后台，并处理失败和重复触发。[菜单与回调](src/work/nx500-lut144/native_menu.c) · [2.5K 的实际菜单入口](src/work/nx500-integrated/size_submenu.S)
2. **确认改动会在哪条启动链生效。** 原生菜单同时涉及 rootfs 和休眠保存页。保持原厂 ELF 段布局、指令页权限与原厂快启后处理；同步保存页时只改能按原内容唯一定位的页。离线分别回放纯原厂、纯新版本和可能出现的新旧页混合，验证原厂菜单及已有功能都能继续工作。[快启与保存页实现](docs/native-menu-fast-start.md)
3. **检查组件依赖和最终封包。** 先按原厂 ARM ABI 重编组件，检查未解析符号和库版本，再核对镜像中的目标文件、权限、SMACK 标签、地址和分区 CRC。对需要配套更新的组件同时核对身份，例如相簿 server 改动后，radio 也要绑定对应的 server 指纹。[当前编译入口](src/build.py) · [相簿组件身份](docs/wireless-gallery.md)
4. **把离线和实机结果分开。** 在自己的 NX500 上先用只读证据确认实际启动模式和驻留版本。至少覆盖正常启动、拔电池后的首次启动、再次重启和快启恢复。对原生菜单测试打开、返回、再次打开、开关和重启后的真实效果。最终在 `docs/` 为这个功能写一篇 Markdown，标出入口、对应代码、回退路径与已经完成的测试。

| 现象 | 优先排查 |
| --- | --- |
| 功能只在某些启动后消失 | 比较 rootfs 与实际快启保存页、菜单装载状态、启动模式和带卡／无卡条件。1.37 曾因保存页仍旧而退回旧菜单。 |
| 菜单可见，确认后不起作用 | 查点击后是否进入回调、动态库是否成功装载，再查原厂实际消费的参数。人眼档曾因原厂 glibc 缺少模块引用的符号而装载失败。 |
| 界面记住开关，重启后效果消失 | 分开检查偏好是否落盘、模块是否恢复、硬件是否实际应用。静音快门和早期 LUT 都出现过界面状态与硬件状态不一致。 |
| 快启后处理失败、首次开机卡住或界面异常 | 先用已验收底版或原厂恢复路径恢复可用状态。核对原厂路径返回值、补丁实际驻留位置和权限，复现后再改。 |

### 2. 新增与替换 LUT

**先替换一个现有档位**，例如自定义 3。V1.53 的十一档表随 P7 镜像载入，档位与表的对应关系固定。新增第十二档会同时涉及表数量、索引、UI 和 P7 布局，需单独验证。[现有档位和 LUT 链路](docs/picture-wizard-lut.md) · [档位清单](src/work/nx500-lut144/lut_manifest.json)

1. **选 LUT。** 可从 Metol 的 `looks/` 下载已有的 NX500 表，或从 G'MIC 的样片页选择 **Download .cube**。保留作者、版本、许可和输入色彩空间。优先选适用于显示域 sRGB 的创意 3D LUT；相机 Log 转换、HDR 技术 LUT、Lightroom 预设和 HaldCLUT PNG 需要各自的转换流程。[Metol 滤镜库](https://github.com/NoireSchwarz/NX500-metol/tree/nxwa/looks) · [G'MIC 色彩预设](https://gmic.eu/color_presets/) · [可下载 .cube 的样片页](https://gmic.eu/color_presets/print_sample_8.html)
2. **转换和预览。** 先确认输入格式。现有原生表是 `17×17×17` 节点，每节点四字节，含尾部填充共 `19,712` 字节（`0x4d00`）。本项目使用全范围 BT.601 的 `CrCbY` 排列。已确认是该格式的 BIN 可沿用；RGB 排列的 BIN 和 .cube 需转换，文件长度相同也不能证明编码相同。标准 .cube 可将 R 最快变化顺序的节点读成 RGB 三元组，按 0–1 转为 0–255，然后调用 `compile_uniform_rgb(nodes, n, boundary="linear")`。遇到非默认输入域、1D shaper 或宽色域输入，先在原色彩管理流程里转换到所需输入域。用一张固定曝光的灰阶、肤色和高饱和参考图做原图／套色对照。[编码与转换函数](src/work/nx500-lut-preview/native_codec.py) · [电脑端预览](src/work/nx500-lut-preview/preview_photos.py)
3. **替换表、文案和图标。** 在档位清单找到 `style`，表的零基索引为 `style - 2`，自定义 3 对应索引 10。用 `struct.unpack("<4928I", payload)` 将 19,712 字节原生表转为 4,928 个小端 C 字，用新的数据替换 `nx500_pw_bank` 对应的一行初始化值。保持其余十档及档位编号，更新该档的来源、文件名和数据摘要；如果换风格名或预览图，同步更新画面向导、Fn、LCD 与 HDMI 资源。[色表源码](src/work/nx500-lut144/lut_payload.c) · [标签与预览生成逻辑](src/work/nx500-pw-lut/assets_lut143.py) · [名称绑定](src/work/nx500-pw-lut/pw_labels.c)
4. **一并重编 P7 和 A9。** 用 [`src/build.py lut`](src/README.md#组件) 从同一份表生成 P7、A9 原生菜单库和诊断程序。P7 构建会重算各表摘要和驻留校验数据，A9 也用同一份原生表核对实际内容。换表后，构建提示 P7 与原版摘要不同是预期结果。该命令产出组件；给相机使用还需要把匹配的组件写入候选固件、重新计算分区 CRC，并从最终镜像回读校验。V1.53 的 `rollback` 命令只复现已发布的回退镜像。[P7 构建](src/work/nx500-pw-lut/build_cap147.py) · [A9 校验](src/work/nx500-pw-lut/pw_rom150.c) · [SLP 封包工具](src/work/slp_tool.py)
5. **按实际拍摄路径验收。** 先检查 sRGB 取景，半按让原厂链路重新选表，再拍 JPEG 并回放；随后测试切到相邻档、关闭覆盖、重启、拔电池后首次启动、快启和 AdobeRGB 的原厂回退。记录取景和成片两个结果。旧版本曾因把原厂 RGB 中性增益当成 0 而全黑，也曾因表被写入其他模块在用的内存而死机。沿用当前 P7 随镜像载入的设计，并保留校验失败时的原厂回退。[P7 选表与校验](src/work/nx500-pw-lut/p7_cap147_route.inc)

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
- 感谢 **Samsung NX Files** 维护三星 NX 资料镜像。它是本项目查阅三星公开发布的 NX500 开源源码、获取原厂 1.12 固件和维修资料的来源。[Samsung NX Files](https://nxfiles.nx.tc/files/) · [NX500 开源源码目录](https://nxfiles.nx.tc/files/NX500/Source/)
