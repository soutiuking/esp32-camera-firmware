# 模拟器：局部维护入口

实际目录 `D:/esp32-camera/simulator`，仅处理本地 UI 测试台与 Wi-Fi 上位机。布局/HTTP 路由先读 `server.py` 与 `web/`；进程生命周期读 `lab.py`、`launch.ps1`；C 桥接读 `native_bridge.c`、`build_native.py`。

模拟器通过 CAMERA_FIRMWARE_ROOT 选择固件，未设置时 build_native.py 默认新版 R2；当前 R8 验证需明确设为 `D:/esp32-camera/firmware/new/R8`。只在共享 C 逻辑确需更改时读取选中的固件文件，勿扫描全部四份。

验证：`python test_lab.py` 使用临时卡；先设置目标固件环境变量。启动 `python lab.py start`；入口 http://127.0.0.1:8765/lab。服务运行时 DLL 被占用，重编前只停止对应服务，不动其他 Python 进程或用户卡数据。模拟器不能证明实体 GPIO、电流、SPI 扫描或 SD 掉电行为。
