#pragma once
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

esp_err_t display_init(void);
// Input is packed RGB565, most significant byte first. This call waits for DMA.
esp_err_t display_draw(int x, int y, int width, int height, const void *pixels);
esp_err_t display_color_bars(void);
esp_err_t display_status(uint16_t rgb565);
