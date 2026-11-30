#include "ui_display.h"
#include "ui_pixels.h"
#include "display.h"
#include "esp_heap_caps.h"

static uint16_t *s_pixels;
static uint8_t *s_mask;

esp_err_t ui_display_init(void)
{
    s_pixels = heap_caps_malloc(320 * 4 * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    s_mask = heap_caps_malloc(320 * 4, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    return s_pixels && s_mask ? ESP_OK : ESP_ERR_NO_MEM;
}

esp_err_t ui_display_draw(const ui_model_t *ui, uint32_t now)
{
    for (int y = 0; y < 240; y += 4) {
        ui_render_region(ui, now, y, 4, s_pixels, s_mask);
        int count = 0;
        for (int i = 0; i < 1280; ++i) {
            if (s_mask[i]) {
                ++count;
                uint16_t pixel = s_pixels[i];
                s_pixels[i] = (pixel >> 8) | (pixel << 8);
            }
        }
        if (count == 1280) {
            esp_err_t error = display_draw(0, y, 320, 4, s_pixels);
            if (error != ESP_OK) { return error; }
        } else if (count) {
            for (int row = 0; row < 4; ++row) {
                int x = 0;
                while (x < 320) {
                    while (x < 320 && !s_mask[row * 320 + x]) { ++x; }
                    int start = x;
                    while (x < 320 && s_mask[row * 320 + x]) { ++x; }
                    if (x > start) {
                        esp_err_t error = display_draw(start, y + row, x - start, 1, s_pixels + row * 320 + start);
                        if (error != ESP_OK) { return error; }
                    }
                }
            }
        }
    }
    return ESP_OK;
}
