# ESP32-S3 camera unified firmware

This is one ESP-IDF 5.4.4 source tree for the revised Board1/P1 PCB. It supports:

| Profile | Module | PSRAM |
| --- | --- | --- |
| `n16r8_psram` | ESP32-S3-WROOM-1-N16R8 | 8 MB Octal, 80 MHz |
| `n16r2_psram` | ESP32-S3-WROOM-1-N16R2 | 2 MB Quad, 40 MHz |

The application source is shared, but PSRAM mode is selected by the bootloader before `app_main`. Therefore each profile has a separate `sdkconfig`, build directory, bootloader, partition table and application image. Do not mix files between profiles.

## Required schematic revision

The source targets these LCD connections:

| Signal | GPIO / net |
| --- | --- |
| SCLK | GPIO19 |
| MOSI | GPIO45 |
| RESET | MCU `EN` / `ESP-RST`, not a GPIO |
| DC | GPIO1 |
| CS | GPIO3 |
| BLK | Fixed 3.3 V (always on) |

The final schematic uses LCD SCLK on GPIO19 and MOSI on GPIO45. LCD RESET shares the MCU EN/camera RESET net, so the application uses an ST7735 software reset and never drives that net. P1 pin 8 is tied to 3.3 V, making the backlight permanently on; the GPIO20 `BLK` net is unused. Native USB is unavailable because GPIO19 is reassigned; use UART0 GPIO43/44 for flashing and logs. Keep SD CLK on GPIO39 and do not share it with LCD SCLK.

The final schematic has R6 on CMD, R8 on DAT0 (`SD-DATA`) and R7 on CLK. CMD and DAT0 therefore both have external 10 kOhm pull-ups. For maximum SD-card compatibility, the unused DAT1, DAT2 and DAT3 card pins may also each receive about 10 kOhm to 3.3 V; the CLK pull-up is not required by the SD specification and R7 can be DNP if desired.

## Build

```powershell
Set-Location 'D:\esp32-camera\firmware-unified'
.\tools\build.ps1 -Profile n16r8_psram
.\tools\build.ps1 -Profile n16r2_psram
```

Outputs are isolated under `build/n16r8_psram/` and `build/n16r2_psram/`.

The 2026-11-30 board update transfers the verified SCCB, SD recovery and gallery fixes from the old-board project. GPIO4/5 use external 2.8 V pull-ups only; camera initialization reuses an application-owned I2C bus with internal pull-ups disabled. SD defaults to 400 kHz with staged error reporting and one clean retry. See [BOARD-SYNC-20261130.md](BOARD-SYNC-20261130.md) for the exact scope and validation. Normal builds leave the SD-only and power-isolation diagnostic modes disabled.

To configure a profile:

```powershell
.\tools\build.ps1 -Profile n16r8_psram -Action menuconfig
.\tools\build.ps1 -Profile n16r2_psram -Action menuconfig
```

To select ST7735 or ST7789 after the profile has been built once:

```powershell
.\tools\select-screen.ps1 -Profile n16r8_psram -Screen st7735
.\tools\select-screen.ps1 -Profile n16r2_psram -Screen st7789
```

The `ESP32相机-N16R8.code-workspace` file opens this project in VS Code with the ESP-IDF extension configured for N16R8. Double-click `open-vscode.cmd` to open it. In VS Code, run **Terminal → Run Task → N16R8: Build + Flash + Monitor** for a one-step build, UART flash and 115200-baud serial monitor; the task detects a single serial port or asks you to enter its COM name. `Ctrl+C` stops monitoring. The `N16R8: Build` task only compiles. For source breakpoints, connect an ESP-Prog/JTAG debugger and configure OpenOCD separately; UART provides logs, not hardware breakpoints. The PowerShell build script remains the authoritative build entry for both profiles.

## Runtime checks

`board_init()` requires exactly 8 MB initialized PSRAM for N16R8 and exactly 2 MB for N16R2. Camera JPEG frame buffers are allocated in PSRAM for both profiles. A wrong profile should fail visibly instead of silently falling back to internal RAM.

Hardware details and bring-up order are in [HARDWARE.md](HARDWARE.md). Host tests do not validate real PSRAM, camera timing, SD electrical behavior or LCD signal integrity; those require both physical module variants.
