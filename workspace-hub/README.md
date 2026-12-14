# ESP32 相机：按工程打开

当前 K2 问题已确认在开关。以后处理软件时，先选下面一个工程，再把该工程的真实源码目录交给 Codex；不用拖整个资料文件夹。

| 分类 | 内容 |
| --- | --- |
| `01-固件工程` | 新版 R8、新版 R2、旧版 R2、旧版 R8，各自独立文件夹和 VS Code 工作区 |
| `02-电脑工具` | 模拟器、SD 管理工具、串口烧录工具、MCP 插件，分别打开 |
| `03-硬件资料` | 原理图、嘉立创 EPRO、BOM 和硬件记录 |
| `04-历史归档` | 整理前副本、旧固件包和 EXE，保留查证，不继续在这里改源码 |
| `90-本地缓存` | 原 tmp 文件；根目录 `.venv` 为旧工具环境，原位保留 |

**常用：新版 R8 → `D:/esp32-camera/firmware/new/R8`。** 各分类中的 `.code-workspace` 只打开一个工程；目录链接指向同一份实际源码，不是复制。

统一 Git 位于 `D:/esp32-camera`，这个中文目录仅作导航和本地归档。详细的“症状 → 文件 → 测试”地图在 [PROJECTS.md](../esp32-camera/PROJECTS.md)，每个工程内的 `AGENTS.md` 提供精简上下文。

使用示例：“只处理新版 R8 的相册切换，先看 show_gallery_photo、storage_worker，保留其他模块。”模板见 `给Codex的任务模板.md`。

保存当前工程：

```powershell
git -C D:/esp32-camera status --short
git -C D:/esp32-camera add -- firmware/new/R8
git -C D:/esp32-camera commit -m "fix(r8): describe change"
```

先前保存点 `e6d1866` 包含整理前最新固件。整理前的旧工具源码和硬件原件也已存入 Git；原始 EXE/BIN/ZIP 只保留本地，不删除。`04-历史归档/整理记录.json` 记录移动位置。

兼容旧脚本的 `simulator`、`sd-card-manager`、`serial-flasher`、`camera-lab-plugin` 等根目录链接保留可用；日常从上面的分类入口进入。
