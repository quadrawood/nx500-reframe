# V1.70 固件封装

V1.70 正式版以三星原厂 1.12 为外部构建输入。仓库中的 Zstandard 差量包含发布镜像相对原厂的变化。

[`src/build.py firmware`](../src/build.py)接受原厂 ZIP 或 `NX500.bin`，比对原厂摘要、应用差量，再检查 V1.70 镜像摘要、十段位置和 JAMCRC。候选固件可用同一原厂输入重编项目组件，更新 P7 和 rootfs，其余分区沿用正式镜像。

V1.70 正式版 `nx500.bin` 的 SHA-256 为 `00d22c6100abd9523f6295ec90e9c3f2ce101fe70a66d00ddef6f8afa4583624`。[构建说明](../src/README.md) · [正式版下载](https://github.com/quadrawood/nx500-reframe/releases/tag/v1.70)

发生软砖时，使用三星官方 1.12 按[原厂按键恢复步骤](../README.md#软砖救援)处理。
