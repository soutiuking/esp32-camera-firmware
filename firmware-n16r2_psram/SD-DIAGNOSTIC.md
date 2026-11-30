# SD 读卡故障诊断（2026-11-30）

适用实际串口日志中的旧板 N16R2：LCD SCLK/MOSI/RESET=GPIO37/35/36，ST7789，2 MB Quad PSRAM。此次修改位于 `D:/esp32-camera/firmware-n16r2_psram`；未改新版 `firmware-unified` 的屏幕引脚。

## 日志结论

实际固件已经使用 SDMMC 1-bit、400 kHz。`sdmmc_host_clock_update_command` 超时、`sdmmc_init_ocr: send_op_cond` 返回 `ESP_ERR_TIMEOUT (0x107)`，随后 `sdmmc_card_init failed`。这发生在读卡识别阶段，尚未调用 FAT 挂载或照片管理。`unhandled: 00001000` 对应 IDF 的 `SDMMC_LL_EVENT_HLE`（控制器硬件锁定错误），不能仅凭这份日志确认是卡、电路还是控制器时序问题。

因此重写文件系统、删除 DCIM 或格式化不能修复当前识别超时。卡格式只有在识别成功后才影响挂载。当前 IDF FatFs 配置支持 FAT12/16/32，不支持 exFAT/NTFS；后续若显示 `FRESULT=13` 才需要另查格式/分区。不会自动格式化卡。

## 修改

- CMD/DAT0 以输入上拉释放，CLK 置低，等待 100 ms，并打印静态电平；两个高电平不等于检测到卡。
- 初始化 slot 后开启连续 400 kHz 时钟，等待 10 ms（超过 74 个空闲时钟）；识别期间保持连续时钟，识别完成恢复普通时钟门控。这是兼容性调整，是否解决实际故障需实板验证。
- 逐条记录初始化命令、返回码和耗时；CMD52/CMD5 对普通存储卡的单次超时可能正常，最终 `sdmmc_card_init` 结果才是判断依据。
- 将控制器、slot、卡识别、diskio/VFS、FAT 和根目录读取拆开，失败时打印具体阶段。
- 超时/CRC/无效响应或 FAT 底层 I/O 错误后释放 FAT/VFS/diskio，完整复位唯一的 SDMMC host，200 ms 后以 400 kHz 重试一次。无文件系统等错误不反复重试。
- 保留现有照片存储规则、临时文件和同步流程。仅测 SD 模式不初始化摄像头或 Wi-Fi，不保存文件。

## 使用测试固件

交付目录：`D:/esp32相机/SD读卡诊断_N16R2_20261130/`。

1. 先用 `SD-only` 中的测试固件。烧录工具导入该子目录的 `flasher_args.json`，或将 `full_0x0.bin` 烧录到 **0x0**；不要把整包 BIN 烧录到 0x10000。此包只用于上述旧板 N16R2。

   优先导入 `flasher_args.json` 按三段烧录，以保留 NVS 设置；完整 BIN 的填充区会覆盖 NVS，设置将恢复默认。SD 卡中的照片不受该 Flash 烧录影响。
2. 插卡后完全断电再上电，UART 115200。应看到 `SD-only diagnostic`、`SD diagnostic v2` 和 `Released bus`。此板卡电源固定接 3.3 V，复位 ESP32 不能给卡断电。
3. 成功时屏幕显示 `SD READ OK`，串口打印卡信息和 `SD ready: card identified, FAT mounted, root readable`。失败显示 `SD FAIL: SEE UART`，保留从 `Released bus` 到最后 `SD failed at [...]` 的完整日志。
4. 测试结束可刷 `Normal` 恢复相机程序。正常模式也包含本次诊断/重试改动。摄像头原有 `ESP_ERR_NOT_SUPPORTED` 是独立问题，不应把它当成 SD 读卡结论。

可在 `Camera board` 启用 `SD identification / FAT read test only` 自行构建，或执行 `diagnostics/build-sd-only.ps1`。专用构建目录 `build-sd-test` 使用独立的 `diagnostics/sdkconfig.sd-only`，不会将普通 `sdkconfig` 改成测试模式。

## 如果仍然超时

按实际卡座脚号测量（不是 ESP 模组焊盘编号）：

| 卡座脚 | 功能 | 检查点 |
| --- | --- | --- |
| 4 / 6 | VDD / GND | 实测约 3.3 V；示波器检查初始化期间有无跌落 |
| 5 | CLK | 与 GPIO39 连通；初始化时应有约 400 kHz 时钟 |
| 3 | CMD | 与 GPIO38 连通；空闲高电平，应能观察到命令及卡响应 |
| 7 | DAT0 | 与 GPIO40 连通；空闲通常高，排查短路/虚焊 |
| 2 | DAT3/CS | 原板未接主控；补约 10 kΩ 到 3.3 V，避免悬空误入 SPI 模式 |
| 1 / 8 | DAT2 / DAT1 | 即使单线模式也按乐鑫要求各补约 10 kΩ 到 3.3 V |

原图 CMD/DAT0 已有外部上拉，需核对实际装配、阻值和连通性；内部弱上拉不能替代外部电阻。CLK 上拉不是规范必需项，不要将它当作 CMD/DAT 上拉的替代。现有接线没有 DAT3/CS，不能只改软件直接切成 SDSPI。

可交叉测试一张电脑确认可读的卡；若无卡也同样出现控制器 clock-update 超时，应优先检查控制器/引脚/时钟路径。如果有示波器，卡座 CLK 是否真的到达，比继续增大延时更有判断价值。DAT3 上拉及供电问题目前属于待实测原因，不是已确认根因。

## 本地验证范围

真实 `sd_card.c` 的主机桩测试覆盖挂载成功缓存、识别失败后恢复、slot 初始化失败、FAT I/O 降速重试、FAT/VFS/根目录失败清理；现有 `photo_store.c` 测试覆盖编号、原始字节、短写、中断、卡满及同步/改名故障。两者均通过。普通和 SD-only 固件构建与分区容量检查记录见交付包 `verification.json`。

未烧录硬件；编译/主机桩测试不能验证卡座电平、真实时钟、供电或卡兼容性。
