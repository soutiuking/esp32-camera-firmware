# 按问题选择工程

实际源码与统一 Git：`D:/esp32-camera`。中文目录 `D:/esp32相机` 是分类入口和本地归档，打开其中工作区会进入下面的真实源码目录。

| 要处理什么 | 只打开这个目录 | 工作区 |
| --- | --- | --- |
| 当前新版 N16R8 相机、屏幕、按键、相册 | `firmware/new/R8` | [新版 R8](workspaces/new-r8.code-workspace) |
| 新版 N16R2 相机 | `firmware/new/R2` | [新版 R2](workspaces/new-r2.code-workspace) |
| 旧 PCB 的 N16R2 | `firmware/old/R2` | [旧版 R2](workspaces/old-r2.code-workspace) |
| 旧 PCB 的 N16R8 实验版，无 PSRAM | `firmware/old/R8` | [旧版 R8](workspaces/old-r8.code-workspace) |
| 电脑模拟器、浏览器测试台、Wi-Fi 上位机 | `simulator` | [模拟器](workspaces/simulator.code-workspace) |
| 电脑读卡器照片管理 | `sd-card-manager` | [SD 管理](workspaces/sd-card-manager.code-workspace) |
| 电脑串口烧录工具 | `serial-flasher` | [烧录工具](workspaces/serial-flasher.code-workspace) |
| 相机实验室 MCP 插件 | `camera-lab-plugin` | [实验室插件](workspaces/camera-lab-plugin.code-workspace) |
| 原理图、BOM、嘉立创工程 | `hardware` | [硬件资料](workspaces/hardware.code-workspace) |

每个工作区只有一个文件夹，里面的 `AGENTS.md` 是简短维护入口。历史副本在 `archive/workspace-before-20261214`，不是当前工程。

## 新 R8 对症定位

| 症状/任务 | 首先读取 | 仅需时追加 |
| --- | --- | --- |
| 相机识别、采集尺寸、接收帧异常 | `main/camera_service.c` | `camera_sccb.c`、`board.h` |
| 动态预览撕裂、帧率 | `main/display.c`、`main/jpeg_fixed_preview.c` | `app_main.c` 中 `camera_preview_task` |
| 照片与 UI 不同步 | `app_main.c` 中 `show_gallery_photo` / `draw_ui`、`jpeg_preview.c` | `ui_display.c` |
| 相册加载/删除、缩略图 | `main/storage_worker.c`、`photo_gallery.c` | `photo_thumb_cache.c`、`photo_thumbnail.c` |
| 四键独立检测 | `main/key_test_main.c`、`key_test_model.c` | `key_test_render.c`、`KEY-TEST.md` |
| 正常按键行为、菜单或设置保存 | `main/ui_model.c` | `settings_store.c`、`ui_render.c` |
| TF 挂载/读写失败 | `main/sd_card.c`、`photo_store.c` | `storage_worker.c` |
| 板上网页/热点/MJPEG | `main/web_service.c`、`main/web/` | `photo_access.c` |

示例：只修新 R8 相册时，给 Codex 打开 `D:/esp32-camera/firmware/new/R8`，说明“只检查相册显示与加载”。不需要拖入仓库根目录、旧工程或历史安装包。

## 保存与本地目录

```powershell
git -C D:/esp32-camera status --short
git -C D:/esp32-camera add -- firmware/new/R8
git -C D:/esp32-camera commit -m "fix(r8): describe the change"
```

整理前当前开发代码保存点：`e6d1866`。整理前中文目录源码/硬件原件另有快照提交；详情见 `git log --oneline` 和 `archive/workspace-before-20261214/snapshot-manifest.json`。

分类入口可由 `tools/organize-workspace.ps1` 重建。实际源码不移动；本地旧副本与发行包移动到中文目录的 `04-历史归档`，操作记录位于该目录的 `整理记录.json`。
