#pragma once
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

esp_err_t jpeg_preview_init(void);
esp_err_t jpeg_preview_draw(const uint8_t *jpeg, size_t size);
// Prepare and present a synchronous frame, including the startup preview.
esp_err_t jpeg_preview_present(const uint8_t *jpeg, size_t size);
esp_err_t jpeg_preview_file(const char *path, unsigned *width, unsigned *height);
