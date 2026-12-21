# ZoneTime 联网校时

[`nx-time.c`](nx-time.c) 在 Wi-Fi 有默认路由后查询 NTP。两次响应来自不同 IP，扣除查询间隔后相差不超过 2 秒才采纳。`zone()` 读取原厂时区和夏令时，`local_target()` 将 UTC 转为机身菜单所用的本地时间。时区读取失败或写入前发生变化时跳过本轮写入。

校时成功后每 30 分钟复核。每 5 秒检查系统时钟相对单调时钟的偏移，跳变超过 3 秒时重新查询。失败后先间隔 20 秒重试，连续失败后改为 180 秒。

## 固件集成

- 目标为 Cortex-A9、ARM Linux EABI、glibc 2.13。将 [C 源码](nx-time.c) 链接到机身的 libc、librt 和 libdevice-node.so.0.1，解释器为 `/lib/ld-linux.so.3`，输出文件名为 `nx-time`。
- [启动脚本差异](wlan.patch) 应用于原厂 wlan.sh。修改后的文件 SHA-256 为 `c4dd00868f578086d2b46371f76082ed0e26c3a8a6958e4332c2b464d203d9b1`。对应校验值见 [trial-contract.h](../wireless-gallery/service/wifi_radio/trial-contract.h)。
- [systemd 服务](nx-time.service)、[udev 规则](91-nx-time.rules) 和 WLAN 启动入口共用同一进程锁。[ConnMan 备用配置](../wireless-gallery/connman-main.conf) 在打包时命名为 main.conf。
- [镜像写入清单](clock.plan) 记录 debugfs 目标路径、权限、SMACK 标签和服务链接，供审阅打包过程。正式版使用[固件差量](../../README.md)复现。候选构建沿用镜像内的授时服务，不会自动重编此目录。
