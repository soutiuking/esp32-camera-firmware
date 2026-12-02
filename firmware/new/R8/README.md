# 新版相机固件：N16R8

这是新版 Board1/P1 PCB、ESP32-S3-WROOM-1-N16R8 的独立 ESP-IDF 5.4.4 工程。仅使用 8 MB Octal PSRAM / 80 MHz。N16R2 有自己的工程，位于 `../R2/`；不要混用两边的 bootloader、分区表或 BIN。

双击 `open-vscode.cmd` 打开本工程。在 VS Code 选择 **Terminal → Run Task → N16R8: Build + Flash + Monitor**，输入板子的 COM 口后即可构建、烧录并打开 115200 串口监视；`Ctrl+C` 停止监视。`N16R8: Build` 只构建。也可运行：

```powershell
.\tools\build.ps1
.\tools\build.ps1 -Action flash -Port COM5
.\tools\build.ps1 -Action monitor -Port COM5
```

产物只在 `build/n16r8_psram/`。OV3660 拍照尺寸最高可选 1920×1080（FHD），JPEG 接收缓冲为 1.5 MiB；预览仍保持 QVGA，不影响网页/屏幕预览配置。上位机热点为 `S3-CAMERA`，密码 `camera-s3`，网页地址 `http://192.168.4.1/`。无需接 LCD：网页 `/api/preview.jpg` 提供相机 JPEG 预览。本地模拟器上位机通过 Wi‑Fi 可远程发送 K1–K4，显示相机画面、可选读取 LCD 实际 RGB565 写屏镜像及 SD 卡照片；镜像接口为 `/api/screen.raw`，按键接口为 `POST /api/key`。首次刷写新固件会把旧版 NVS Wi-Fi 关闭值迁移为开启；之后设置菜单中手动关闭仍会保存。

板卡引脚、屏幕配置及硬件验证限制见 [HARDWARE.md](HARDWARE.md)。UART 监视提供日志；源码断点需要 ESP-Prog/JTAG 调试器和额外 OpenOCD 配置。
