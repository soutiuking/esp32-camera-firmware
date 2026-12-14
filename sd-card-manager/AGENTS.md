# SD 卡管理工具：局部维护入口

实际目录 `D:/esp32-camera/sd-card-manager`。照片扫描、命名、复制先读 `card_core.py`；窗口交互先读 `card_manager.py`；按需读 `使用说明.md`。这是电脑读卡器工具，不是 ESP32 的 SD 驱动。

在本目录验证 `python -m unittest -v test_card_core`；仅需打包时运行 `build.ps1`。不要为普通 UI 修改重打 EXE，不要修改相机固件或归档中的另一份工具源码。已部署旧 EXE 留在中文目录的历史归档，通过兼容启动器运行。
