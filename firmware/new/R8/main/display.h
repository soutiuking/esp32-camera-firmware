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
// Caller holds the LCD mutex from begin through end. ST7789 stages all draws
// in PSRAM; only a successfully composed video + UI frame is sent to the panel.
esp_err_t display_frame_begin(void);
esp_err_t display_frame_begin_preview(void);
uint8_t *display_frame_buffer(size_t *capacity);
esp_err_t display_frame_overlay(const uint8_t *pixels,const uint8_t *mask);
// Stored-photo EXIF compatibility only; live preview has a fixed MCU mapping.
esp_err_t display_frame_transform_image(unsigned quarter_turns,int x,int y,int width,int height);
esp_err_t display_frame_end(bool present);
typedef struct { uint32_t preview_frames,errors;uint64_t lcd_us; } display_stats_t;
void display_get_stats(display_stats_t *stats);
// UI pixels in physical screen coordinates; bypasses the camera downsampler.
esp_err_t display_draw_native(int x, int y, int width, int height, const void *pixels);
esp_err_t display_snapshot_copy(void *pixels, size_t capacity, size_t *bytes, int *width, int *height);
esp_err_t display_color_bars(void);
esp_err_t display_status(uint16_t rgb565);
