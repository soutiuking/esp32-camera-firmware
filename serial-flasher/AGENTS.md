# 串口烧录工具：局部维护入口

实际目录 `D:/esp32-camera/serial-flasher`。地址/文件校验、ESP-IDF 配置导入先读 `flasher_core.py`；窗口与串口操作先读 `esp32_flasher.py`。只改本工具，不自动修改固件、eFuse、板卡配置。

验证 `python -m unittest -v test_flasher`；打包才运行 `build.ps1`。测试只用临时文件和假设备，不对真实 COM 口执行写入。旧部署程序留在中文目录历史归档，通过兼容启动器运行。只有用户请求烧录时再访问真实设备。
