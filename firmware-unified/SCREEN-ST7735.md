# 临时 ST7735/ST7735S 128×160 屏幕

当前合并工程的 N16R8、N16R2 两种配置均支持并默认选择 ST7735。控制器使用 ST7735R/S 常见初始化序列、RGB565（COLMOD=0x05）、SPI mode 0。物理屏幕横屏为 160×128；摄像头/相册图像继续以 1/2 最近邻采样为 160×120，位于 y=4。UI 使用原生 160×128 独立排版，直接使用完整 14×16 中文、8×16 ASCII 点阵，旁路图像缩小器。照片存卡尺寸不因此改变。

此前将整个 320×240 UI 缩小一半，导致中文笔画丢失；当前已经取消文字缩小。小屏菜单每页四项，纯黑背景、白色文字、黄色选中状态；取景页优先显示必要状态。字符尺寸固定为原生像素，实际面板观感/偏移仍需实物确认。

本地 http://127.0.0.1:8765/lab 的“屏幕预览”可选择 ST7735 160×128 原生文字或 ST7789 320×240。默认依据启动时选定工程的 sdkconfig；只改变本地显示，不修改板端配置。静态截图见资料目录 simulator/screenshots/small-native-overview.png。

预期彩条：

![ST7735 测试图](st7735-test-expected.png)

## 新版接线（按信号名，不能按屏幕排针位置盲插）

| ST7735 屏信号 | 主板信号 | GPIO |
| --- | --- | --- |
| GND | GND | 地 |
| VCC | 3.3 V | 供电 |
| SCL / SCK / CLK | LCD SCLK | 19 |
| SDA / DIN / MOSI | LCD MOSI | 45 |
| RES / RST | ESP-RST | 与 MCU EN 共网 |
| DC / A0 | LCD DC | 1 |
| CS | LCD CS | 3 |
| BL / BLK / LED | 固定背光 | 3.3 V |

SDA/SCL 在该屏上是 SPI 信号，不是 I2C。屏幕 RESET 与主控 EN、摄像头 RESET 共网，应用程序不能拉低，只发送控制器软件复位。P1-8 直接接 3.3 V，因此背光常亮，GPIO20 的 BLK 网络不参与屏幕控制。GPIO19 被占用后不能再使用原生 USB Serial/JTAG，下载和日志使用 UART0 GPIO43/44。

## 先验证彩条

在本目录 PowerShell 执行：

```powershell
.\tools\select-screen.ps1 -Profile n16r8_psram -Screen st7735 -TestOnly
.\tools\build.ps1 -Profile n16r8_psram
```

再从 VS Code 的 UART/实际 TTL COM 口烧录本工程。此模式停留在静态彩条，不初始化摄像头、SD 卡和应用 Wi-Fi，不修改 NVS 设置。预期从左到右红、绿、蓝、白、黑，四周白框，左上角黄色小方块。

N16R2 测试时把上述两处 profile 改为 `n16r2_psram`。必须烧录同一 profile 目录内的 bootloader、分区表和应用，不能把两种 PSRAM 配置混用。

## 切换为相机程序

```powershell
.\tools\select-screen.ps1 -Profile n16r8_psram -Screen st7735
.\tools\build.ps1 -Profile n16r8_psram
```

重新烧录 `build/n16r8_psram/` 的整套对应文件；N16R2 使用 `build/n16r2_psram/`。正常模式不主动显示彩条，控制器初始化后清黑，再进入相机 UI。由于背光硬接 3.3 V，固件启动前可能短暂显示面板上电内容。首帧先于 SD 挂载和 Wi-Fi 启动显示。

## 模组差异

起始测试配置：5 MHz、BGR 开、反色关、X 镜像开、Y 镜像关，横屏 gap=(1,2)。ST7735 不同 tab/玻璃模组地址起点可能不同，不能只凭芯片名称保证偏移。菜单 `Camera board` 可调整：

- 红蓝交换：切换 `LCD uses BGR element order`。
- 全屏负片：切换 `LCD color inversion`。
- 边框缺失/固定平移：调整 `LCD X/Y offset`；常见横屏 gap=(1,2) 或 (0,0)，以实际模组规格为准。
- 镜像/方向不合适：调整 X/Y mirror。修改方向后可能还需对应调整 offset。
- 随机噪点/闪烁：检查共地、排针顺序、DC/CS/RESET、供电与线长；保持 5 MHz，不先提高 SPI 频率。

选择脚本会重设上述初始颜色/偏移值；实测调整后直接编译，避免再次运行选择脚本覆盖调好的参数。

## 正式 ST7789 到货后

```powershell
.\tools\select-screen.ps1 -Profile n16r8_psram -Screen st7789
.\tools\build.ps1 -Profile n16r8_psram
```

恢复 320×240 横屏、20 MHz 和 ST7789 参数。N16R2 时相应替换 profile。原始配置首次保存在对应 profile 的 `sdkconfig.before-screen-change`。

## 验证

`python tests/run_display_tests.py` 编译实际使用的采样函数，验证 JPEG MCU、UI 四行片段、奇数边缘及稀疏区域绘制与整幅最近邻缩放一致。构建通过不等于实物显示通过，颜色、偏移、电气连接仍待板上确认。

## 上电白屏与启动显示

正常相机模式已取消启动彩条。最终板不能关闭背光，但 LCD 初始化后会立即清黑并绘制 STARTING/CAMERA 提示。摄像头首帧优先显示，然后挂载 SD 和启动已保存的 Wi-Fi 状态。日志 `Startup screen ready after ... ms from app_main` 与 `First preview ready after ... ms from app_main` 可用于实测，两者不包括 ROM/bootloader/PSRAM 自检耗时。

ST7735 的 RES 与 MCU EN 共网，应用只发送软件复位及退出休眠命令。真实上电到图像的总时间还包括 PSRAM 自检、SPI 清屏、传感器初始化和过渡帧，必须以实板测量为准。

背光固定接 3.3 V，固件接管前的白屏无法完全由应用软件消除。需要进一步确认时，记录白屏到启动提示之间的时长及日志；持续随机花屏另查接线、电源、色序与偏移。

纯彩条测试仍仅在 `-TestOnly` 模式启用。历史 build-st7735-test/ 产物保持原测试用途，不代表最新正常模式的启动行为。
