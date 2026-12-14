# 新版 N16R8 相机：局部维护入口

实际工程：`D:/esp32-camera/firmware/new/R8`。仅修改本工程；新版 PCB，8 MB Octal PSRAM。不要向其他板卡自动同步。单独工作区在仓库 `workspaces/new-r8.code-workspace`。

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

当前取景 HVGA 480×320/Q9，ST7789 320×240，SPI 40 MHz。显示驱动已恢复 Git f5e6675 的 16 行横带实现；不要重引入已撤回的纵带差异刷新。K2 问题已由用户确认在开关。

更细定位：预览旋转/缩放 `jpeg_fixed_preview.c`；照片/UI 同帧提交 `app_main.c` 的 `show_gallery_photo` / `draw_ui`；异步加载 `storage_worker.c`，缩略图 `photo_thumb_cache.c` / `photo_thumbnail.c`。只读与任务相符的这些文件。

四键检测只读 `key_test_main.c`、`key_test_model.c`、`key_test_render.c`，构建 `tools/build.ps1 -KeyTest`，输出 `build/n16r8_psram_key_test`；说明按需读 `KEY-TEST.md`。检测入口不启动相机、SD、Wi-Fi、NVS、LED PWM。

模块验证：显示 `run_display_frame_tests.py`；相册呈现 `run_gallery_present_tests.py`；真实 JPEG `run_fast_jpeg_tests.py`；按键检测 `run_key_test_tests.py`；存储 `run_host_tests.py` / `run_gallery_delete_tests.py`；UI `run_ui_navigation_tests.py`。脚本均在 `tests/`。改共享 UI 后再用根目录 simulator/test_lab.py，并明确 CAMERA_FIRMWARE_ROOT 指向本工程。
