# 2.4／5 GHz 无线相簿

从「设置 → 无线相簿」进入，在相机上选择频段和读取二维码，通过手机或电脑浏览器只读浏览、下载卡内照片。菜单按键触发后台任务并调用 `open-gallery`，其状态和热点生命周期由面板与 Wi-Fi 脚本管理。[菜单动作](../src/components/native-menu/native_menu.c#L138) · [相簿入口](../src/components/wireless-gallery/open-gallery) · [热点脚本](../src/components/wireless-gallery/wifi.sh)

使用前，请在原厂 Wi-Fi 隐私设置中开启 PIN 选项。

2.4 GHz 沿用原厂 SoftAP，网页服务在识别到 `uap0`、2.4 GHz 频率、相机所有权与 WPA2 后监听。V1.57 移除了相簿对 CN 地区的预检，5 GHz 热点沿用机身当前地区，继续校验热点状态和频宽。服务从已拥有的热点地址提供网页，通过超时和退出路径释放会话。[服务端](../src/components/wireless-gallery/service/wifi-server.c) · [信道与带宽确认](../src/components/wireless-gallery/service/wifi_radio/ap_width.h)

相机应用和服务二进制具有独立指纹。重编时构建脚本绑定对应的相机应用，并同步更新 radio 内的服务身份。[应用指纹](../src/components/wireless-gallery/service/wifi_hotspot_contract.h) · [服务身份](../src/components/wireless-gallery/service/wifi_radio/trial-contract.h) · [构建入口](../src/build.py)

V1.57 新流程已通过离线测试及镜像回读，仍待此前受地区检查影响的机身实测。[简体网页源码](../src/components/wireless-gallery/web/)
