# 来源与许可

- NX500 Reframe 衍生代码沿用 GNU AGPL v3。第三方原有声明保留在对应源码旁。三星官方 1.12、系统库、原厂相机程序和机内资源仍归其权利人所有。
- 无线相簿与 Portrait6 参考并复用了 NoireSchwarz 0.4.1 固定提交 `4c3b82495a35e20d2190f51b7f5b8b8d2864c2ca`，在本项目中改接原生设置、地区检查、简体中文和对焦选项。第三方声明随源码保留。[上游 0.4.1 源码](https://github.com/NoireSchwarz/NX500_SRW_reprocessing_6.5K-oversampling/tree/4c3b82495a35e20d2190f51b7f5b8b8d2864c2ca) · [随附许可](src/components/wireless-gallery/upstream/NOTICE.md)
- 画面向导参考了 WApaperplane 的 Metol 快照 `0ee29d7d237a5fcabeacf77a97d8907fc1e2a3bd` 及其 LUT 格式、工具和开发记录。具体 LUT 的第三方权利随原资产。[Metol](https://github.com/NoireSchwarz/NX500-metol) · [十一档资源清单](src/components/picture-wizard/lut_manifest.json)
- 机内 LUT 示例图使用 Gzen92 的 *Rue des Marchands (Colmar) (8)*，经过裁剪、缩放和调色，衍生图沿用 CC BY-SA 4.0。[摄影原作](https://commons.wikimedia.org/wiki/File:Rue_des_Marchands_(Colmar)_(8).jpg) · [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/)
- 感谢 REVPKD 在 NX500 上验证原厂按键救援，WApaperplane 记录 `boot0` 的恢复入口，ge0rg 记录 SLP 格式和恢复内核。[Boot0 记录](https://github.com/WApaperplane/nx500-dnloader/blob/main/docs/BOOT0_ANATOMY.md) · [SLP 恢复讨论](https://github.com/ottokiksmaler/nx500_nx1_modding/issues/121)
