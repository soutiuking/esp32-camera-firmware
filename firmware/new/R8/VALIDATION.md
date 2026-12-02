# 新版 N16R8 验证记录

2026-12-02：R8 OV3660 照片最高分辨率增加到 FHD（1920×1080），JPEG 接收缓冲调整为 1.5 MiB。预览仍为 QVGA/Q15，照片默认 Q10；OV2640 的照片尺寸上限保持 UXGA。工程目标为 ESP32-S3-WROOM-1-N16R8，8 MB Octal PSRAM / 80 MHz。

- 最新应用 BIN：1,041,088 bytes
- SHA-256：`B2E39A4D6F6480EFA76650AEDC39948EA1DC3AB5CFF45E8777BEFCD44043042F`
- 构建配置确认 `CONFIG_CAMERA_JPEG_MODE_FRAME_SIZE=1572864`；ST7735 RGB565 镜像缓冲为 160×128×2 bytes；应用分区余量约 67%
- R8 UI 主机测试：1920×1080 设置与保存/恢复通过，R2 上限未改变
- Wi-Fi 上位机回归：直取摄像头 JPEG（无需 LCD）、真实屏幕像素转换、SD 卡照片读取/下载代理和远程按键转发通过；嵌入网页对 MJPEG 首帧超时/失败自动退回 80 端口 JPEG 快照
- 模拟器回归：16 项通过；此前 JPEG 预览抽样、照片存储、SD 恢复和 SCCB 主机测试通过
- R8 ESP-IDF 构建成功

固件位于 `build/n16r8_psram/esp32s3_camera.bin`，仅对应新版 R8 模组。尚未在实板验证 OV3660 识别和预览；无屏幕也可使用相机 JPEG 预览。若摄像头无法初始化，上位机显示明确错误且设备传感器显示“未识别”，不再将默认 OV5640 误报为已连接传感器。
