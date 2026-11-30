# 独立工程验证记录

## VS Code ESP-IDF 插件路径修复（2026-11-28）

插件的原始失败日志为中文工程路径下 Kconfig `FileNotFoundError` / `Failed to run kconfgen`，后续 Ninja 报 `build.ninja` 不存在。ESP-IDF 安装有效，无需重装。

实际工程已迁移至 `D:/esp32-camera/firmware-n16r8_dram`。旧路径是 Junction，源码不复制为两份。旧 build 保留于 build-before-vscode-fix-20261128；当前 build 为英文实际路径下全新生成，包含完整 Ninja/CMake 缓存、compile_commands 和 project_description。VS Code 的 IDF 版本、目标、Python UTF-8、sdkconfig 和独立 build 路径已配置。

- 本工程完整编译通过，`build/command-line-build.log` 无编译警告/错误。
- 目标配置与 PSRAM 模式已核对，应用分区大小检查通过。
- 当前应用 BIN：1027584 字节，SHA-256 `c7ee55a20b3bac54827af2eec1933ceaf823d9fef9d5151759fecba57d96e5f2`。
- 本工程命令行构建通过；已提供相同的插件配置，尚未在 R8 窗口点击插件按钮。
- 迁移后的模拟器 13 项行为测试通过；用户虚拟照片和设置未重置。

VS Code 请打开本节英文实际路径，或使用资料目录中对应的 code-workspace / open-*-vscode.cmd 入口。本轮没有烧录、擦除或操作 eFuse。

以下为迁移前验证记录，里面的旧目录和哈希仅供历史追溯。


日期：2026-11-28（Asia/Shanghai）。目标：`n16r8_dram`，ESP-IDF 5.4.4。

- 独立完整编译与后续重新配置构建成功，最终 `build/build.log` 无警告或错误。
- 源码、main 网页资产、sdkconfig、依赖锁和 managed_components 均位于本工程；没有引用另一工程或历史归档源码。
- 构建暂存目录：`C:/Users/Lenovo/AppData/Local/esp32-camera-build/source-7ad9df4f9803`。两个工程使用不同暂存与 build 目录，已实际同时构建。
- 已核对 `CONFIG_CAMERA_BOARD_N16R8_DRAM=y`，PSRAM 关闭；隐藏模组选择，CMake 校验固定目标。分区容量检查通过。
- 应用 BIN：**1027584 字节**；SHA-256：`0b3413bfe7db955f929f41c777e5ea06b11bcb3b05b04bbd8cadfc65a7699d5a`。
- bootloader、partition-table、应用 BIN 均与本工程暂存产物逐字节一致，`flasher_args.json` 的应用地址为 0x10000。
- 模拟器以本工程为 CAMERA_FIRMWARE_ROOT 的 13 项行为测试通过；照片存储主机测试及实际 JPEG 显示回调测试通过。使用隔离临时目录，保留用户虚拟卡。

只进行目录拆分、配置固定、主机测试与编译，没有烧录、擦除或更改 eFuse。硬件验证边界仍见 HARDWARE.md。拆分前的结果见 VALIDATION-history.md。
