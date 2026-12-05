#pragma once
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
esp_err_t jpeg_fixed_preview_init(void);
esp_err_t jpeg_fixed_preview_decode(const uint8_t *jpeg,size_t size,uint8_t *target,
                                     size_t capacity,void *workspace,size_t workspace_size);
