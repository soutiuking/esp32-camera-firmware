# 新版 N16R8 验证记录

2026-12-02 重组为独立模组工程后重新配置并构建成功。目标固定为 ESP32-S3-WROOM-1-N16R8，8 MB Octal PSRAM / 80 MHz。

预览架构更新：独立相机预览任务、LCD 原生 2:1 解码抽样、启用摄像头 PSRAM DMA。网页仍使用 QVGA/Q15 JPEG；照片默认 Q10。15 fps 是目标值，仍需实板测量。

- 最新应用 BIN：1,035,536 bytes
- SHA-256：`44E50A61C1B6725251616048C893F3E61A8E68DB9B14548B9FCD18E7D7AD0CBE`
- 配置核对：QVGA/Q15 预览、Octal PSRAM 80 MHz、摄像头 PSRAM DMA 已启用
- NVS 旧版 Wi-Fi 默认开启及照片 Q10 迁移：行为测试通过
- 模拟器：15 项通过；JPEG 预览抽样、照片存储、SD 恢复和 SCCB 主机测试通过
- 四套工程构建通过

固件位于 `build/n16r8_psram/esp32s3_camera.bin`，仅对应新版 R8 模组。此 BIN 尚未在实板测试；15 fps、PSRAM DMA 稳定性和 Wi-Fi 下的持续帧率需观察串口 `Preview display ... fps` 日志确认。
