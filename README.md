# NX500 Reframe

## V1.71 Metol 兼容实验版

基于 V1.70 ZoneTime，集成 PR #1 的改动。适用于三星 NX500。

**获取固件。** 下载 ZIP 后解压，将包内的 `nx500.bin` 放到 FAT32 SD 卡根目录，再通过相机菜单更新。[直接下载 Metol 兼容固件 ZIP](https://github.com/quadrawood/nx500-reframe/releases/download/v1.71-metol-compatibility/NX500-Reframe-V1.71-Metol-Compatibility.zip) · [GitHub 预发布页面](https://github.com/quadrawood/nx500-reframe/releases/tag/v1.71-metol-compatibility)

### 相比 V1.70 ZoneTime 的改动

- **Metol V-Log 共存。** 检测到 V-Log 切换事务时暂缓主体识别、静音快门和 LUT 的后台操作。检测到 V-Log 策略时，暂缓自动恢复或启用 Reframe LUT。
- **高 ISO 色度降噪。** 此包启用 `night-v4`，调整 P7 中的高 ISO 色度降噪表，以减少暗部彩噪和色斑。
- **鸟类与动物对焦。** 补搜新增四个重叠象限，头部瞬时锁定同时检查主体和头部置信度。降低推理线程优先级，稳定跟踪时的复检间隔从 220 ms 延长到 280 ms。
- **LUT 日志。** 默认写入 `/tmp`，设置调试标记后才同时写入 SD 卡。

镜像已通过离线分区与组件回读。真机刷写、Metol 共存和对焦效果仍待验证。[PR #1](https://github.com/quadrawood/nx500-reframe/pull/1) · [高 ISO 降噪数据](docs/high-iso-nr.md)

### 从源码构建

从仓库根目录运行以下命令，产物位于 `build/metol/nx500.bin`。[构建依赖](src/README.md)

```powershell
python src/build.py candidate --factory inputs/NX500_FW_v1.12.zip --zig zig --component lut --component portrait --night-nr-v4 --version 1.71 --out build/metol/nx500.bin
```

NX500 Reframe 是基于三星 NX500 原厂 1.12 的固件修改项目。实时 LUT、人眼及鸟类、动物主体识别对焦、双频无线相簿直接写入固件，从机身原生菜单使用。按键、菜单切换和返回取景沿用原厂路径，日常操作保持原厂的响应体验，开关机速度与原厂一致。固件还提供 2.5K 录像、无镜头释放和静音快门。

**V1.70 已发布**。[下载固件](https://github.com/quadrawood/nx500-reframe/releases/tag/v1.70) · [刷机步骤](#下载与使用) · [功能和源码](#功能和源码)

### V1.70 发布说明

- **拍照时可直接选主体。** 原先三档扩展为八项。按 Fn 打开右下角，或进入主菜单「主体识别对焦」，可选原厂人脸、新人脸、左眼、右眼、鸟类、鸟头、动物、动物头。两个入口共用设置，Fn 图标显示当前生效项。原厂关闭、微笑和眨眼仍可选。
- **人像可以指定对焦眼。** 左右按摄影师看到的画面判断，旧版人眼偏好升级后对应左眼。切换时清除上一侧的跟踪状态。倾斜人脸会做旋转校正，指定眼持续不可见时退回人脸。
- **减少短暂漏检造成的跳框。** 新人脸加入旋转跟踪和扩大范围补搜。单人脸稳定后，外观与局部细节都能匹配才短时保留对焦区，最多 3 次且不超过 120 毫秒。
- **鸟类和动物支持头部优先。** 拍照取景时先找主体，再在框内找头。头部不可靠时保留有效主体框。大小框同时显示时只有一个主对焦目标，测光和镜头合焦仍由原厂链路完成。
- **Wi-Fi 联网校时（ZoneTime 修订版）。** 修复联网后机身显示时间与所选时区不符的问题。连接可上网的 Wi-Fi 后，系统核对两个不同地址的授时结果，按机身所选的 31 档时区之一换算时间。夏令时开关由用户设置，开启后加一小时。读取不到有效设置时跳过写入，校时失败会自动重试。

[联网校时源码](src/components/zone-time/) · [主体识别拍摄指南、实现与数据](docs/subject-recognition.md) 


[V1.58 新增功能与修复说明](https://github.com/quadrawood/nx500-reframe/releases/tag/v1.58) · [原厂设置保存与读取](https://github.com/quadrawood/nx500-reframe/blob/v1.58/docs/settings-backup.md)

## 实机演示

| 实时 LUT | YuNet 人脸与人眼对焦 | 双频无线相簿 |
| :--- | :--- | :--- |
| <img src="docs/media/lut-live.jpg" width="248" alt="在 NX500 画面向导中实时预览 LUT"> | <img src="docs/media/yunet-eye.jpg" width="248" alt="NX500 取景画面上的 YuNet 人眼对焦框"> | <img src="docs/media/gallery-band.jpg" width="248" alt="NX500 无线相簿的 5 GHz 与 2.4 GHz 选项"> |
| 在画面向导里切换十一档风格，取景时就能看到变化。 | 图为早期人眼演示。V1.70 可指定画面左眼或右眼。 | 手机扫码连相机热点，用浏览器浏览并下载 SD 卡里的原图。 |

<details>
<summary>实时 LUT · 开启覆盖与取景预览</summary>

| ① 在设置中开启画面向导 LUT 覆盖 | ② 在画面向导或 Fn 中选色 |
| :--- | :--- |
| <img src="docs/media/lut-toggle.jpg" width="376" alt="设置菜单里的画面向导 LUT 覆盖开关"> | <img src="docs/media/lut-live.jpg" width="376" alt="取景画面和下方的 LUT 风格列表"> |

</details>

<details>
<summary>旧版三档演示 · YuNet 对焦 · 模式选择、人脸框与人眼框</summary>

| ① 在原生菜单选择对焦模式 | ② YuNet 人脸对焦 | ③ YuNet 人脸＋人眼对焦 |
| :--- | :--- | :--- |
| <img src="docs/media/yunet-menu.jpg" width="248" alt="对焦菜单显示原厂人脸、YuNet 人脸、YuNet 人脸加人眼"> | <img src="docs/media/yunet-face.jpg" width="248" alt="人脸对焦框显示在相机屏幕上"> | <img src="docs/media/yunet-eye.jpg" width="248" alt="人眼对焦框显示在相机屏幕上"> |

为了接近原厂的发现速度和覆盖率，我们试过固定中央、分区搜索、更大模型输入、横竖拍四向轮扫和提前试探。V1.53 采用 96×64 INT8 纯人脸检测，结合局部亮度跟踪、转向重锁和有限次数的提前搜索。人脸＋人眼档把 YuNet 候选交给原厂对焦链完成合焦。

相同取景帧的 ARM 回放里，原厂在小脸、竖拍和切景首检上仍占优。收紧提速调度后，YuNet 在同一批命中组的首框中位数从第 11 次回调提前到第 8 次。下一步优先改善偏离画面中央的小脸、换人换景与竖拍恢复，并在实机上同时测量出框、合焦和取景响应。[实验、结果与改进路线](docs/face-eye-af.md)

</details>

<details>
<summary>无线相簿 · 从机身菜单到手机下载原图</summary>

使用无线相簿前，请在原厂 Wi-Fi 隐私设置中开启 PIN 选项。

| ① 从设置打开无线相簿 | ② 选择 2.4 GHz 或 5 GHz |
| :--- | :--- |
| <img src="docs/media/gallery-menu.jpg" width="376" alt="相机设置里的无线相簿入口"> | <img src="docs/media/gallery-band.jpg" width="376" alt="机身上的双频选择菜单"> |

| ③ 扫码连接相机热点并打开网页 | ④ 在手机浏览器查看并下载文件 |
| :--- | :--- |
| <img src="docs/media/gallery-connect.jpg" width="376" alt="相机屏幕显示加入热点和打开相簿的两个二维码"> | <img src="docs/media/gallery-phone.jpg" width="376" alt="手机浏览器里的相簿文件列表和原文件下载入口"> |

</details>

## 下载与使用

1. 从 [V1.70 GitHub Release](https://github.com/quadrawood/nx500-reframe/releases/tag/v1.70) 下载 `NX500-Reframe-V1.70-CN.zip`。
2. 解压后，只将 `nx500.bin` 放到 SD 卡根目录。使用电量充足的 NX500，进入机身固件更新流程并等待完成。
3. 更新完成后从卡上移走 `nx500.bin`，再正常重启检查取景、菜单、LUT 和拍摄。

该包面向三星 NX500。机身的版本页可能仍显示原厂 1.12。

### 已知问题

- 相机拔电池后首次启动，新增功能仍可能暂时消失，再次重启可恢复。

## 功能和源码

| 功能 | 入口或用途 | 实现与源码位置 |
| --- | --- | --- |
| 十一档画面向导 LUT | 设置 → 画面向导 LUT 覆盖，随后从画面向导或 Fn 选色 | [画面向导 LUT](docs/picture-wizard-lut.md) |
| 主体识别对焦 | Fn 右下角或主菜单 → 主体识别对焦 | [八种模式与识别数据](docs/subject-recognition.md) |
| 2.4／5 GHz 无线相簿 | 设置 → 无线相簿，手机或电脑浏览器下载 | [无线相簿](docs/wireless-gallery.md) |
| 2560 × 1440 视频 | 短片尺寸，PAL 25p／NTSC 30p | [2.5K 视频](docs/video-2k5.md) |
| 无镜头释放 | 设置中打开，适合无电子触点的转接镜头 | [无镜头释放](docs/lensless-release.md) |
| 静音快门 | 设置中手动启用电子快门 | [静音快门](docs/silent-shutter.md) |
| 保存与读取原厂设置 | 设置 → 配置管理，备份到 SD 卡或读取后重启 | [操作步骤与源码](docs/settings-backup.md) |
| 快启后的原生菜单 | MENU 与快启保存页同步 | [原生菜单与快启](docs/native-menu-fast-start.md) |

[`src/` 构建说明](src/README.md)给出从三星原厂 1.12 复现 V1.70 整包的命令，也支持修改源码、重编 ARM 组件并生成候选固件。[源码和开发工具](src/) · [许可](LICENSE) · [第三方资源来源](NOTICE.md)

## 添加新功能的实现方式

### 1. 新增功能

**开始前**，记录目标机型、底版、用户入口、预期效果和失败时的原厂行为。开发以实际刷入的镜像为准，机身版本页可能仍显示 1.12。留一份已验收底版和一张独立的原厂恢复卡。[构建输入](src/README.md) · [软砖救援](#软砖救援)

1. **先沿原厂路径找入口。** 从原生设置、Fn、短片尺寸或按键事件开始，分别确认绘制、选中状态、设置提交、后台模块装载和实际生效位置。若原厂已有接口，沿用现有调用。对焦、网络服务和色彩应用的慢操作放后台，并处理失败和重复触发。[菜单与回调](src/components/native-menu/native_menu.c) · [2.5K 的实际菜单入口](src/components/native-menu/legacy/size_submenu.S)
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

**先替换一个现有档位**，例如自定义 3。V1.53 的十一档表随 P7 镜像载入，档位与表的对应关系固定。新增第十二档会同时涉及表数量、索引、UI 和 P7 布局，需单独验证。[现有档位和 LUT 链路](docs/picture-wizard-lut.md) · [档位清单](src/components/picture-wizard/lut_manifest.json)

1. **选 LUT。** 可从 Metol 的 `looks/` 下载已有的 NX500 表，或从 G'MIC 的样片页选择 **Download .cube**。保留作者、版本、许可和输入色彩空间。优先选适用于显示域 sRGB 的创意 3D LUT；相机 Log 转换、HDR 技术 LUT、Lightroom 预设和 HaldCLUT PNG 需要各自的转换流程。[Metol 滤镜库](https://github.com/NoireSchwarz/NX500-metol/tree/nxwa/looks) · [G'MIC 色彩预设](https://gmic.eu/color_presets/) · [可下载 .cube 的样片页](https://gmic.eu/color_presets/print_sample_8.html)
2. **转换和预览。** 先确认输入格式。现有原生表是 `17×17×17` 节点，每节点四字节，含尾部填充共 `19,712` 字节（`0x4d00`）。本项目使用全范围 BT.601 的 `CrCbY` 排列。已确认是该格式的 BIN 可沿用；RGB 排列的 BIN 和 .cube 需转换，文件长度相同也不能证明编码相同。标准 .cube 可将 R 最快变化顺序的节点读成 RGB 三元组，按 0–1 转为 0–255，然后调用 `compile_uniform_rgb(nodes, n, boundary="linear")`。遇到非默认输入域、1D shaper 或宽色域输入，先在原色彩管理流程里转换到所需输入域。用一张固定曝光的灰阶、肤色和高饱和参考图做原图／套色对照。[编码与转换函数](src/tools/lut/native_codec.py) · [电脑端预览](src/tools/lut/preview_photos.py)
3. **替换表、文案和图标。** 在档位清单找到 `style`，表的零基索引为 `style - 2`，自定义 3 对应索引 10。运行 `python src/tools/lut/replace_lut.py new-look.cube --slot 10`，即可更新该档的表数据、文件名和摘要。如果换风格名或预览图，同步更新画面向导、Fn、LCD 与 HDMI 资源。[色表源码](src/components/picture-wizard/lut_payload.c) · [换表工具](src/tools/lut/replace_lut.py) · [预览生成](src/tools/lut/render_icons.py) · [名称绑定](src/components/picture-wizard/pw_labels.c)
4. **一并重编 P7 和 A9。** 用 `src/build.py candidate --component lut` 读取同一份 LUT 数据、重算 P7 摘要及 A9 校验表，并将组件装进候选固件。如果准备了预览图，可用 `--lut-icons` 加入。工具会重算分区 CRC，并从最终镜像回读校验。[候选固件命令](src/README.md#编译并封装开发镜像) · [P7 构建](src/components/picture-wizard/build_cap147.py) · [A9 校验](src/components/picture-wizard/pw_rom150.c)
5. **按实际拍摄路径验收。** 先检查 sRGB 取景，半按让原厂链路重新选表，再拍 JPEG 并回放；随后测试切到相邻档、关闭覆盖、重启、拔电池后首次启动、快启和 AdobeRGB 的原厂回退。记录取景和成片两个结果。旧版本曾因把原厂 RGB 中性增益当成 0 而全黑，也曾因表被写入其他模块在用的内存而死机。沿用当前 P7 随镜像载入的设计，并保留校验失败时的原厂回退。[P7 选表与校验](src/components/picture-wizard/p7_cap147_route.inc)

## 软砖救援

如果 NX500 开机后进不了原厂界面、USB 无法连接或卡灯持续闪烁，先停止重复安装。若相机仍显示固件更新进度，等更新完成，保持电池和 SD 卡原样。以下是 NX500 原厂按键恢复流程，适用于引导程序和内置恢复内核仍可运行的软砖。

1. 准备一张独立的 FAT32 SD 卡。将**未修改的三星 NX500 官方 1.12** 的 `nx500.bin` 放到卡根目录，保留原卡用于备份。[NX500 官方固件存档镜像](https://nxfiles.nx.tc/files/NX500/Firmware/)
2. 关机取电池，插入恢复卡，将后屏完全翻起到自拍位置，再把充足电的电池装回。保持电源开关在 OFF。
3. 同时按住 **MOBILE／Wi-Fi、AEL 和全按快门**，保持三键按下，将电源拨到 ON。进入蓝色恢复界面后放开。
4. 按屏幕提示长按快门开始刷写。到 `Update Finish` 前保持供电和 SD 卡连接。完成后取出恢复卡、正常重启，检查原厂界面和拍摄。

可参考社区的 NX500 原厂恢复记录和引导程序文档。[中文原厂恢复说明](https://github.com/NoireSchwarz/NX500_SRW_reprocessing_6.5K-oversampling/blob/main/release/0.4.0/RECOVERY_zh.md) · [Boot0 恢复入口的逆向记录](https://github.com/WApaperplane/nx500-dnloader/blob/main/docs/BOOT0_ANATOMY.md)

## 致谢

- 感谢 **WApaperplane / NX500-metol**。Metol 提供了 LUT 格式与转换工具、滤镜风格和取景／成片选表的参考。项目在原厂画面向导中实现独立的选色链路，并参考了 Metol 的回滚和排障经验。[NX500-metol](https://github.com/WApaperplane/NX500-metol)
- 感谢 **NoireSchwarz / NX500 SRW Reprocessing and 6.5K Oversampling Research**。NX LUT Lite 0.4.1 的 SoftAP 就绪流程、双频相簿面板、网页服务和 Portrait6 YuNet 源码支持了本项目的无线相簿与人眼对焦移植。其中文原厂恢复说明也记录了实机软砖恢复流程。[NX500_SRW_reprocessing_6.5K-oversampling](https://github.com/NoireSchwarz/NX500_SRW_reprocessing_6.5K-oversampling)
- 感谢 **Otto Kiksmaler、Vasile Dumitrescu 和社区贡献者**。上游项目记录了 NX500／NX1 按键、相机命令、休眠映像和 SD 卡模块接入，并提供了无镜头释放、电子快门、视频规格及 `nx-on-wake` 的研究起点。[ottokiksmaler/nx500_nx1_modding](https://github.com/ottokiksmaler/nx500_nx1_modding)
- 感谢 **Samsung NX Files** 维护三星 NX 资料镜像。它是本项目查阅三星公开发布的 NX500 开源源码、获取原厂 1.12 固件和维修资料的来源。[Samsung NX Files](https://nxfiles.nx.tc/files/) · [NX500 开源源码目录](https://nxfiles.nx.tc/files/NX500/Source/)
