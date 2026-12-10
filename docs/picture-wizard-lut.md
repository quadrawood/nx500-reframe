# 十一档画面向导 LUT

开启「画面向导 LUT 覆盖」后，机身原厂画面向导与 Fn 选择器沿用原来的档位编号。预览资源由同一街景逐档套色，LCD 和 HDMI 共 66 张。

## 下载 V1.53 的 11 档 LUT

[打包下载全部 11 档](https://github.com/quadrawood/nx500-reframe/releases/download/v1.53/NX500-Reframe-V1.53-LUTs.zip)。这些原生 BIN 从 V1.53 发布镜像的 P7 逐档提取，并和源码色表及档位清单逐字节核对。V1.58 更新了 P7 的参数读取逻辑，11 张表的字节仍与这些文件一致。

| 原厂画面向导 | V1.53 风格 | 表文件 |
| --- | --- | --- |
| 古典 | 理光正片 | [gr2.bin](luts/v1.53/gr2.bin) |
| 鲜明 | 理光负片 | [grneg.bin](luts/v1.53/grneg.bin) |
| 人像 | 理光蓝 | [brand_ricoh_blue.bin](luts/v1.53/brand_ricoh_blue.bin) |
| 风景 | 青橙 | [brand_teal_orange.bin](luts/v1.53/brand_teal_orange.bin) |
| 森林 | 青绿 | [brand_teal_green.bin](luts/v1.53/brand_teal_green.bin) |
| 复古 | Fuji CC | [fuji_classicchrome.bin](luts/v1.53/fuji_classicchrome.bin) |
| 冷色 | Fuji Provia | [fuji_gfx_provia.bin](luts/v1.53/fuji_gfx_provia.bin) |
| 淡雅 | Fuji Astia | [fuji_astia_new.bin](luts/v1.53/fuji_astia_new.bin) |
| 自定义 1 | Portra160 | [kodak_portra160.bin](luts/v1.53/kodak_portra160.bin) |
| 自定义 2 | Portra400 | [kodak_portra400.bin](luts/v1.53/kodak_portra400.bin) |
| 自定义 3 | FL2 | [sony_fl2.bin](luts/v1.53/sony_fl2.bin) |

每张表为 17³ 节点的全范围 BT.601 CrCbY 原生格式，含填充共 19,712 字节。电脑预览时将 `encoding.json` 与 BIN 放在同一目录。将表用于另一个 Reframe 档位时，使用换表工具的 `--native` 参数，再重编候选固件。[编码元数据](luts/v1.53/encoding.json) · [新增与替换 LUT](../README.md#2-新增与替换-lut) · [来源与许可](../NOTICE.md)

## 固件实现

V1.58 修复了开启 LUT 后画面向导上方的调整项失效的问题。启用替换 LUT 时，P7 从当前档位读取红、绿、蓝增益、色相、饱和度、锐度和对比度。已保存的非默认值会开始应用。将各项恢复默认，可对照原有 LUT 效果。[P7 参数读取](../src/components/picture-wizard/p7_pw137.S) · [P7 构建](../src/components/picture-wizard/build_cap147.py)

- [菜单与偏好](../src/components/native-menu/native_menu.c#L197)由 `apply_lut` 和 `queue_lut` 在后台应用开关，并保存至 `/opt/usr/.nx500-pw-lut`。[Fn 与画面向导绑定](../src/components/picture-wizard/pw_labels.c)复用原厂描述表，[预览生成脚本](../src/tools/lut/render_icons.py)依照 [档位清单](../src/components/picture-wizard/lut_manifest.json)生成资源。
- [A7 P7 构建](../src/components/picture-wizard/build_cap147.py)将 [十一张原生表](../src/components/picture-wizard/lut_payload.c)随 P7 镜像装载。A9 在提交前核对驻留指令和表内容。[A9 驻留验证](../src/components/picture-wizard/pw_rom150.c)
- 半按后由原厂链路重载色表。P7 在 sRGB 的静态取景与 JPEG 路径校验地址、表标记和摘要，通过后替换 ISP 的 LUT 来源。关闭覆盖、原厂标准档、AdobeRGB 或校验失败均沿用原厂来源。[画面向导入口](../src/components/picture-wizard/p7_pw137.S) · [选表与校验](../src/components/picture-wizard/p7_cap147_route.inc)

理光效果已在取景、JPEG 成片和回放验证。V1.53 使用的 P7 和 A9 LUT 实现已在开发机上确认重启后仍可生效。逐档 JPEG、冷启动与快启分别对照，以及视频与 RAW，均没有这次验收数据。
