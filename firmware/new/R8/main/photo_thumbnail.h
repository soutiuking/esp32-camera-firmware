#pragma once
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "photo_thumbnail_format.h"

// Decode at the same TJpgDec reduction that gallery preview uses, then encode
// a small JPEG. The returned buffer is PSRAM and includes the 52-byte header.
esp_err_t photo_thumbnail_generate(const uint8_t *jpeg, size_t size, unsigned turns,
                                   uint8_t **output, size_t *output_size);
