# 单工程维护

- 先确定目标工程，只读取目标目录的 `AGENTS.md`。若用户未指定，按症状查 `PROJECTS.md`，不要递归读取全仓库或全部 README。
- 四个固件工程互相独立：`firmware/new/R8`、`firmware/new/R2`、`firmware/old/R2`、`firmware/old/R8`。一次任务只改一个，除非用户明确要求同步。
- 电脑工具分别是 `simulator`、`sd-card-manager`、`serial-flasher`、`camera-lab-plugin`；硬件资料在 `hardware`。不要复制工程建立第二份维护源码。
- 优先用 `rg <词> <目标工程>/main` 定点搜索。默认不读 `archive`、`build*`、`managed_components`、`tmp`、日志和二进制；确需历史/依赖证据时再明确指定路径。
- 只有构建或验证需要时才读取对应脚本；测试按模块选择，不因整理文档而重编全部固件。
- 若从 `D:/esp32相机` 的目录链接进入，命令使用目标工程说明中的实际 `D:/esp32-camera/...` 路径。以实际目录为准，早期 skill 文档的 `firmware-unified` 等路径已过时。
- Git 统一保存在仓库根目录，但提交按工程列出路径，不顺带提交其他工程。不要未经请求推送、改写历史或烧录。

本机 K2 已由用户确认问题在开关；后续没有新证据时，不重复展开软件烧坏按键的推测。按键检测模式和验证边界见新 R8 的 `KEY-TEST.md`。
