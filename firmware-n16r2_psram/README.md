# ESP32-S3 相机：N16R2 / 2 MB Quad PSRAM

本目录是独立 ESP-IDF 5.4.4 工程，包含自己的源码、网页资产、配置、依赖锁、测试、构建脚本和产物。复制整个目录到其他位置后也可构建，不依赖另一个工程或上一级源码。

目标固定为 **n16r2_psram**，`menuconfig` 不再提供模组切换。默认预览 320×240，横屏显示 320×240。要求实际安装 N16R2，启用 2 MB Quad PSRAM/40 MHz，不可将该固件刷到原 N16R8 接线板。

## 临时 128×160 屏幕

已增加 ST7735/ST7735S 适配，详细接线、彩条测试、相机模式与切回正式 ST7789 的命令见 [SCREEN-ST7735.md](SCREEN-ST7735.md)。临时屏使用原生 160×128 菜单与完整点阵文字，仅图像缩小为 160×120；照片保存尺寸不变。

## VS Code ESP-IDF 插件

实际工程路径为 `D:\esp32-camera\firmware-n16r2_psram`。请打开此英文路径，或双击原项目资料目录的 `打开R2工程.code-workspace`；不要在插件中打开带中文路径的目录入口。原 `D:\esp32相机\firmware-n16r2_psram` 是指向本目录的 Junction，两处访问的是同一份文件。

插件已配置 ESP-IDF 5.4.4、ESP32-S3、独立 build 目录及 Python UTF-8。在状态栏点击“构建项目”（锤子），或命令面板选择 `ESP-IDF: Build your project`。也可用 Ctrl+Shift+B 执行本工程构建脚本。编译不需要连接开发板或选择串口。

原 build 目录保留于 `build-before-vscode-fix-20261128/`，当前 build 为英文路径下重新生成的 CMake/Ninja 工程。重新配置或 clean 后仍应在英文路径构建。

## 构建

```powershell
Set-Location 'D:\esp32-camera\firmware-n16r2_psram'
.\tools\build.ps1
.\tools\build.ps1 -Action menuconfig
.\tools\build.ps1 -Action size
# 将 COM5 改为实物串口，以下仅在需要烧录时执行
.\tools\build.ps1 -Action flash -Port COM5
.\tools\build.ps1 -Action monitor -Port COM5
```

也可以双击 `build.cmd` 编译。已激活 ESP-IDF 的英文路径中可直接 `idf.py build`。中文路径由脚本复制到独立的 ASCII 暂存目录再编译；目录名由本工程绝对路径计算，不与另一个工程共用。产物复制回本目录 `build/`，有效配置保存于本目录 `sdkconfig`。各工程具有独立依赖缓存；更改 defaults 不会覆盖已有 sdkconfig，应使用 menuconfig。

主要产物：`build/esp32s3_camera.bin`、`build/bootloader/bootloader.bin`、`build/partition_table/partition-table.bin`、`build/flasher_args.json`。只烧录对应模组的一套文件。应用 BIN 单独烧录地址为 0x10000；完整烧录请使用脚本或匹配的 flasher_args，避免混用另一工程的分区/启动文件。

## 使用

K1 菜单/返回、K2 相册/上一项、K3 设置/下一项、K4 拍照/确认；30 ms 软件消抖。两路 LED 默认 20%，设置与照片尺寸/质量、Wi-Fi 开关保存于 NVS；最后修改约 700 ms 后提交，离开设置或拍照前立即提交。预览固定 Q15，照片按选定尺寸和质量保存。SD 卡首次成功拍照才建立本开机批次目录。

Wi-Fi 首次启动默认开启；连接热点 `S3-CAMERA`（密码 `camera-s3`），浏览器访问 `http://192.168.4.1/`。开关设置会保存，已保存状态优先于默认值。网页只读，支持状态、原图预览与选择下载。

硬件和功能说明见 [HARDWARE.md](HARDWARE.md)，拆分前验证记录见 [VALIDATION-history.md](VALIDATION-history.md)，本工程重新构建的结果见 [VALIDATION.md](VALIDATION.md)。

## 主机测试

```powershell
python tests/run_host_tests.py --lcc-root 'E:\matlab-tools\sys\lcc64\lcc64'
python tests/run_preview_tests.py
```

本地模拟器位于 `D:/esp32相机/simulator/`；默认使用 R2 工程源码，可通过 `CAMERA_FIRMWARE_ROOT` 指向本目录。固件工程本身不依赖模拟器。
