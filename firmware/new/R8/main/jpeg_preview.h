#pragma once
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

esp_err_t jpeg_preview_init(void);
esp_err_t jpeg_preview_draw(const uint8_t *jpeg, size_t size);
// Prepare and present a synchronous frame, including the startup preview.
esp_err_t jpeg_preview_present(const uint8_t *jpeg, size_t size);
esp_err_t jpeg_preview_file(const char *path, unsigned *width, unsigned *height);
// Decode an already-loaded original or THM from RAM with the same orientation,
// scaling and screen composition used by the file-based gallery path.
esp_err_t jpeg_preview_memory(const uint8_t *jpeg, size_t size,
                              unsigned *width, unsigned *height);
// Caller owns a display frame and the LCD lock. Decode/rotate only; add UI
// before display_frame_end so a photo never reaches the LCD without its UI.
esp_err_t jpeg_preview_memory_draw(const uint8_t *jpeg, size_t size,
                                   unsigned *width, unsigned *height);
