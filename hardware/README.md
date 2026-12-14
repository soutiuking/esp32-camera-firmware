# 硬件资料

- `schematics/esp32-camera-new.pdf`：新版原理图，2026-11-29。
- `schematics/esp32-camera-old.pdf`：旧版原理图，2026-11-17。
- `design/`：原始嘉立创 EPRO、BOM。文件保留原名和原始内容。
- `notes/`：历史引脚核对、复盘。旧记录的接线与路径不作为当前配置。
- `reference/`：原始参考 PDF，按问题需要阅读。

固件工程地图见仓库 PROJECTS.md。当前 K2 问题由用户确认在开关；四键最小检测固件位于新版 R8 的 KEY-TEST.md。

FPC 连接器需为 24 Pin / 0.5 mm 抽屉上接；改翻盖下接时，电气脚序对称反转 1↔24…12↔13，固定脚不计入。
