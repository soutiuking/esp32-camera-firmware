# ESP32-S3 相机工程

**先选一个工程再开始修改：[工程与问题定位地图](PROJECTS.md)。** `workspaces/` 中每个工作区只打开一个固件或电脑工具；各工程 `AGENTS.md` 提供精简上下文。统一 Git 保留在本仓库，历史副本不作为维护源码。中文资料目录通过 `tools/organize-workspace.ps1` 建立分类入口。

固件按硬件代际和模组完全分开。新版、旧版各有独立目录；每个目录内的 R8/R2 工程固定对应一种模组，分别打开、配置、构建和烧录，不能交叉使用启动文件或 BIN。

## 原理图与 FPC 连接器

两版原理图均纳入 Git，保留原始 PDF 内容：

| 硬件版本 | 原理图 | 原始文件 | 对应固件 |
| --- | --- | --- | --- |
| 旧版 Board1 / P1，2026-11-17 | [旧版原理图](hardware/schematics/esp32-camera-old.pdf) | `esp相机.pdf` | `firmware/old/` |
| 新版 Board1_1 / P1，2026-11-29 修订 | [新版原理图](hardware/schematics/esp32-camera-new.pdf) | `esp相机2.pdf` | `firmware/new/` |

**摄像头 FPC 连接器需选用抽屉式上接触（抽屉上接），24 Pin、0.5 mm 间距。** 如果需要使用**翻盖式下接触（翻盖下接）**，需对称修改引脚顺序，并同步调整原理图引脚与 PCB 封装/网络的对应关系：24 个电气触点按 `1 ↔ 24、2 ↔ 23、…、12 ↔ 13` 反转，即 `新脚号 = 25 - 原脚号`。固定/屏蔽焊脚按实际连接器封装处理，不计入这 24 个电气触点的反转。

## 固件目录

| 代际 | 模组 | 工程目录 |
| --- | --- | --- |
| 新版 Board1/P1 | N16R8，8 MB Octal PSRAM | [firmware/new/R8](firmware/new/R8/README.md) |
| 新版 Board1/P1 | N16R2，2 MB Quad PSRAM | [firmware/new/R2](firmware/new/R2/README.md) |
| 旧版原板 | N16R2，2 MB Quad PSRAM | [firmware/old/R2](firmware/old/R2/README.md) |
| 旧版原板实验 | N16R8，关闭 PSRAM | [firmware/old/R8](firmware/old/R8/README.md) |

每个工程可单独在 VS Code 打开，并有自己的 build、依赖锁、配置、烧录任务和文档。新版工程双击各自的 open-vscode.cmd，在 VS Code 运行对应的 N16R8/N16R2: Build + Flash + Monitor 任务。

## 电脑工具

- [SD 卡图片管理](sd-card-manager/使用说明.md)：通过电脑读卡器导入、预览和导出图片。
- [本地相机模拟器](simulator/README.md)：使用固件 C 核心测试 UI 和存储，不连接实板。
- [串口烧录工具](serial-flasher/README.md)：图形化导入 ESP-IDF 烧录配置。

## 构建与验证

在仓库根目录运行：

    .\firmware\new\R8\tools\build.ps1
    .\firmware\new\R2\tools\build.ps1
    python firmware/new/R8/tests/run_host_tests.py
    python firmware/new/R8/tests/run_sd_tests.py
    python firmware/new/R8/tests/run_thumbnail_tests.py
    $env:CAMERA_FIRMWARE_ROOT = (Resolve-Path firmware/new/R2).Path
    python simulator/test_lab.py

烧录请始终从对应板卡工程运行脚本，或导入该工程自己的 build/<module>/flasher_args.json。不要混刷不同板代、模组或 PSRAM 模式的文件。

首次启动默认开启 Wi-Fi；已有有效 NVS 记录中的 Wi-Fi 开关和照片质量保持原值。

新版 R8 当前默认使用 ST7789 实体屏和 480×320/Q9 平衡取景，实板测得 11.3–11.8 FPS；支持相册 K4 二次确认删除，以及设置第 8 项“取景信息”开关分辨率/画质/FPS 信息条并断电保存。相册扫描/加载已移入 FreeRTOS 存储任务，新照片带 `.THM` 预览侧车并预热最新一张到 256 KiB PSRAM 缓存，网页预览读侧车、下载仍取原图；SD 初始频率尝试 20 MHz 并回退到 4 MHz/400 kHz。配置、测试范围和硬件测量见 [R8 说明](firmware/new/R8/README.md)、[异步相册验证](firmware/new/R8/VALIDATION-ASYNC-THUMB.md)及[此前验证记录](firmware/new/R8/VALIDATION-VGA-DELETE.md)。源码、原理图与测试纳入 Git，编译固件和设备备份保留在本地构建目录。
