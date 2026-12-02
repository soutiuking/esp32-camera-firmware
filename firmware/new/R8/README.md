# 新版相机固件：N16R8

这是新版 Board1/P1 PCB、ESP32-S3-WROOM-1-N16R8 的独立 ESP-IDF 5.4.4 工程。仅使用 8 MB Octal PSRAM / 80 MHz。N16R2 有自己的工程，位于 `../R2/`；不要混用两边的 bootloader、分区表或 BIN。

双击 `open-vscode.cmd` 打开本工程。在 VS Code 选择 **Terminal → Run Task → N16R8: Build + Flash + Monitor**，输入板子的 COM 口后即可构建、烧录并打开 115200 串口监视；`Ctrl+C` 停止监视。`N16R8: Build` 只构建。也可运行：

```powershell
.\tools\build.ps1
.\tools\build.ps1 -Action flash -Port COM5
.\tools\build.ps1 -Action monitor -Port COM5
```

产物只在 `build/n16r8_psram/`。OV3660 拍照尺寸最高可选 1920×1080（FHD），JPEG 接收缓冲为 1.5 MiB。R8 默认启用无屏预览：不初始化 LCD、跳过 MCU 屏幕 JPEG 解码，相机帧直接交给 Wi‑Fi；上位机“虚拟屏幕”使用固件共用 UI C 代码，将 320×240 实时画面缩放并叠加到 ST7735 160×128 界面。摄像头安装方向配置为水平镜像+垂直翻转（180°）。热点为 `S3-CAMERA`，密码 `camera-s3`，设备网页地址 `http://192.168.4.1/`。本地模拟器上位机可远程发送 K1–K4、显示虚拟屏幕并浏览 SD 照片。设备 API：`/api/preview.jpg` 为 JPEG 预览，`/api/screen.raw` 为物理 LCD 镜像（仅连接 LCD 时可用），`POST /api/key` 接收远程按键。

板卡引脚、屏幕配置及硬件验证限制见 [HARDWARE.md](HARDWARE.md)。UART 监视提供日志；源码断点需要 ESP-Prog/JTAG 调试器和额外 OpenOCD 配置。
