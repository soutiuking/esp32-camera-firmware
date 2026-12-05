# ESP32-S3 相机工程

固件按硬件代际和模组完全分开。新版、旧版各有独立目录；每个目录内的 R8/R2 工程固定对应一种模组，分别打开、配置、构建和烧录，不能交叉使用启动文件或 BIN。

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
    $env:CAMERA_FIRMWARE_ROOT = (Resolve-Path firmware/new/R2).Path
    python simulator/test_lab.py

烧录请始终从对应板卡工程运行脚本，或导入该工程自己的 build/<module>/flasher_args.json。不要混刷不同板代、模组或 PSRAM 模式的文件。

首次启动默认开启 Wi-Fi；已有有效 NVS 记录中的 Wi-Fi 开关和照片质量保持原值。

新版 R8 当前默认使用 ST7789 实体屏和 480×320/Q9 平衡取景，实板测得 11.3–11.8 FPS；支持相册 K4 二次确认删除。配置、测试范围和硬件测量见 [R8 说明](firmware/new/R8/README.md)及[验证记录](firmware/new/R8/VALIDATION-VGA-DELETE.md)。源码与测试纳入 Git，编译固件和设备备份保留在本地构建目录。
