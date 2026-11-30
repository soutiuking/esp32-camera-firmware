#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

esp_err_t display_init(void);
// Call as early as app_main. On power-up GPIO46 is still a boot strap;
// firmware can suppress the backlight only after it starts executing.
esp_err_t display_backlight(bool enabled);
// Input is packed RGB565, most significant byte first. This call waits for DMA.
esp_err_t display_draw(int x, int y, int width, int height, const void *pixels);
// UI pixels in physical screen coordinates; bypasses the camera downsampler.
esp_err_t display_draw_native(int x, int y, int width, int height, const void *pixels);
esp_err_t display_color_bars(void);
esp_err_t display_status(uint16_t rgb565);
