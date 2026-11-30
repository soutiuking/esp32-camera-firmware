# 验证记录

日期：2026-11-26（Asia/Shanghai）。本记录区分编译、主机测试与实物验证。

## 当前版本 0.3.0：网页上位机、持久化与显示优化

两种配置均使用 ESP-IDF 5.4.4 顺序重新配置并构建成功，最终日志无 `warning:`、`error:` 或 `FAILED:`。以下为当前产物，后文 0.2.0 和首版数据仅作历史记录。

| 配置 | 应用 BIN 字节数 | SHA-256 |
| --- | ---: | --- |
| n16r8_dram | 1027584 | `28b648fb0bb30d15d89798ba38ccac30edcd8bb7a9fbf50af72e45269d644678` |
| n16r2_psram | 1033152 | `82e0bd888001f77f472dc89d6e2362d1d6b30f1b228d695fd6732efd05dac02d` |

已核对：R8 PSRAM 关闭；R2 2 MB Quad/40 MHz；三款 OV 传感器启用；Wi-Fi 静态接收缓冲 4、动态收/发各 8，AMPDU 关闭。应用均小于 3 MiB 分区，BIN 包含最新网页资产。构建脚本显式重新配置，避免已保存 sdkconfig 与生成头文件不同步。

- 本地行为测试 **13 项通过**：导航、消抖、长按、实际 JPEG 保存、分组及重启、最新 96 张索引、错误处理，以及默认 LED20%/Wi-Fi 关闭、设置持久化/校验损坏/写入失败、640×480 照片与 320×240/Q15 预览参数分离、整帧 UI 与板端四行 UI 遮罩/像素完全一致、61 张照片分页不重不漏、严格路径检查、只读网页及下载原字节。
- `tests/run_host_tests.py` 存储测试通过：编号边界、短写/EINTR、同步/改名失败清理和原文件保护。
- `tests/run_preview_tests.py` 编译实际 `jpeg_preview.c`，用 ROM 输入及 SPI 输出桩验证 RGB565 字节序、MCU 条带合并/小块回退、160×120 二倍放大、635×477 图像缩小后的边缘/居中和 SPI 失败传播。此测试不运行真实 S3 ROM 解码或 SPI 总线。
- 浏览器实际验证测试台设置页、只读上位机相册、原图预览和选择；实际点击下载取得 **8310 字节** JPEG，与虚拟卡原文件逐字节一致。两页控制台未观察到脚本错误。
- MCP 0.3.0 通过 UTF-8 stdio 初始化、四工具列表、实时状态和 PNG 返回检查；修正 Windows 默认代码页导致中文响应不符合 UTF-8 的问题。
- 打包与已安装的技能均通过 `quick_validate.py`。截图 `../simulator/screenshots/ui-overview.png` 为本版共享 C 核心输出。

板端代码包含 Wi-Fi AP/HTTP 原图下载、NVS 设置、LED PWM 和独立取景/拍照配置，但本轮 **没有烧录或连接实板**。实际热点连接、吞吐、NVS 物理断电恢复、LED 电流/视觉亮度、两路缓冲的内存余量和最终取景帧率均需实物测试。网页快照采用低频请求以减少开销，无线下载仍会影响相机性能；R8 的内部 PSRAM 引脚复用限制仍然成立。

## UI 与本地插件版本 0.2.0（历史）

最终按键修订为 K4/SW6/GPIO48 拍照，K1 菜单/返回、K2 相册/上一项、K3 设置/下一项。四键共用 30 ms 稳定电平消抖，固件每 5 ms 采样。

本次新增中文 UI、运行时拍摄设置、SD 相册索引和文件分块解码回看。`ui_model.c`、`ui_render.c`、`ui_pixels.c`、`photo_store.c`、`photo_gallery.c` 同时用于板端与本地预览 DLL。

- 更新后的 N16R8 DRAM 版编译通过，应用 BIN 为 **398064 字节**。
- 更新后的 N16R2 Quad PSRAM 版编译通过，应用 BIN 为 **403184 字节**。
- 两个最终构建日志无 `warning:`、`error:` 或 `FAILED:`。
- 本地 `simulator/test_lab.py` 的 **8 项行为测试全部通过**：按键映射和设置、完整 JPEG 保存/重启/回看、抖动和长按、失败不创建照片、R8 限制、最新 96 张有界相册及无效文件名筛选、各页面渲染，以及本机 HTTP 状态/PNG/错误请求/跨来源写入拒绝。
- 插件 MCP 已通过真实 stdio 初始化、通知、工具列表、状态读取和 PNG 图像返回检查。四个工具为 `camera_state`、`camera_key`、`camera_environment`、`camera_screenshot`；当前会话没有自动注册新工具。
- `$esp32-camera-lab` 技能通过官方 `quick_validate.py`，并安装在本机技能目录；未改写全局 MCP 配置。
- 浏览器实际操作已验证本地预览加载、K4 拍照和 K2 回看，并检查中文像素 UI；四种状态截图在 `../simulator/screenshots/`。

这些验证不证明 R8 内存引脚可安全动态复用，不代替真实 JPEG 编码、SD 写入耐久性、FPS、供电及电气时序验证。以下首版尺寸和哈希记录保留为历史数据，不适用于 0.2.0 产物。

## 首版编译与链接历史：通过

使用本机 ESP-IDF 5.4.4、Xtensa GCC 14.2.0（esp-14.2.0_20260121）。项目依赖锁定为 esp32-camera 2.1.3、esp_jpeg 1.3.2。两个最终构建日志均未发现编译警告或错误。

| 配置 | 应用 BIN 大小 | 内存配置 | JPEG 缓冲 |
| --- | --- | --- | --- |
| n16r8_dram | 383840 字节 | PSRAM 关闭，内部 DRAM | 65536 字节 |
| n16r2_psram | 388896 字节 | Quad PSRAM，40 MHz，仅显式能力分配 | 262144 字节 |

执行命令：

```powershell
.\tools\build.ps1 -Profile n16r8_dram -Action build
.\tools\build.ps1 -Profile n16r2_psram -Action build
.\tools\build.ps1 -Profile n16r8_dram -Action size
```

N16R8 链接统计：静态 DIRAM 使用 75775 字节，链接器统计该区域剩余 265985 字节；这是动态分配前的链接统计，不代表运行时空闲内存。应用分区为 3 MiB，两种应用镜像均通过分区大小检查。

检查了最终 `sdkconfig`：两个配置的模组选择、JPEG 缓冲容量正确；N16R8 的 `CONFIG_SPIRAM` 关闭；N16R2 的 `CONFIG_SPIRAM_MODE_QUAD` 开启、Octal 模式关闭。三款 OV 传感器支持选项均开启。

对两个最终 ELF 使用 Xtensa `nm` 核对：

- 均包含 `ov2640_init`、`ov3660_init`、`ov5640_init` 和 `photo_store_save`。
- `jd_prepare`、`jd_decomp` 分别解析到 ROM 地址 0x40000858、0x40000864；它们是 CPU 软件解码函数。
- N16R8 ELF 不包含 `esp_psram_init`；N16R2 ELF 包含该初始化函数。
- 构建脚本传递所选配置名，CMake 检查其与 `menuconfig` 中的模组选择一致；C 预处理检查原板不能启用 PSRAM、N16R2 必须使用 Quad PSRAM。

应用 BIN SHA-256：

```text
n16r8_dram
d12f6f454aefd48053aa49b0f6719d6dcceff384ecd1e29b1acfbff637caf1e0

n16r2_psram
2e87ef3f1212f0c8bae8bc82a093f35fb81aac3edd741d7c49f586905fe73b74
```

后续重新编译可能因构建元数据或源文件变化而生成不同哈希，应以对应新构建为准。

## 存储主机测试：通过

测试直接包含并编译实际 `main/photo_store.c`，通过真实临时目录和文件验证；使用本机已有 LCC 64 位编译器和独立测试兼容层。

```powershell
python .\tests\run_host_tests.py --lcc-root 'E:\matlab-tools\sys\lcc64\lcc64'
```

实际输出：

```text
PASS: lazy creation, invalid JPEG, grouping, reboot numbering, exact bytes
PASS: full card, sync/rename errors, empty-directory cleanup, short write/EINTR
PASS: preserve old photos, skip existing JPG/TMP, photo counter boundary
PASS: session counter boundary, file as root, invalid parameters
```

覆盖内容：

- 初始化及无效 JPEG 不创建拍摄目录。
- 同次开机保存两张后复用目录；模拟重新初始化后使用下一批次、照片序号从一开始。
- 含全部字节取值、长度超过两个写入分块的数据保存后逐字节一致。
- 模拟卡满、同步失败、改名失败，清理临时文件和刚创建的空批次目录。
- 短写及 EINTR 后继续写入并保持完整数据。
- 已成功保存的照片在后续失败后保持完整；已有 JPG 和掉电残留 TMP 均保留并跳过其编号。
- 照片编号和批次编号到 999999 后正确拒绝继续递增。
- 根路径是文件、无效参数及过长路径返回错误。

Windows 兼容层将目录和路径查询映射到 WinAPI；成功的 fsync 是测试桩，失败路径通过注入验证。测试不验证 TF 卡控制器、FAT 断电一致性或实际物理写入耐久性。

## 尚未进行的实物验证

未对任何设备执行烧录、擦除或 eFuse 操作。以下项目尚无实测结论：

- N16R8 禁用 PSRAM 后，内部存储器闲置引脚能否稳定驱动屏幕；冷启动和下载绑带是否正常。
- N16R2 更换焊接、2 MB PSRAM 启动及长期内存稳定性。
- 屏幕 RGB/BGR、反色、方向、偏移、背光极性和电流。
- OV5640、OV3660 实际模组供电、FPC 接触及 SCCB 通信；OV2640 模组兼容性。
- 实际预览 FPS、拍照延迟、不同画面下 JPEG 大小及高分辨率稳定性。
- 缺少 DAT1~DAT3 外部上拉时的 TF 卡兼容性、写卡速度、实卡卡满及断电恢复。
- 物理按键消抖、长按行为和实际保存照片在电脑上的可读性。

实物调试步骤及可调整参数见 `README.md`。
