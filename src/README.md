# V1.53 构建

在仓库根目录运行以下命令。镜像回退和校验使用 Python 3.9 或更新版本的标准库。ARM 组件构建使用 Zig 0.17.1，Zig 可执行文件旁保留其 `lib/`，另安装 `pyelftools==0.32`。

## 组件

- `--factory` 指向三星原厂 NX500 1.12 的 `nx500.bin`，构建脚本读出 SLP 第 5 段并校验 P7 摘要。
- `--stock-libs` 指向自行从原厂 1.12 rootfs 取得的库目录。Portrait6 需要 `ld-2.13.so`、`libc-2.13.so`、`libdl-2.13.so`、`librt-2.13.so` 和 `libm-2.13.so`。相簿面板需要 `libc-2.13.so`、`libX11.so.6.3.0` 与 `libXtst.so.6.1.0`。这些库授权归各自项目，构建时使用 NX500 原件以保持 ABI。

```powershell
python -m pip install pyelftools==0.32
python src/build.py lut --zig C:/zig/zig.exe --factory inputs/nx500-1.12.bin --out build/lut
python src/build.py portrait --zig C:/zig/zig.exe --stock-libs inputs/stock-libs --out build/portrait
python src/build.py gallery --zig C:/zig/zig.exe --stock-libs inputs/stock-libs --out build/gallery
```

LUT 目标生成 P7、原生菜单库和 ARM 只读诊断程序。Portrait6 目标构建 `nxl-portrait6.so`。相簿目标构建简体面板、server、radio 以及地区检查工具。网页、脚本和 SD 卡入口素材也随源码提供。相簿依赖原厂 Wi-Fi 驱动与上游 CN 低频段驱动资源，原刷机包保留这部分实际运行输入。

对照发布镜像，P7、Portrait6、相簿 server、radio 和地区工具重编字节一致。原生菜单库的程序头和已分配区段一致，调试元数据有差异。简体相簿面板编译和装载 ABI 检查通过，其编译路径字符串与发布件不同，成品哈希因此不同。

## 复现发布镜像

```powershell
python src/build.py rollback inputs/nx500-1.50-cn.zip build/nx500.bin
python src/build.py verify build/nx500.bin
```

输入可为 1.50 CN 发布 ZIP 或已解包的镜像，`nx500.bin` 的 SHA-256 必须为 `b36ac5d4f9d32cfe9526c38969652df5f759d21c263c7b4687a67bad39962077`。生成的 V1.53 镜像 SHA-256 为 `fba5e8bde46a79ffaa5034036c8bac828dbd6f2c6c205a605e2a981ea4fe456c`。已归档的 Release ZIP 附带刷机、首刷诊断和恢复资料。

`work/` 保留开发时的源码目录名以便交叉引用。旧应用和快照的改造脚本对应其历史中间镜像，现行构建入口在 `build.py`。从官方 1.12 原件重编组件与复现整个 V1.53 是两个入口，整个镜像的复现需要已冻结的 1.50 基线。
