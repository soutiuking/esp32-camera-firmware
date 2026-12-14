# ESP32-S3 相机工程

图形烧录工具：[ESP32烧录工具.exe](serial-flasher/ESP32烧录工具.exe)。双击后选串口、添加 bin 即可烧录，无需输入命令。也可导入下述编译目录中的 `flasher_args.json`，自动填写全部固件和地址。详见 [烧录工具使用说明](serial-flasher/README.md)。

新版原理图使用一套合并的 ESP-IDF 源码，实际工程位于纯英文路径 `D:/esp32-camera/firmware-unified/`。N16R8 与 N16R2 共用应用代码，但 PSRAM 总线模式由引导程序在启动前确定，因此仍需分别生成、烧录两个固件，不能用同一个 BIN 自动识别模组。

| 配置 | 目标模组 | 内存与默认屏幕 | 构建入口 |
| --- | --- | --- | --- |
| `n16r8_psram` | N16R8 | 8 MB Octal PSRAM，ST7735 | `firmware-unified/tools/build.ps1 -Profile n16r8_psram` |
| `n16r2_psram` | N16R2 | 2 MB Quad PSRAM，ST7735 | `firmware-unified/tools/build.ps1 -Profile n16r2_psram` |
| [simulator](simulator/README.md) | 本地上位机与按键测试台 | 不连接实板 | `simulator/start-lab.cmd` |

旧的两个独立工程保留用于已制旧板，不再是新版图的主工程。新版请在 VS Code ESP-IDF 中直接打开 `D:/esp32-camera/firmware-unified/`，不要从插件打开中文路径。

命令行进入合并工程后执行：

```powershell
Set-Location 'D:\esp32-camera\firmware-unified'
.\tools\build.ps1 -Profile n16r8_psram
.\tools\build.ps1 -Profile n16r2_psram
```

输出分别位于 `build/n16r8_psram/` 与 `build/n16r2_psram/`。两种配置可以同时构建；同一配置不要同时启动两次构建。

拍照、UI、LED、Wi-Fi、SD 存储功能共用同一份源码。新版 LCD 接线、PSRAM 配置和实物调试步骤见 `D:/esp32-camera/firmware-unified/HARDWARE.md`。

要让模拟器读取合并工程，在启动前设置：

```powershell
$env:CAMERA_FIRMWARE_ROOT = 'D:\esp32-camera\firmware-unified'
.\simulator\launch.ps1
```

切换源码前应停止原模拟服务，再启动；虚拟照片和设置保留。网页上位机仅展示状态和照片，K1–K4 操作在 `/lab` 测试台。

本次没有烧录、擦除或修改 eFuse。PSRAM 容量、摄像头时序、SD 稳定性、屏幕偏移/色序和实际帧率仍需实板验证。
