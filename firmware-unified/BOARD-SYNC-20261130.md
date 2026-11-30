# 新板代码同步记录（2026-11-30）

来源：用户确认已测试通过的旧板 N16R2 工程 `D:/esp32-camera/firmware-n16r2_psram`。
目标：新版 Board1/P1 合并工程 `D:/esp32-camera/firmware-unified`，同时用于 N16R2 和 N16R8。

## 本次同步

| 改动 | 新板实现 |
| --- | --- |
| 摄像头 IIC/SCCB 电压设置 | 新增 camera_sccb.c/h；GPIO4/5，I2C port1，100 kHz；内部3.3 V上拉显式关闭，使用外部R11/R12到2.8 V上拉 |
| 摄像头模式切换/重试 | esp_camera 使用已建立的总线；驱动仅移除设备句柄，应用保留总线，避免重新开启内部上拉；建立失败时清理可能恢复的默认上拉 |
| SDMMC初始化和失败恢复 | 保留1-bit及IDF主机回收标志；未用D1~D7置NC；100 ms稳定等待、连续空闲时钟，避免同设置重复时钟更新；分阶段报告识别/FAT/目录错误，清理并复位host后以400 kHz重试一次 |
| SD错误日志 | 同时检查transport返回值与cmd->error，失败不输出残留响应值；不自动格式化 |
| SD配置 | 两个Profile及defaults均采用已测试的400 kHz；menuconfig仍可调速 |
| 相册无卡操作 | K2在无卡相册重试；K4退出相册；K1菜单/返回不依赖摄像头或卡是否正常 |
| 调试信息 | 同步按键电平、消抖事件和页面切换日志 |
| 可选诊断模式 | SD-only、POWER诊断模式均加入Kconfig，正常固件默认关闭 |

## 新板专属设置

- LCD SCLK=GPIO19，MOSI=GPIO45，DC=GPIO1，CS=GPIO3；RESET共用MCU EN，不通过GPIO驱动；ST7735保留软件复位及唤醒等待。
- 背光固定接3.3 V，新板display_backlight在GPIO=-1时不操作引脚。供电诊断日志明确背光仍常亮，不声称能用软件关闭。
- N16R8保持8 MB Octal PSRAM/80 MHz，N16R2保持2 MB Quad PSRAM/40 MHz；两个Profile均使用PSRAM照片缓冲、独立bootloader和应用。
- N16R8 UI保持profile=2及8 MB标识，未套用旧板R8禁用PSRAM分支。
- 本轮保留新板现有ST7735屏幕配置。没有把旧板ST7789/硬复位/背光GPIO46配置复制过来。
- 原始新板源码与配置快照保存在 diagnostics/before-board-sync-20261130/。

## 验证

真实C源码主机测试：SCCB外部上拉/初始化失败/重试/总线复用；SD时钟设置缓存、传输错误与命令错误区分、超时恢复、FAT/VFS清理；无卡相册重试与退出；照片存储编号/原字节/同步写入故障；新板共用EN的软件复位，均通过。

设置 CAMERA_FIRMWARE_ROOT=D:/esp32-camera/firmware-unified 后，隔离临时目录的15项相机实验室测试通过。未重置用户的虚拟卡与设置。模拟器验证UI、存储、网页合同，不能验证电气时序。

两个Profile的构建结果、当前配置及文件哈希见本次交付目录 verification.json。构建后分别确认新I2C驱动、port1、SD=400 kHz，SD-only/POWER/LCD-only模式关闭，屏幕和PSRAM配置匹配。

用户报告旧板测试通过；本轮只同步源码、运行本地测试和编译，没有烧录新板，没有擦除或修改eFuse。新板的实物电压与完整功能仍需按新板固件验证。

## 烧录

交付 `D:/esp32相机/新板固件_已同步IIC与SD_20261130/` 中，`N16R2` 与 `N16R8` 各自是一套文件。优先在烧录工具导入对应目录的 `flasher_args.json`；或仅更新应用：该目录 `esp32s3_camera.bin` 烧录地址 **0x10000**，前提是板上已有相同模组配置的匹配bootloader及分区表。

N16R2与N16R8不可混刷；本包用于LCD GPIO19/45的新板，不适用于GPIO35/36/37的旧板。

启动时应看到：

```
camera_sccb: SCCB GPIO4/5: internal 3.3V pullups OFF; external R11/R12 to 2.8V
```

GPIO4/5的IO DUMP应为Pullup:0。仅关闭内部上拉不生成2.8 V，真实空闲电压仍由外部上拉电源及电路决定。
