# 新板同步验证记录

日期：2026-11-30（Asia/Shanghai）。

已将用户报告测试通过的旧板代码改动同步到新版 Board1/P1 合并工程。细节见 [BOARD-SYNC-20261130.md](BOARD-SYNC-20261130.md)。

- GPIO4/5 SCCB：100 kHz，I2C1，禁用内部3.3 V上拉，复用外部2.8 V上拉总线。
- SD：400 kHz、分阶段诊断、正确命令错误日志、清理/复位后一次重试、避免重复时钟更新。
- 无卡相册K2重试/K4退出，按键调试信息；两种专测模式默认关闭。
- 新板引脚、显示源文件与同步前备份逐字节一致；LCD GPIO19/45、共用EN的软件复位、固定背光保持新板配置。

| Profile | PSRAM | 应用字节数 | 应用 SHA-256 |
| --- | --- | ---: | --- |
| n16r2_psram | 2 MB Quad / 40 MHz | 1029152 | `7d656604eadcfbfeeceb6a9575c177c8146f380b35b73be48c3d03644a1c3343` |
| n16r8_psram | 8 MB Octal / 80 MHz | 1033296 | `936838d1b3660e9c1846b04df57a4018298e6d28652e88fb97749ae5e2053557` |

两个Profile均ST7735正常相机模式，SD-only/POWER/LCD-only关闭；UART为日志入口、辅助USB控制台关闭。构建无编译warning/error，分区容量检查通过。

SCCB、SD恢复、UI导航、照片存储故障和新板ST7735共用EN启动测试均通过；选中新板源码的15项隔离相机实验室测试通过。

交付：`D:/esp32相机/新板固件_已同步IIC与SD_20261130/`，完整哈希与配置见 verification.json。没有烧录或擦除新板、未改eFuse；本轮编译/主机测试不替代新板电气和实机验证。

---

以下保留此前验证记录：
# 合并固件验证记录

日期：2026-11-29（Asia/Shanghai）。目标：最终 Board1/P1、默认 ST7735、ESP-IDF 5.4.4。对应原理图 `D:/esp32相机/esp相机2.pdf` SHA-256：`44837b35091e60badeb97aa56e700aed69d12a8d52a83b3a28a28c7b89022c27`。

## 构建结果

| Profile | PSRAM 配置 | 应用大小 | SHA-256 |
| --- | --- | ---: | --- |
| `n16r8_psram` | 8 MB Octal，80 MHz | 1032144 bytes | `40903632db094341d1cecaea42e65ac363b408ab68b9cd3bbbb5c47a6520265c` |
| `n16r2_psram` | 2 MB Quad，40 MHz | 1027984 bytes | `3bd2713f09520204f4cfab12143f49d055ae5a5892a188d4326e03f3140f7bca` |

两种配置均启用 `CONFIG_CAMERA_LCD_ST7735`，禁用辅助 USB Serial/JTAG 控制台，并通过应用分区容量检查。N16R8 与 N16R2 必须分别烧录各自目录内的 bootloader、分区表和应用，不能混用。

## 引脚基线

- LCD：SCLK GPIO19、MOSI GPIO45、RESET 与 MCU EN 共网、DC GPIO1、CS GPIO3、BLK 固定 3.3 V。
- SDMMC 1-bit：CMD GPIO38、CLK GPIO39、D0 GPIO40；SD CLK 不与 LCD SCLK 共用。
- 摄像头：GPIO35/36/37 未分配给 LCD，N16R8 可使用 Octal PSRAM。

最终原理图中 R6 上拉 CMD、R8 上拉 DAT0、R7 上拉 CLK，CMD 与 DAT0 接线正确。为提高不同 SD 卡的兼容性，DAT1、DAT2、DAT3 仍可分别增加约 10 kOhm 到 3.3 V；CLK 上拉 R7 可选择 DNP。

## 主机测试

- ST7735 软件复位、唤醒等待、隐藏清屏和 SPI 错误传播：通过。
- 320x240 到 160x120 缩放、边界与分块一致性：通过。
- JPEG 解码回调、RGB565、预览/相册边界与 SPI 失败：通过。
- 照片目录、序号、原始字节、卡满和写入故障：通过。
- 本地相机实验室 UI、K1-K4、消抖、设置、相册、网页和故障状态：15 项通过。

## 验证边界

本轮没有烧录、擦除或修改 eFuse。编译和主机测试不能证明真实 PSRAM 容量/时序、摄像头 FPC 与供电、SD 信号完整性、ST7735 色序/偏移、背光驱动电流或实机帧率；这些项目需在两种实际模组上分别验证。
