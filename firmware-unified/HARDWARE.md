# ESP32-S3 相机固件

适配 Board1/P1（2026-11-28）修正版 PCB。使用 ESP-IDF 5.4.4 和锁定的 `espressif/esp32-camera 2.1.3`，通过官方传感器驱动识别 OV5640、OV3660、OV2640，并实现 ST7735/ST7789 预览、K4 软件消抖拍照、中文 UI、相册回看、TF 卡存储、NVS 设置保存和 Wi-Fi 网页相册。

> 最终 PDF 的 LCD `SCLK=GPIO19`、`MOSI=GPIO45`，LCD `RES` 与主控 EN/摄像头 RESET 共网。P1-8 直接接 3.3 V，背光常亮；GPIO20 上的 `BLK` 网络未接屏幕。GPIO8 专供摄像头 Y4。GPIO19 被 LCD 使用后不能再使用原生 USB Serial/JTAG，下载和日志走 GPIO43/44 UART。

本地免烧录预览和完整交互说明见 `D:/esp32相机/simulator/README.md`。预览器与固件共用 UI、像素绘制、消抖、存储和相册索引 C 代码。K1 菜单/返回，K2 相册/上一项，K3 设置/下一项，K4 拍照/确认。

工程是可编译的首版固件，不代表已完成实物调试。当前优先验证 OV5640、OV3660；OV2640 驱动已启用，其实际模组引脚和供电兼容性仍需单独核对。

## 两条硬件路径

| 构建配置 | 实际模组 | PSRAM | 默认预览 | 默认照片 |
| --- | --- | --- | --- | --- |
| `n16r8_psram` | ESP32-S3-WROOM-1-N16R8 | 8 MB Octal SPI，80 MHz | 320×240 | 320×240 JPEG |
| `n16r2_psram` | 更换为 ESP32-S3-WROOM-1-N16R2 | 2 MB Quad SPI，40 MHz | 320×240 横屏 | 320×240 JPEG |

最终版把 LCD SPI 移到 GPIO19/45，不再占用 N16R8 的 GPIO35/36/37，因此可以启用 8 MB Octal PSRAM。N16R2 仍使用 2 MB Quad PSRAM。两种总线模式在启动前确定，必须分别构建和烧录，不能使用同一个 BIN 自动识别。

## 原板引脚

以下为 GPIO 编号，不是模组焊盘编号。详尽 FPC 脚号及供电核对见`D:/esp32相机/引脚核对与待确认方案.md`。

| 外设 | 功能 | GPIO |
| --- | --- | --- |
| 摄像头 | SCCB SDA / SCL | 4 / 5 |
| 摄像头 | VSYNC / HREF | 6 / 7 |
| 摄像头 | XCLK / PCLK | 15 / 13 |
| 摄像头 | D0 / D1 / D2 / D3 | 11 / 9 / 8 / 10 |
| 摄像头 | D4 / D5 / D6 / D7 | 12 / 18 / 17 / 16 |
| 摄像头 | RESET | 与主控 EN 共用，驱动设置 `-1` |
| 摄像头 | PWDN | 电阻下拉，驱动设置 `-1` |
| ST7735/ST7789 | SCLK / MOSI / RESET | 19 / 45 / 与 MCU EN 共用 |
| ST7735/ST7789 | DC / CS / BLK | 1 / 3 / 固定 3.3 V |
| TF 卡 | CMD / CLK / DAT0 | 38 / 39 / 40 |
| 菜单 / 返回 | K1 / SW2，低有效 | 14 |
| 相册 / 上一项 | K2 / SW5，低有效 | 21 |
| 设置 / 下一项 | K3 / SW3，低有效 | 47 |
| 拍照 / 确认 | K4 / SW6，低有效 | 48 |
| 指示灯 | LED1 就绪 / LED2 拍照写卡，低有效 | 42 / 41 |
| 原生 USB | D− / D+ | 不可用，GPIO19 已分配给 LCD |
| 串口 | TX / RX，115200 baud | 43 / 44 |

四个按键均使用内部上拉和 30 ms 稳定电平软件消抖；无须硬件消抖。LCD RESET 与主控 EN 共网，程序仅发送软件复位，不会拉低该网络。

摄像头 SCCB 使用 GPIO4/SDA、GPIO5/SCL，100 kHz。应用在首次识别前建立 I2C 总线，显式禁用 ESP32 内部 3.3 V 上拉，只使用 R11/R12 到摄像头 2.8 V 的外部上拉。摄像头驱动通过已有总线接口接入；识别重试、预览/拍照切换复用总线，不会重新启用内部上拉。启动日志应显示 `internal 3.3V pullups OFF`，GPIO4/5 的 IO DUMP 显示 `Pullup: 0`。实现见 `main/camera_sccb.c`，不直接修改托管的厂商组件源码。

## 构建入口

本目录是一套源码、两个内存构建配置，按 [README.md](README.md) 构建。

## 实物调试顺序

1. **先验证屏幕。** 运行对应配置的 `menuconfig`，进入 `Camera board`，启用 `LCD color bars only` 后编译下载。屏幕应为横屏，从左到右为红、绿、蓝、白、黑。此模式不初始化摄像头或 SD。
2. 如颜色或方向不正确，在 `Camera board` 调整 RGB/BGR、反色、LCD X/Y 镜像和偏移。SPI 时钟默认 20 MHz，花屏时可先降至 10 MHz。最终板背光固定接 3.3 V，背光极性配置无效。
3. 关闭 `LCD color bars only`，连接已确认针脚及供电匹配的 OV5640。日志应识别 PID `0x5640`；OV3660 为 `0x3660`，OV2640 为 `0x26`。换摄像头前断电。
4. N16R8 启动日志必须显示 8 MB PSRAM；N16R2 必须显示 2 MB PSRAM。容量或模式不符时板级自检会终止启动。
5. 默认帧缓冲为 256 KiB 并放入 PSRAM，DMA 中转及解码工作区仍使用内部 RAM。
6. 插入 FAT32 TF 卡，短按 K4。屏幕显示保存结果，默认短暂回看后恢复预览；K2 进入相册，K2/K3 翻页。LED1 在取景就绪时常亮、菜单/相册时慢闪；LED2 在保存时常亮、故障时快闪。日志打印最终路径、尺寸及字节数。
7. 同次开机拍两张，再重启拍一张；核对目录、序号和 JPG 能否在电脑正常打开。只开机而不拍照，不应产生拍摄批次目录。测试无卡、卡满和长时间预览。

```powershell
.\tools\build.ps1 -Profile n16r8_psram -Action menuconfig
.\tools\build.ps1 -Profile n16r2_psram -Action menuconfig
```

## 提高照片分辨率

两个 PSRAM 配置都在屏幕设置菜单中提供 QVGA（320×240）、VGA（640×480）、SVGA（800×600）和 UXGA（1600×1200）；K3 进入设置，K2/K3 选择，K4 切换尺寸或 JPEG 质量。

256 KiB 是单个 JPEG 缓冲容量，不是对所有画面大小的保证。高纹理、高质量图像可能超限；可以在 `Camera configuration` 的 JPEG frame size 设置中调大缓冲，同时观察可用 PSRAM 和内部最大连续内存。JPEG quality 数值越小，质量越高、文件通常越大。首版不开放传感器最高 3 MP/5 MP 尺寸，也不承诺 UXGA 在任意画面下都能成功。

预览固定使用 JPEG Q15，独立于用户选择的照片质量。两种模组取景都使用两个 PSRAM JPEG 缓冲和 `CAMERA_GRAB_LATEST`，拍照切换为单缓冲、指定照片尺寸及质量。

## 设置保存、LED 与 Wi-Fi 上位机

在取景界面按 K3 进入设置，K2/K3 选择项目，K4 切换，K1 返回。设置包含照片尺寸、JPEG 质量、构图网格、拍后回看、Wi-Fi 热点及两路 LED 亮度。LED1、LED2 默认均为 **20%**，以 10% 步进在 0–100% 循环；0% 表示关闭该灯。保留就绪、写卡和故障闪烁语义。板端使用低有效 LEDC PWM（5 kHz、10 位），百分比表示占空比，不代表经过标定的视觉亮度。

上述设置写入 NVS，重启/断电后恢复。最后一次修改后约 700 ms 合并提交，离开设置或拍照前立即提交；修改后立刻切电可能丢失尚未提交的值。采用带版本和校验的设置记录，损坏时使用默认值并提示错误；保存失败保留旧记录，不自动擦除 NVS。

Wi-Fi 首次启动默认开启；连接热点 **S3-CAMERA**，密码 **camera-s3**，浏览器打开 **http://192.168.4.1/**。设备信息页也显示连接信息。热点不提供互联网，手机可能需要选择保留此连接。开关状态会保存；关闭后网页连接将断开，已保存的设置优先于首次启动默认值。

网页显示当前页面、模组、传感器、存储卡、取景参数、实际统计 FPS、拍摄尺寸/质量、LED 亮度和最近取景快照。没有远程拍照、按键或修改设备设置的入口。相册支持分页加载、原图预览、单张下载和勾选多张依次下载；多文件下载可能需要浏览器允许。传输保持卡内 JPEG 原始字节，不重新压缩。

网页每约 2.6 秒请求一次取景快照，不提供高帧率视频流。快照只在请求时复制，R2 上限 64 KiB、R8 上限 24 KiB，内存不足/画面过大时可继续浏览下载照片。SD 访问与拍照互斥，网络发送期间不持有 SD 锁；下载仍会占用射频、CPU 和 SD 带宽，追求最高取景帧率时关闭 Wi-Fi。板端相册保留最新 96 张索引；网页每页 24 张，可继续加载更早照片。

本地同款网页为 <http://127.0.0.1:8765/>，模拟物理按键的测试台为 <http://127.0.0.1:8765/lab>。网页资产由固件与本地服务共用，LCD 则共用 C 绘图核心；本地测试不证明实板无线吞吐或帧率。

## 图像处理与文件规则

ESP32-S3 没有独立 JPEG 硬件编解码器。流程为：

```text
OV5640 / OV3660 / OV2640 内部 JPEG 压缩
    -> DVP + DMA 接收 JPEG
    -> 预览：S3 CPU 执行 ROM 中的软件 JPEG 解码
             -> RGB565 MCU 小块 -> 可选 320×32 条带 -> SPI ST7789
    -> 拍照：JPEG 原始字节 -> SDMMC 1-bit -> TF 卡
```

ROM 解码不等于硬件 JPEG 外设。屏幕 DMA 完成后才会复用解码块，不分配 320×240 整帧 RGB 缓冲。Wi-Fi 默认开启，可在设置中关闭热点；Bluetooth 未启用。日志每约五秒打印实际 FPS 和内存统计；不预设承诺帧率。

```text
/DCIM/SESSION_000001/IMG_000001_000001.JPG
/DCIM/SESSION_000001/IMG_000001_000002.JPG
/DCIM/SESSION_000002/IMG_000002_000001.JPG
```

编号含义是“卡上第 N 个拍摄开机批次的第 M 张照片”。首次实际保存才创建批次目录，同次开机沿用该目录。新开机扫描卡上的已有批次并从最大编号加一开始，不覆盖旧目录；换卡后编号按该卡现有内容计算。任一计数最大为 999999，到达上限后报告错误。

文件先以独占方式创建 `.TMP`，处理短写和中断，写完后 `fsync`、关闭，再改名为 `.JPG`。已存在的 JPG/TMP 都不会覆盖。保存失败时清理本次临时文件，尽量删除刚创建的空批次目录。掉电残留的 TMP 保留供人工识别，不作为成功照片；已有的批次号不会重用。FAT 目录更新和掉电行为不具备完整事务保证，实际可靠性需要实卡断电测试。

## 硬件边界

- 摄像头供电按原板为 AVDD 2.8 V、DVDD 1.5 V、DOVDD 2.8 V。换摄像头前核对实际模组的 24-pin 排序、排线触点方向、供电及 3.3 V XCLK 输入容限；传感器驱动支持不代表模组可直接互换。
- TF 卡走 SDMMC 单线模式，默认 400 kHz，可在菜单配置中调速；不会自动格式化。初始化前释放 CMD/DAT0、提供连续空闲时钟，避免相同时钟设置重复更新；卡识别、FAT 挂载和目录读分别报告错误。超时/CRC/无效响应或 FAT 底层 I/O 故障后，清理资源并完整复位 SDMMC，再以 400 kHz 重试一次。最终 PDF 中 R6 上拉 CMD、R8 上拉 DAT0、R7 上拉 CLK；CMD 与 DAT0 的外部 10 kOhm 上拉均已存在。为提高不同 SD 卡的兼容性，仍可在卡座端给未使用的 DAT1、DAT2、DAT3 各加约 10 kOhm 到 3.3 V；CLK 上拉不是规范要求，R7 可选择 DNP。
- 上电无卡或挂载失败仍可预览，后续按拍照键重试挂载。挂载成功后首版不支持带电拔卡/换卡，操作前关机；写卡 I/O 失败会报告，不会自动重新格式化。
- 四个按键每 5 ms 采样，候选电平连续稳定 30 ms 后确认，一次按下产生一次事件；持续按住不会连拍。保存期间忽略新按下，结束后清空积压事件；K4 为拍照键。

## 代码位置

| 文件 | 用途 |
| --- | --- |
| `main/board.h` / `board.c` | 原板引脚、内存配置保护及 LED |
| `main/camera_service.c` | 官方驱动适配、型号识别、分辨率切换及缓冲管理 |
| `main/camera_sccb.c` | 应用管理的 SCCB 总线，仅使用外部 2.8 V 上拉 |
| `main/display.c` | ST7789 SPI 初始化、横屏及 DMA 同步 |
| `main/jpeg_preview.c` | ROM 软件解码、RGB565 转换、分块显示 |
| `main/sd_card.c` | SDMMC 单线挂载，不自动格式化 |
| `main/photo_store.c` | 批次目录、照片编号、临时写入及错误回滚 |
| `main/app_main.c` | 按键消抖、预览循环、拍照及状态反馈 |
| `main/ui_model.c` / `ui_render.c` / `ui_pixels.c` | 与本地预览器共用的 UI、中文点阵及消抖逻辑 |
| `main/ui_display.c` | 板端四行缓冲绘制及相机图像上方 UI 遮罩 |
| `main/photo_gallery.c` | 最新 96 张照片索引，不删除旧照片 |
| `main/settings_store.c` | NVS 偏好设置和校验记录 |
| `main/web_service.c` / `main/web/` | Wi-Fi AP、只读网页、快照和原图下载 |
| `main/photo_access.c` | 严格照片路径校验及有界分页 |

## 验证

本工程构建结果见 `VALIDATION.md`；拆分前记录保留在 `VALIDATION-history.md`。主机测试直接编译 `main/photo_store.c`，在临时文件系统验证编号、完整字节写入、错误清理及边界情况，没有用另一份实现代替待测逻辑。

```powershell
# 本机已有的 LCC Windows 编译器
python .\tests\run_host_tests.py --lcc-root 'E:\matlab-tools\sys\lcc64\lcc64'
```

JPEG 显示回调测试（本机 LCC）：`python tests/run_preview_tests.py`；UI/网页/设置测试：`python D:/esp32相机/simulator/test_lab.py`。

Linux/macOS 有 `cc` 时可执行 `python3 tests/run_host_tests.py`。Windows 测试兼容层对目录操作映射至 WinAPI，并模拟成功的 `fsync`；同步失败通过注入验证。它不验证真实 TF 卡的耐久写入、FAT 行为或物理掉电。

官方组件保留其原许可证：<https://github.com/espressif/esp32-camera>。ST7789 使用 ESP-IDF 的官方面板驱动；本工程实现板级配置和应用层显示流程。
