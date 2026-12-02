#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

esp_err_t display_init(void);
// The final PCB ties LCD BLK to 3.3 V, so this is a no-op on that revision.
esp_err_t display_backlight(bool enabled);
// Input is packed RGB565, most significant byte first. This call waits for DMA.
esp_err_t display_draw(int x, int y, int width, int height, const void *pixels);
// UI pixels in physical screen coordinates; bypasses the camera downsampler.
esp_err_t display_draw_native(int x, int y, int width, int height, const void *pixels);
esp_err_t display_snapshot_copy(void *pixels, size_t capacity, size_t *bytes, int *width, int *height);
esp_err_t display_color_bars(void);
esp_err_t display_status(uint16_t rgb565);
