# ESP32-S3 相机工程

新版、旧版固件及电脑工具统一在本仓库管理。当前经过同步验证的版本为 `v0.4.1`，发布记录见 [CHANGELOG.md](CHANGELOG.md)，版本操作见 [VERSIONING.md](VERSIONING.md)。

| 目录 | 用途 |
| --- | --- |
| [firmware-unified](firmware-unified/README.md) | 新版主工程；N16R2 / N16R8 两个配置；LCD GPIO19/45 |
| [firmware-n16r2_psram](firmware-n16r2_psram/README.md) | 旧板 N16R2 独立工程；LCD GPIO35/36/37 |
| [firmware-n16r8_dram](firmware-n16r8_dram/README.md) | 旧板 N16R8 实验工程；PSRAM 禁用，需核对硬件边界 |
| [sd-card-manager](sd-card-manager/使用说明.md) | 电脑读卡器直接导入、预览、导出 SD 卡图片 |
| [simulator](simulator/README.md) | 编译实际固件 C 核心的本地 UI / 存储测试台 |
| [serial-flasher](serial-flasher/README.md) | Windows ESP32 图形烧录工具源码 |

## 新板构建

使用 ESP-IDF 5.4.4，在仓库根目录运行：

```powershell
.\firmware-unified\tools\build.ps1 -Profile n16r2_psram
.\firmware-unified\tools\build.ps1 -Profile n16r8_psram
```

当前新板配置使用 ST7735、400 kHz SDMMC；GPIO4/5 的内部 3.3 V 上拉关闭，由板上电阻上拉至 2.8 V。摄像头识别、拍照切换和重试复用同一 SCCB 总线。

两种模组必须烧录各自的 bootloader、分区表和应用。新旧板屏幕引脚不同，不可混刷。细节见对应工程的 HARDWARE.md 和 VALIDATION.md。

## 电脑工具

Python 3.11 环境下：

```powershell
python -m pip install -r sd-card-manager/requirements.txt
python sd-card-manager/card_manager.py
python -m unittest discover -s sd-card-manager -p "test_*.py" -v
```

Windows 下运行 `sd-card-manager/build.ps1` 可生成独立 EXE；`serial-flasher/build.ps1` 构建烧录工具。工具写入前由用户选择目标盘符，不会自动格式化 SD 卡。

## 本地验证

```powershell
python firmware-unified/tests/run_host_tests.py --lcc-root 'E:/matlab-tools/sys/lcc64/lcc64'
python firmware-unified/tests/run_sccb_tests.py
python firmware-unified/tests/run_sd_tests.py
$env:CAMERA_FIRMWARE_ROOT = (Resolve-Path firmware-unified).Path
python simulator/test_lab.py
```

Windows 主机 C 测试默认使用本工作站 LCC 编译器；照片存储测试也支持 Linux/macOS 的 `cc`。本地模拟器测试不会访问实际板卡。

构建产物、托管依赖、临时诊断备份、实际卡数据和机器专属 IDE 设置不进入 Git。ESP-IDF 组件版本由各工程的 `dependencies.lock` 与 `main/idf_component.yml` 锁定，首次构建会下载。既有文档中的 `D:/...` 路径是原工作站记录，克隆到其他目录时以本仓库内相对目录为准。
