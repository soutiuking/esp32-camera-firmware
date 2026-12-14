# 旧板 N16R8 实验固件：局部维护入口

实际工程：`D:/esp32-camera/firmware/old/R8`。仅修改本工程；2026-11-17 旧 PCB，关闭 PSRAM，LCD 占用 GPIO35/36/37。不要向其他板卡自动同步。单独工作区在仓库 `workspaces/old-r8.code-workspace`。

按问题先读目标模块，勿一次读取整个 main 或全部验证记录：

| 问题 | 首先读取 |
| --- | --- |
| 相机识别/采集 | `main/camera_service.c`，必要时 `camera_sccb.c` 与 `board.h` |
| LCD/预览 | `main/display.c`、`main/jpeg_preview.c` |
| 按键/菜单/设置 | `main/ui_model.c`、`main/ui_render.c`，持久化再读 `settings_store.c` |
| SD/照片命名/相册 | `main/sd_card.c`、`main/photo_store.c`、`main/photo_gallery.c` |
| 板上网页/热点 | `main/web_service.c`、`main/web/` |
| 调度与任务衔接 | 按函数定位 `main/app_main.c`，不必整文件读取 |

构建：在本目录运行 `tools/build.ps1`；只构建本工程。测试先选 `tests` 下对应模块脚本；存储主机测试为 `tests/run_host_tests.py --lcc-root E:/matlab-tools/sys/lcc64/lcc64`。不读取 `build*`、`managed_components`、旧固件或整个仓库，除非确需验证证据。

K1/GPIO14 菜单返回，K2/GPIO21 相册上一项，K3/GPIO47 设置下一项，K4/GPIO48 拍照确认。涉及 GPIO 的修改先核对本工程 `board.h`；不同板代 LCD 接线不能互换。
