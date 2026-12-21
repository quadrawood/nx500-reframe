# 编译 NX500 Reframe

需要 Python 3.9 或更新版本，并自行下载未修改的三星 NX500 原厂 1.12。可以直接输入下载的 ZIP，也可以输入解压后的 `NX500.bin`。[三星 NX500 原厂 1.12 下载目录](https://nxfiles.nx.tc/files/NX500/Firmware/)

## 复现 V1.70 正式版

安装支持 `--patch-from` 的 Zstandard 命令行工具，并将 `zstd` 加入 PATH。构建从原厂镜像应用仓库内的 [Zstandard 差量](firmware/nx500-reframe-v170.zst)，再核对整包摘要和十段分区。生成的 `nx500.bin` 与 Release 内的文件逐字节一致。[Zstandard 命令行工具](https://github.com/facebook/zstd/releases)

```powershell
python src/build.py firmware --factory inputs/NX500_FW_v1.12.zip --out build/v1.70/nx500.bin
python src/build.py verify build/v1.70/nx500.bin
```

三星原厂相机程序、系统库及硬件资源由原厂镜像提供。三星公开的 NX500 源码可以在 [Samsung NX Files](https://nxfiles.nx.tc/files/NX500/Source/) 查阅。Reframe 维护的修改代码和构建工具位于本目录。

## 编译并封装开发镜像

准备 Zig 0.17.1、Zstandard，以及 e2fsprogs 中的 `debugfs` 和 `e2fsck`。在仓库根目录安装 Python 依赖。工具未加入 PATH 时，可用 `--zig`、`--zstd`、`--debugfs`、`--e2fsck` 指定可执行文件。

```powershell
python -m pip install -r src/requirements.txt
python src/build.py candidate --factory inputs/NX500_FW_v1.12.zip --zig zig --version 1.71 --out build/candidate/nx500.bin
```

`candidate` 自动提取 ARM 链接所需的库，编译原生菜单、静音状态工具、P7 LUT、Portrait6 与无线相簿，并打包设置备份脚本。它保留目标文件的权限和 SMACK 标签，用 `e2fsck` 检查文件系统，最后回读组件和分区 CRC。相机应用与快启保存页沿用 V1.70 正式镜像。示例中的 1.71 是本地候选版本号。单独构建无线相簿时，用 `--camera` 传入 V1.70 镜像中的 `di-camera-app`，用于绑定服务。

只改一个模块时，追加 `--component lut`、`--component portrait` 或 `--component gallery`。选项可重复。使用 `--lut-icons DIR` 可带入已生成的 LUT 预览图，目录下的 `lcd/` 和 `hdmi/` 路径按 [原生图标映射](components/picture-wizard/pw_labels143.h) 放置。

## 组件

| 目录 | 对应实现 |
| --- | --- |
| [native-menu](components/native-menu/) | 原生菜单、无镜头释放、静音快门、视频规格和快启挂接 |
| [picture-wizard](components/picture-wizard/) | 十一档 LUT、原生选表、Fn 标签与 A9/P7 一致性检查 |
| [portrait6](components/portrait6/) | [主体识别代码索引与单独编译步骤](../docs/subject-recognition.md#单独编译-portrait6) |
| [ZoneTime](components/zone-time/) | 联网校时服务、时区换算与启动配置 |
| [wireless-gallery](components/wireless-gallery/) | 机身面板、热点流程、网页相簿与频段确认 |
| [firmware](firmware/) | SLP 解析、发行差量、rootfs 装配与校验 |
| [tools](tools/) | 快启保存页核对、菜单挂接编译、LUT 转换、换表和预览 |

单独编译时可用 `python src/build.py lut --help`、`portrait --help` 或 `gallery --help` 查看参数。

## 常用开发工具

```powershell
# 列出镜像分区，或通过 --extract 导出供离线检查
python src/firmware/slp_tool.py build/v1.70/nx500.bin --list
# 比对原生应用与 SLP[9] 保存页，输出匹配页数及位置
python src/tools/snapshot.py inputs/part09.bin inputs/di-camera-app
# 编译并检查挂接区边界，供调试与离线分析
python src/tools/menu_hooks.py --zig zig --out build/menu-hooks
# 替换自定义 3 的原生 LUT，保留原档位名称
python src/tools/lut/replace_lut.py inputs/new-look.cube --slot 10 --origin "作者与许可"
```

LUT 预览工具另需 NumPy 和 Pillow。先用原始预览 PNG 作为模板生成同尺寸文件，再交给候选封包工具。[LUT 更换指南](../README.md#2-新增与替换-lut) · [预览脚本](tools/lut/render_icons.py)
