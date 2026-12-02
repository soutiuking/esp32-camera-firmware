# 新版 N16R2 验证记录

2026-12-02 建立独立模组工程并重新配置、构建成功。目标固定为 ESP32-S3-WROOM-1-N16R2，2 MB Quad PSRAM / 40 MHz。

- 应用 BIN：1,030,384 bytes
- SHA-256：A4DBB50A6688A5AA223F5357A62DD65EF5190E9B5D005B529D504649A9425B83
- NVS v1 到 v2 Wi-Fi 默认开启迁移：本地行为测试通过
- 模拟器：15 项通过；主机照片存储、SD 恢复和 SCCB 测试通过
- 新版 R2、新版 R8、旧版 R2、旧版 R8 四个工程均重新构建通过

固件位于 build/n16r2_psram/esp32s3_camera.bin。仅对应新版 R2 模组。尚未对实物执行烧录。