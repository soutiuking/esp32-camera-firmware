#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Fixed-capacity PSRAM cache for compressed .THM files. Only the application
// task uses it; the storage worker transfers loaded buffers through its queue.
bool photo_thumb_cache_init(uint8_t *storage, size_t bytes);
void photo_thumb_cache_put(uint32_t session, uint32_t number,
                           uint16_t width, uint16_t height,
                           const uint8_t *jpeg, size_t size);
bool photo_thumb_cache_get(uint32_t session, uint32_t number,
                           const uint8_t **jpeg, size_t *size,
                           uint16_t *width, uint16_t *height);
void photo_thumb_cache_remove(uint32_t session, uint32_t number);
void photo_thumb_cache_clear(void);
