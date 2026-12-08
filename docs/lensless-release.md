# 无镜头释放

在原厂设置里新增开关，允许无电子触点的转接镜头或无镜头机身触发快门。取景和半按拍摄校验分别可能触发消息 90 和 98。只在无镜头释放开启时过滤这两条类型 12 消息，原厂其他提示和状态更新照常处理。

- [原生设置和提交](../src/components/native-menu/legacy/native_rows.c)负责扩充设置菜单和开关状态。[提交汇编](../src/components/native-menu/legacy/menu_commit.S)
- [取景提示](../src/components/native-menu/legacy/liveview_notice.S)和[镜头弹窗](../src/components/native-menu/legacy/lens_popup.S)负责特定消息的过滤。[取景恢复](../src/components/native-menu/legacy/liveview_restore.S)

1.21 修正静态取景仍跳提示的问题，用户随后确认无镜头释放正常。V1.53 继承该功能。
