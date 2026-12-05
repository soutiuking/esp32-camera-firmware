#include "ui_display.h"
#include "ui_pixels.h"
#include "display.h"
#include "esp_heap_caps.h"
#include "sdkconfig.h"
#include "esp_check.h"
#include <string.h>

#if CONFIG_CAMERA_LCD_ST7735
#define UI_WIDTH 160
#define UI_HEIGHT 128
#define UI_RENDER ui_render_small_region
#define UI_DRAW display_draw_native
#else
#define UI_WIDTH 320
#define UI_HEIGHT 240
#define UI_RENDER ui_render_region
#define UI_DRAW display_draw
#endif

static uint16_t *s_pixels;
static uint8_t *s_mask;
#if !CONFIG_CAMERA_LCD_ST7735
static uint8_t *s_cached_pixels,*s_cached_mask;
static ui_model_t s_cached_ui;
static bool s_cache_valid;
#endif

esp_err_t ui_display_init(void)
{
    s_pixels = heap_caps_malloc(UI_WIDTH * 4 * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    s_mask = heap_caps_malloc(UI_WIDTH * 4, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
#if !CONFIG_CAMERA_LCD_ST7735
    s_cached_pixels=heap_caps_malloc(UI_WIDTH*UI_HEIGHT*2,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    s_cached_mask=heap_caps_malloc(UI_WIDTH*UI_HEIGHT,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
#endif
    return s_pixels && s_mask ? ESP_OK : ESP_ERR_NO_MEM;
}

esp_err_t ui_display_startup(const char *stage)
{
    for (int y=0;y<UI_HEIGHT;y+=4) {
        ui_render_startup_region(UI_WIDTH==160,stage,y,4,s_pixels,s_mask);
        for (int i=0;i<UI_WIDTH*4;++i) {
            uint16_t pixel=s_pixels[i];s_pixels[i]=(pixel>>8)|(pixel<<8);
        }
        ESP_RETURN_ON_ERROR(UI_DRAW(0,y,UI_WIDTH,4,s_pixels),"startup_ui","draw");
    }
    return ESP_OK;
}

esp_err_t ui_display_draw(const ui_model_t *ui, uint32_t now)
{
#if !CONFIG_CAMERA_LCD_ST7735
    if(s_cached_pixels && s_cached_mask) {
        // The current renderers depend only on the model (now is unused).
        // Reuse glyphs and mask until settings/status/notice fields change.
        if(!s_cache_valid || memcmp(ui,&s_cached_ui,sizeof(*ui))) {
            for(int y=0;y<UI_HEIGHT;y+=4) {
                UI_RENDER(ui,now,y,4,s_pixels,s_mask);
                for(int i=0;i<UI_WIDTH*4;++i) {
                    size_t pos=(size_t)y*UI_WIDTH+i;
                    s_cached_mask[pos]=s_mask[i];
                    if(s_mask[i]){s_cached_pixels[pos*2]=s_pixels[i]>>8;s_cached_pixels[pos*2+1]=s_pixels[i];}
                }
            }
            s_cached_ui=*ui;s_cache_valid=true;
        }
        size_t capacity;
        if(display_frame_buffer(&capacity))return display_frame_overlay(s_cached_pixels,s_cached_mask);
    }
#endif
    for (int y = 0; y < UI_HEIGHT; y += 4) {
        UI_RENDER(ui, now, y, 4, s_pixels, s_mask);
        int count = 0;
        for (int i = 0; i < UI_WIDTH*4; ++i) {
            if (s_mask[i]) {
                ++count;
                uint16_t pixel = s_pixels[i];
                s_pixels[i] = (pixel >> 8) | (pixel << 8);
            }
        }
        if (count == UI_WIDTH*4) {
            esp_err_t error = UI_DRAW(0, y, UI_WIDTH, 4, s_pixels);
            if (error != ESP_OK) { return error; }
        } else if (count) {
            for (int row = 0; row < 4; ++row) {
                int x = 0;
                while (x < UI_WIDTH) {
                    while (x < UI_WIDTH && !s_mask[row * UI_WIDTH + x]) { ++x; }
                    int start = x;
                    while (x < UI_WIDTH && s_mask[row * UI_WIDTH + x]) { ++x; }
                    if (x > start) {
                        esp_err_t error = UI_DRAW(start, y + row, x - start, 1, s_pixels + row * UI_WIDTH + start);
                        if (error != ESP_OK) { return error; }
                    }
                }
            }
        }
    }
    return ESP_OK;
}
