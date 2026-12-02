# R2 / original GPIO35,36,37 LCD wiring diagnostics

The current `sdkconfig` selects ST7789 for the working 2-inch 240x320 panel.
SDMMC remains in one-bit mode on CMD=38, CLK=39, DAT0=40. For this diagnostic
build its maximum clock is 400 kHz instead of the normal 5000 kHz; card access
will be slower. Card contents and saved settings are not reset by the code.

Flash `build/r2_st7789_sd400_k1_check_0x10000.bin` at **0x10000** over the
existing matching N16R2 bootloader and partition table. This is an application
image, not a merged image. The older `r2_st7789_2inch_0x10000.bin` is preserved.

Changes:

- Preserve the IDF host DEINIT_ARG flag when restricting the SD bus to one bit,
  so VFS failure cleanup invokes the slot-aware callback correctly.
- Log mount configuration and the returned error. Never format on failure.
- K2 retries mounting from a gallery with no mounted card. K4 can leave that
  gallery even when K1 has no electrical response.
- Log raw key transitions, debounced events, page changes and periodic key
  levels. Dump GPIO14 configuration once after the initial SD mount attempt.

Validation on 2026-11-29:

- ESP-IDF 5.4.4 build and application partition size check passed.
- esptool image checksum and validation hash passed.
- `tests/run_sd_mount_tests.py`: failed-mount cleanup, timeout and DCIM-failure
  retries, one-bit routing, no formatting and cached mount passed.
- `tests/run_ui_navigation_tests.py`: no-card gallery retry/exit, K1 menu/back
  without camera/card, normal navigation and busy guard passed.
- All 15 `simulator/test_lab.py` tests passed with isolated temporary data and
  an isolated native-library cache. Existing user settings/photos were retained.

These host checks do not validate SD electrical signaling, the physical K1
switch or the white ST7735 panel. On hardware, capture the complete boot log
and a K2 mount retry. Measure GPIO14 at the module: released approximately
3.3 V and pressed approximately 0 V. A short black flash on the ST7735 can
result from backlight control and does not prove receipt of SPI commands.
