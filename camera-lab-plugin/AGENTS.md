# 相机实验室 MCP 插件：局部维护入口

实际目录 `D:/esp32-camera/camera-lab-plugin`。协议/工具参数与本地代理只读 `mcp_server.py`；插件注册读 `.codex-plugin/plugin.json`、`.mcp.json`；技能说明在 `skills/esp32-camera-lab/SKILL.md`，仅在相关任务需要时读取。

通过仓库旁边的 `simulator` 提供 loopback 服务，不包含固件源码。验证 stdio 的 initialize、ping、tools/list 即可检查注册，不要为了整理插件而启动真实相机或修改用户照片。涉及 API 才按需读 simulator 单个接口函数。
