# 异步存储、缩略图与 PSRAM 预热验证（2026-12-14）

## 本版实现

- `main/storage_worker.c`：独立 FreeRTOS 任务串行访问 SD。扫描（可取消）和
  THM/原图读取通过事件队列返回；拍照保存、侧车保存、挂载和删除为优先阻塞作业。
- `main/photo_thumbnail.c` / `photo_thumbnail_format.h`：拍照帧在内存中按相册同样的
  1/1、1/2、1/4、1/8 缩减，重新编码为不超过 32 KiB 的 THM JPEG；EXIF 方向前缀
  保留，附带 14 字节 COM 段保存原始显示尺寸。
- `main/photo_thumb_cache.c`：8×32 KiB = 256 KiB PSRAM 压缩缩略图缓存，LRU 替换。
  启动后首次目录扫描完成时预热最新照片。
- `main/sd_card.c`：SDMMC 初始 20 MHz；超时/CRC/无效响应后按 4 MHz、400 kHz
  以全新主机重试。测试使用的旧 `sdkconfig` 已在本机构建目录改为 20000。
- 网页 `/api/photo?...&thumb=1` 优先返回 `.THM`，下载仍返回原始 `.JPG`。
- 原图 `.JPG` 的编码数据不变；旧照片没有 `.THM` 时回退原图，不补生成侧车。
- 删除原图成功后尽力删除同名 `.THM`；旧照片没有侧车属于正常情况。侧车
  删除失败不会把已删除的原图报告为删除失败，残留 THM 不再出现在相册/网页列表。

## 主机验证结果（2026-12-14）

以下测试均在本机通过，使用真实 C 实现和注入故障，不代表物理 SD 或屏幕验证：

- `tests/run_host_tests.py --lcc-root E:/matlab-tools/sys/lcc64/lcc64`：
  原存储、EXIF、错误回滚，以及 THM 确定性侧车、重复拒绝和 32 KiB 大小边界。
- `tests/run_thumbnail_tests.py`：THM 路径/方向/尺寸头校验、8 槽 LRU 替换、
  删除、越界数据和缓存容量检查。
- `tests/run_gallery_delete_tests.py`：原有删除/索引测试，加上可取消扫描返回
  `ECANCELED`、清空目录项和正常重扫。
- `tests/run_sd_tests.py`：20 MHz → 4 MHz → 400 kHz 超时回退、主机复位和
  FAT/VFS 错误清理；不验证真实卡在 20 MHz 下的数据完整性。
- `tests/run_ui_navigation_tests.py`：加载状态期间 K2/K4 不产生陈旧导航，K1
  可返回取景；状态 JSON 包含 `loading`。
- `tests/run_preview_tests.py`：原有文件解码路径保持方向、尺寸和像素行为。
- 其余主机测试（`run_camera_buffer_tests.py`、`run_display_frame_tests.py`、
  `run_display_tests.py`、`run_fast_jpeg_tests.py`、`run_sccb_tests.py`、
  `run_st7735_startup_tests.py`）通过。
- 模拟器 `simulator/test_lab.py` 以 `CAMERA_FIRMWARE_ROOT` 指向本 R8 工程，
  20 项通过；模拟器仍使用原图作为其本地示例，不代表设备端新 THM 编码路径。

构建：ESP-IDF 5.4.4，`tools/build.ps1 -Profile n16r8_psram` 通过；
`build/n16r8_psram/sdkconfig` 中 `CONFIG_CAMERA_SD_CLOCK_KHZ=20000`；
应用 BIN 为 0x1035e0 字节（原分区余量 66%）。构建无 warning/error。

## 尚未完成/必须实板确认

2026-12-14 实板已通过 COM4（USB-SERIAL CH340）接入并验证到以下日志。该次
串口运行的应用编译时间为 `Dec 14 2026 22:21:16`，**不包含后来的 5 ms 短按
消抖修改**；后续修改后的构建在本机 `build/n16r8_psram/`，尚未刷入。

实板记录（`tmp-r8-com4-keys.log`）：

- SD 以 `max=20000 kHz` 成功挂载；首次目录扫描 155 ms，找到 2 张照片。
- 相册预热的 THM 读取耗时 23 ms（7225 字节）；旧照片无 THM 时以 JPG 回退
  读取，8487 字节，耗时 28–54 ms。
- K2 按下并保持约 360 ms 时，日志为 `K2 handled: page 0 -> 2, action=2`，
  正常打开相册；在相册页保持约 145 ms 也产生 `K2 handled` 并加载上一张。
- 三次 10–15 ms 的 K2 短按只产生 `GPIO21 raw=0/1`，未产生 `debounced`，
  被当时固件的 30 ms 按下判定过滤。
- 稳定预览时 PSRAM 剩余 3,730,284 字节，内部 RAM 剩余 65,728 字节，约
  12.2 FPS；加缓存后首次（Wi-Fi 前）PSRAM 剩余 4,255,040 字节。旧版
  3,992,432 字节减去 262,144 字节缓存与实测一致。

当前源码已将 R8 按下判定改为 5 ms、释放仍为 30 ms，主机测试和构建通过
（BIN 0x1035e0）。自动烧录失败：COM4 被本机 `sscom`/ESP32 烧录工具占用，
esptool 也无法自动使板子进入下载模式；需要在关闭占用端口的工具后重新烧录。

- 20 MHz 下的挂载、目录遍历、原图/缩略图读取、拍照保存和连续掉电后重挂载；
  首次挂载与目录扫描已成功，但写卡、连续掉电和失联回退仍需验证。回退目前
  只在挂载阶段，尚未实现挂载后读写错误时的在线降速。
- THM 编码的 RGB565 颜色/方向、COM 原始尺寸，以及实际 320×240 显示效果。
- 启动扫描预热最新照片后进入相册的首帧时延，以及 K2/K3 连续切换时延。
- 新缓存加入后的 PSRAM 余量已实板记录为 3,730,284 字节（3.56 MiB），内部
  RAM 为 65,728 字节；最大连续块未单独记录。
- 原图回退加载最大 2 MiB，旧照片连续查看时的内存峰值。
- K1 在相册加载中返回、K4 在后台扫描中进入拍照的并发路径；以及新的 5 ms
  短按判定刷入后的实际手感。

## 上板验证命令

```powershell
.\tools\build.ps1 -Profile n16r8_psram
.\tools\build.ps1 -Profile n16r8_psram -Action flash -Port COMx
.\tools\build.ps1 -Profile n16r8_psram -Action monitor -Port COMx
```

重点观察日志中的 `storage: Scan after ...`、`storage: Load ...`、
`photo_thumb: Thumbnail ...`、`camera_app: Thumbnail cache ...` 和
`sd_card: SD ready ... max=20000 kHz`；若 20 MHz 失败应出现逐级降速日志。
