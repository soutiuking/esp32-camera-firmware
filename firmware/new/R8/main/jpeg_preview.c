#include "jpeg_preview.h"
#include "board.h"
#include "display.h"
#include <string.h>
#include <stdio.h>
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "sdkconfig.h"
#include <stdbool.h>
#include "esp32s3/rom/tjpgd.h"

static const char *TAG = "jpeg_preview";
static void *s_workspace;
static uint8_t *s_tile;
static uint8_t *s_band;
static uint8_t *s_native_band;

typedef struct {
    const uint8_t *jpeg;
    size_t size;
    size_t offset;
    unsigned enlarge;
    bool native;
    esp_err_t error;
    FILE *file;
    int origin_x, origin_y;
    unsigned image_width;
    unsigned source_width;
} decode_context_t;

static UINT read_jpeg(JDEC *decoder, BYTE *buffer, UINT requested)
{
    decode_context_t *ctx = decoder->device;
    if (ctx->file) {
        if (buffer) { return (UINT)fread(buffer, 1, requested, ctx->file); }
        return fseek(ctx->file, requested, SEEK_CUR) == 0 ? requested : 0;
    }
    size_t available = ctx->size - ctx->offset;
    size_t take = requested < available ? requested : available;
    if (buffer) {
        memcpy(buffer, ctx->jpeg + ctx->offset, take);
    }
    ctx->offset += take;
    return (UINT)take;
}

static UINT draw_jpeg_tile(JDEC *decoder, void *bitmap, JRECT *rect)
{
    decode_context_t *ctx = decoder->device;
    const uint8_t *rgb = bitmap; // The S3 ROM software decoder emits RGB888.
    unsigned w = rect->right - rect->left + 1;
    unsigned h = rect->bottom - rect->top + 1;
    unsigned factor = ctx->enlarge;
    unsigned out_w = w * factor, out_h = h * factor;
#if CONFIG_CAMERA_LCD_ST7735
    if (ctx->native) {
        unsigned native_w=w/2,native_h=h/2;
        if (!native_w || !native_h || (rect->left&1) || (rect->top&1)) {
            ctx->error=ESP_ERR_INVALID_SIZE;return 0;
        }
        for (unsigned y=0;y<native_h;++y) {
            for (unsigned x=0;x<native_w;++x) {
                const uint8_t *p=rgb+(((y*2)*w+x*2)*3);
                uint16_t color=((p[0]&0xf8)<<8)|((p[1]&0xfc)<<3)|(p[2]>>3);
                size_t pos=((size_t)y*160+rect->left/2+x)*2;
                s_native_band[pos]=color>>8;s_native_band[pos+1]=color&0xff;
            }
        }
        if (rect->right+1<ctx->source_width) { return 1; }
        ctx->error=display_draw_native(0,4+rect->top/2,160,native_h,s_native_band);
        return ctx->error==ESP_OK;
    }
#endif
    if (w > 16 || h > 16 || out_w * out_h * 2 > 2048) {
        ctx->error = ESP_ERR_INVALID_SIZE;
        return 0;
    }
    for (unsigned y = 0; y < out_h; ++y) {
        for (unsigned x = 0; x < out_w; ++x) {
            const uint8_t *p = rgb + ((y / factor) * w + x / factor) * 3;
            uint16_t color = ((p[0] & 0xf8) << 8) | ((p[1] & 0xfc) << 3) | (p[2] >> 3);
            size_t pos = (y * out_w + x) * 2;
            if (s_band) {
                pos=(y*ctx->image_width+rect->left*factor+x)*2;
                s_band[pos]=color>>8;s_band[pos+1]=color&0xff;
            } else {
                s_tile[pos] = color >> 8;s_tile[pos + 1] = color & 0xff;
            }
        }
    }
    if (s_band) {
        if ((rect->right+1)*factor<ctx->image_width) { return 1; }
        // TJpgDec emits MCUs left-to-right. Flush a complete MCU row using
        // up to 4096 bytes per SPI transfer instead of one command per tile.
        unsigned rows_per_transfer=4096/(ctx->image_width*2);
        for (unsigned row=0;row<out_h;row+=rows_per_transfer) {
            unsigned rows=out_h-row<rows_per_transfer ? out_h-row : rows_per_transfer;
            ctx->error=display_draw(ctx->origin_x,ctx->origin_y+rect->top*factor+row,
                ctx->image_width,rows,s_band+row*ctx->image_width*2);
            if (ctx->error!=ESP_OK) { return 0; }
        }
        return 1;
    }
    ctx->error = display_draw(ctx->origin_x + rect->left * factor,
                             ctx->origin_y + rect->top * factor, out_w, out_h, s_tile);
    return ctx->error == ESP_OK;
}

esp_err_t jpeg_preview_init(void)
{
    s_workspace = heap_caps_malloc(4096, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    s_tile = heap_caps_malloc(2048, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    // Optional 20 KiB stripe improves SPI efficiency; fall back to small tiles
    // if contiguous internal memory is tight, especially on the R8 profile.
    s_band = heap_caps_malloc(320*32*2,MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    s_native_band=heap_caps_malloc(160*8*2,MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA);
    return s_workspace && s_tile ? ESP_OK : ESP_ERR_NO_MEM;
}

esp_err_t jpeg_preview_draw(const uint8_t *jpeg, size_t size)
{
    if (!jpeg || size < 4 || !s_workspace || !s_tile) {
        return ESP_ERR_INVALID_ARG;
    }
    decode_context_t ctx = {0};
    ctx.jpeg=jpeg;ctx.size=size;
    ctx.source_width=0;
    JDEC decoder = {0};
    JRESULT result = jd_prepare(&decoder, read_jpeg, s_workspace, 4096, &ctx);
    if (result != JDR_OK) {
        ESP_LOGW(TAG, "JPEG prepare error %d", result);
        return ESP_FAIL;
    }
    if (decoder.width == 160 && decoder.height == 120) {
        ctx.enlarge = 2;
    } else if (decoder.width == BOARD_LCD_WIDTH && decoder.height == BOARD_LCD_HEIGHT) {
        ctx.enlarge = 1;
#if CONFIG_CAMERA_LCD_ST7735
        ctx.native=s_native_band!=NULL;
#endif
    } else {
        ESP_LOGW(TAG, "Unexpected preview size %ux%u", decoder.width, decoder.height);
        return ESP_ERR_INVALID_SIZE;
    }
    ctx.source_width=decoder.width;
    ctx.image_width=decoder.width*ctx.enlarge;
    // ROM code runs on the CPU; this is not a JPEG hardware peripheral.
    result = jd_decomp(&decoder, draw_jpeg_tile, 0);
    if (ctx.error != ESP_OK) {
        return ctx.error;
    }
    return result == JDR_OK ? ESP_OK : ESP_FAIL;
}

esp_err_t jpeg_preview_file(const char *path, unsigned *width, unsigned *height)
{
    FILE *file = fopen(path, "rb");
    if (!file) { return ESP_FAIL; }
    decode_context_t ctx = {0};
    ctx.file=file;ctx.enlarge=1;
    JDEC decoder = {0};
    JRESULT result = jd_prepare(&decoder, read_jpeg, s_workspace, 4096, &ctx);
    if (result != JDR_OK) { fclose(file); return ESP_FAIL; }
    *width = decoder.width; *height = decoder.height;
    unsigned scale = 0;
    while (scale < 3 && ((decoder.width >> scale) > 320 || (decoder.height >> scale) > 240)) { ++scale; }
    unsigned w = decoder.width >> scale, h = decoder.height >> scale;
    if (!w || !h || w > 320 || h > 240) { fclose(file); return ESP_ERR_INVALID_SIZE; }
    // Letterbox images without allocating a decoded full-resolution framebuffer.
    uint8_t black[640] = {0};
    for (int y = 0; y < 240; ++y) {
        esp_err_t err = display_draw(0, y, 320, 1, black);
        if (err != ESP_OK) { fclose(file); return err; }
    }
    ctx.origin_x = (320 - w) / 2; ctx.origin_y = (240 - h) / 2;
    ctx.image_width=w;
    result = jd_decomp(&decoder, draw_jpeg_tile, scale);
    int close_error = fclose(file);
    return result == JDR_OK && ctx.error == ESP_OK && !close_error ? ESP_OK : ESP_FAIL;
}
