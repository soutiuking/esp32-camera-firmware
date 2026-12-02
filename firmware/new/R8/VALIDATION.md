# 新版 N16R8 验证记录

2026-12-02 重组为独立模组工程后重新配置并构建成功。目标固定为 ESP32-S3-WROOM-1-N16R8，8 MB Octal PSRAM / 80 MHz。

- 应用 BIN：1,034,528 bytes
- SHA-256：56536FC7197E6737411785BECD41D7775B7107D20E5A1C3388D1F3E1C3DA74D2
- NVS v1 到 v2 Wi-Fi 默认开启迁移：本地行为测试通过
- 模拟器：15 项通过；主机照片存储、SD 恢复和 SCCB 测试通过
- 新版 R2、新版 R8、旧版 R2、旧版 R8 四个工程均重新构建通过

固件位于 build/n16r8_psram/esp32s3_camera.bin。仅对应新版 R8 模组。尚未对实物执行烧录；Wi-Fi 热点启动与 MJPEG 帧率需要上板确认。