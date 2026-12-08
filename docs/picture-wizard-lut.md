# 十一档画面向导 LUT

开启「画面向导 LUT 覆盖」后，机身原厂画面向导与 Fn 选择器沿用原来的档位编号。古典、鲜明、人像、风景、森林分别映射理光正片、理光负片、理光蓝、青橙、青绿。复古、冷色、淡雅映射 Fuji CC、Fuji Provia、Fuji Astia。自定义 1 至 3 映射 Portra160、Portra400、FL2。预览资源由同一街景逐档套色，LCD 和 HDMI 共 66 张。

- [菜单与偏好](../src/components/native-menu/native_menu.c#L197)由 `apply_lut` 和 `queue_lut` 在后台应用开关，并保存至 `/opt/usr/.nx500-pw-lut`。[Fn 与画面向导绑定](../src/components/picture-wizard/pw_labels.c)复用原厂描述表，[预览生成脚本](../src/tools/lut/render_icons.py)依照 [档位清单](../src/components/picture-wizard/lut_manifest.json)生成资源。
- [A7 P7 构建](../src/components/picture-wizard/build_cap147.py)将 [十一张原生表](../src/components/picture-wizard/lut_payload.c)随 P7 镜像装载。A9 在提交前核对驻留指令和表内容。[A9 驻留验证](../src/components/picture-wizard/pw_rom150.c)
- 半按后由原厂链路重载色表。P7 在 sRGB 的静态取景与 JPEG 路径校验地址、表标记和摘要，通过后替换 ISP 的 LUT 来源。关闭覆盖、原厂标准档、AdobeRGB 或校验失败均沿用原厂来源。[画面向导入口](../src/components/picture-wizard/p7_pw137.S) · [选表与校验](../src/components/picture-wizard/p7_cap147_route.inc)

理光效果已在取景、JPEG 成片和回放验证。V1.53 使用的 P7 和 A9 LUT 实现已在开发机上确认重启后仍可生效。逐档 JPEG、冷启动与快启分别对照，以及视频与 RAW，均没有这次验收数据。
