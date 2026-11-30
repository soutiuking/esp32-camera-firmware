## 供电隔离对照与直接读卡工具（2026-11-30）

实际供电为3.3 V/0.4 A直接接3.3 V网络，摄像头接入后约1.7 V；实际电流与CC/CV未提供，未确认根因。
新增CAMERA_POWER_DIAGNOSTIC模式：未初始化LCD/SD/Wi-Fi，SCCB/DVP输入无上下拉，XCLK保持0；K4后只启动一次摄像头，无自动重试。硬件供电固定、RESET共用EN、PWDN硬件下拉，不能软件断电。
供电模式构建通过，应用263904 bytes，SHA256 8645808432c3bf91987c2248a489a452ffa262c031eb91b8e1a6bd25d94dcab4。无编译warning/error，分区检查通过；未实板测试。
另交付电脑读卡器SD卡图片管理EXE，支持兼容JPEG转换、相机批次命名、浏览/预览、导出和回读校验；12项文件测试、打包EXE预览检查通过，无真实卡写入。源码D:/esp32相机/sd-card-manager。
交付目录D:/esp32相机/相机排查与读卡工具_20261130。

## GPIO4/5 外部 2.8V 上拉修正（2026-11-30）

用户确认SD故障是GPIO39/40连锡，清理后恢复。正常相机程序改为应用创建SCCB总线，禁止内部3.3V上拉，使用R11/R12外部2.8V上拉；摄像头以已有总线接口接入，模式切换/失败重试不重新启用内部上拉。详见 SCCB-2V8-FIX.md。

run_sccb_tests.py 通过；正常固件构建无编译warning/error，应用1035232 bytes，分区检查通过。本轮未刷板，未确认实测电压恢复。交付包 verification.json 含哈希。

## SD 分阶段诊断与时序兼容性调整（2026-11-30）

根据用户实机日志：旧板 N16R2、ST7789/GPIO37/35/36、SDMMC 400 kHz，卡识别期间发生时钟更新超时 0x107，尚未进入 FAT 挂载。未确认硬件根因。

已增加总线释放/100 ms 稳定等待、400 kHz 连续空闲时钟/10 ms、识别命令跟踪、分阶段 FAT/VFS 挂载、失败资源清理与完整 host 复位后一次低速重试；新增独立 SD-only 配置。

- 普通 build 编译通过，应用 1034528 bytes，SHA-256 `47297a32bcce720ea5a962c77301e33bab183f5f2dc5d5cfcf19355e94ec665f`。
- build-sd-test 编译通过，应用 347344 bytes，SHA-256 `c7a93df455e93a6b15fe3e84de358d162989b02a3e9952be6bb1273312efe859`。
- 两套均 ST7789、N16R2 Quad PSRAM、SD 400 kHz；普通 sdkconfig 保持非测试模式。两次最终构建无编译 warning/error，分区容量检查通过。
- `python tests/run_sd_tests.py`、`python tests/run_host_tests.py --lcc-root E:/matlab-tools/sys/lcc64/lcc64` 均通过。
- 整包合并 BIN 的各段与同包 flasher_args 对应源 BIN 已逐字节验证；文件哈希见 `D:/esp32相机/SD读卡诊断_N16R2_20261130/verification.json`。
- 详细定位及操作见 [SD-DIAGNOSTIC.md](SD-DIAGNOSTIC.md)。没有烧录/格式化/硬件实测；不能宣称已修复实板读卡故障。

# 独立工程验证记录

当前最新变更：ST7735 正常模式取消启动彩条、先清黑并绘制提示再开启背光、首帧优先于 SD/Wi-Fi；本轮构建与 15 项本地测试通过。当前产物哈希和边界见 SCREEN-ST7735-VALIDATION.md。

最新临时屏变更：新增 ST7735/ST7735S 与显示层缩放；三种配置构建通过，当前 build 为 ST7735 相机版。记录见 [SCREEN-ST7735-VALIDATION.md](SCREEN-ST7735-VALIDATION.md)，操作见 [SCREEN-ST7735.md](SCREEN-ST7735.md)。下方为先前构建记录。

## VS Code ESP-IDF 插件路径修复（2026-11-28）

插件的原始失败日志为中文工程路径下 Kconfig `FileNotFoundError` / `Failed to run kconfgen`，后续 Ninja 报 `build.ninja` 不存在。ESP-IDF 安装有效，无需重装。

实际工程已迁移至 `D:/esp32-camera/firmware-n16r2_psram`。旧路径是 Junction，源码不复制为两份。旧 build 保留于 build-before-vscode-fix-20261128；当前 build 为英文实际路径下全新生成，包含完整 Ninja/CMake 缓存、compile_commands 和 project_description。VS Code 的 IDF 版本、目标、Python UTF-8、sdkconfig 和独立 build 路径已配置。

- 本工程完整编译通过，`build/command-line-build.log` 无编译警告/错误。
- 目标配置与 PSRAM 模式已核对，应用分区大小检查通过。
- 当前应用 BIN：1033152 字节，SHA-256 `da6bdd628c59d32f1cd4bc7abaa0d23b7ec6e966e880ad2f4bd715ec4ce4db1b`。
- VS Code esp-idf 配置文件内实际点击状态栏“构建项目”，返回 **Build Successful**。
- 迁移后的模拟器 13 项行为测试通过；用户虚拟照片和设置未重置。

VS Code 请打开本节英文实际路径，或使用资料目录中对应的 code-workspace / open-*-vscode.cmd 入口。本轮没有烧录、擦除或操作 eFuse。

以下为迁移前验证记录，里面的旧目录和哈希仅供历史追溯。


日期：2026-11-28（Asia/Shanghai）。目标：`n16r2_psram`，ESP-IDF 5.4.4。

- 独立完整编译与后续重新配置构建成功，最终 `build/build.log` 无警告或错误。
- 源码、main 网页资产、sdkconfig、依赖锁和 managed_components 均位于本工程；没有引用另一工程或历史归档源码。
- 构建暂存目录：`C:/Users/Lenovo/AppData/Local/esp32-camera-build/source-5b2c7f2c25f4`。两个工程使用不同暂存与 build 目录，已实际同时构建。
- 已核对 `CONFIG_CAMERA_BOARD_N16R2_PSRAM=y`，Quad PSRAM/40 MHz、2 MB 配置；隐藏模组选择，CMake 校验固定目标。分区容量检查通过。
- 应用 BIN：**1033152 字节**；SHA-256：`85ff7a09ccebb4d391c0096c2ce575c988a0c8c5210bfc211bebf3d84f73f61e`。
- bootloader、partition-table、应用 BIN 均与本工程暂存产物逐字节一致，`flasher_args.json` 的应用地址为 0x10000。
- 模拟器以本工程为 CAMERA_FIRMWARE_ROOT 的 13 项行为测试通过；照片存储主机测试及实际 JPEG 显示回调测试通过。使用隔离临时目录，保留用户虚拟卡。

只进行目录拆分、配置固定、主机测试与编译，没有烧录、擦除或更改 eFuse。硬件验证边界仍见 HARDWARE.md。拆分前的结果见 VALIDATION-history.md。
