# 四按键独立检测固件

用于当前新版 N16R8 板的 K1–K4 排查，开机直接显示检测界面，无须按键进入菜单。
屏幕接线沿用本工程，不能将此 BIN 直接用于 LCD 接线不同的旧版 PCB。

## 控制变量

- 仅初始化 LCD 与按键 GPIO，UART 输出日志；保留屏幕与采样需要的 ESP-IDF 启动、时钟、PSRAM、FreeRTOS。
- 不调用 `board_init()`，不启用 LED PWM。摄像头、SD、LED 数字引脚设为无上下拉输入，不启动 XCLK。
- 不启动摄像头、SCCB、SDMMC、Wi-Fi、正常业务 UI、存储任务、JPEG 或 NVS，不修改设置与照片。
- 按键在 core 1 每 5 ms 采样，屏幕与 UART 在慢速显示任务中处理，完整计数通过单元素队列传递。屏幕每轮让出 100 ms，不阻塞按键采样。
- 外设电源由 PCB 决定，代码不能切断硬件固定供电；未启动驱动不等于器件物理断电。

## 操作和字段

开机松开全部按键等约一秒。依次按住 K1、K2、K3、K4 约 0.1–0.5 秒，松开约 0.1 秒，各重复 3–5 次。观察对应行的 `RAW:1 → 0 → 1` 和 `A/T` 计数。快速变化未必能直接看到，但已采到的边沿与计数会保留。

| 字段/状态 | 含义 |
| --- | --- |
| K1/IO14、K2/IO21、K3/IO47、K4/IO48 | 按键与 GPIO |
| RAW | 原始电平：1 松开，0 按下 |
| ST | 独立测试的稳定电平，按下与释放均需稳定 30 ms |
| A | 正常程序消抖函数的按下次数：按下 5 ms、释放 30 ms |
| T | 独立测试完成的稳定按下、松开周期数；开机已按住时，单纯松开不算通过 |
| edges | 采样观察到的原始变化次数，不是示波器级的全部电气边沿 |
| WAIT | 尚无变化，需实际操作；不自动判故障 |
| DOWN | 目前为低电平 |
| PASS | 至少完成一次稳定按下、松开，该次输入链路可用 |
| SHORT/RAW | 已有原始变化，尚无完整 30 ms 周期；继续正常长按确认 |
| LOW>5s | 连续低电平 5 秒，也可能是正常长按；松开观察 |

持续按住只增加一次按下计数；其他键仍可独立测试。小屏用 `RAW`、`LOW` 简写后两项。大屏计数按 1000 次、边沿按 100000 次循环显示，小屏计数按 100 次显示；UART 保留完整 32 位数值，复位后清零。

## 如何区分问题

| 实测结果 | 判断范围与下一步 |
| --- | --- |
| 检测版 A/T 递增、PASS，正常相机版失灵 | 最小环境输入可用；继续查业务状态、事件和外设运行时干扰，也要考虑供电/时序差异，不能排除全部硬件因素 |
| RAW/edges 变化、A 增加、T 不增加 | 已观察到短脉冲，尚无完整稳定周期；加长按压，检查接触抖动 |
| RAW 变化，稳定按住后 A 仍不增加 | 留存日志，检查脉冲持续时间与消抖，不凭屏幕刷新推断 |
| 反复按压 RAW 始终 1、edges 始终 0 | 未观察到拉低；测开关、焊点、接地、走线和 GPIO |
| 松开后 RAW 始终 0 | 查粘连、短路、漏电或 GPIO；无法自动定位具体器件 |

软件不能替代断电导通测量。已有 K2 断电按下不通的反馈，应按 [K2 配置排查记录](VALIDATION-K2-GPIO.md) 测 SW5 的正确触点与走线。

## 构建和恢复

```powershell
# 在 firmware/new/R8 目录执行
.\tools\build.ps1 -KeyTest
```

检测固件：`build/n16r8_psram_key_test/esp32s3_camera.bin`。
正常固件：`build/n16r8_psram/esp32s3_camera.bin`，构建时不加 `-KeyTest`。
两者使用独立构建目录与 sdkconfig；检测版默认开启 `CAMERA_KEY_TEST_ONLY`。

当前已有正常分区的板子，手动进入下载模式后仅更新应用：

```powershell
& 'C:\Espressif\tools\python\v5.4.4\venv\Scripts\python.exe' -m esptool --chip esp32s3 --port COM4 --baud 460800 --before no_reset --after watchdog_reset --connect-attempts 3 write_flash 0x10000 build/n16r8_psram_key_test/esp32s3_camera.bin
```

先关闭占用 COM4 的串口工具。按住 BOOT、短按 RESET/EN、松开 BOOT。
首次烧录或分区不同时，使用检测目录的 `flash_args` 烧录配套 bootloader 和分区。
测试后重新进入下载模式，烧录正常目录的应用恢复相机；四键不会触发拍照、删除或擦除。

## 验证范围

- `tests/run_key_test_tests.py` 使用实际检测模型和像素渲染器，覆盖四键、短脉冲、开机按住、长按、独立使用、释放恢复、时间回绕，以及两种屏幕尺寸的绘制边界。
- 实际编译清单的主组件不含正常 app_main、board、camera、SD、web、settings、storage_worker 源文件。
- 检测 ELF 无 `camera_service_init`、`esp_camera_init`、`sd_card_mount`、`esp_wifi_init`、`nvs_flash_init`、`board_init`、`ledc_timer_config` 或 `storage_worker_start` 已定义符号。
- 正常显示帧、相册提交和模拟器 20 项回归通过。

主机测试与编译不代表当前 K2 实物已通过，需刷入后实际操作四键。

本次检测版与正常版均编译通过，无 warning/error。检测 BIN 为 `0x3f660` 字节，
SHA-256：`77a86c65bf52fc806df3a0fd179e222effb2a10bb039599d4559f80ac18c880d`。
检测版尚未上板。
