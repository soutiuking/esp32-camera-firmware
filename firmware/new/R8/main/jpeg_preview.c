#include "jpeg_preview.h"
#include "board.h"
#include "display.h"
#include "photo_orientation.h"
#include "fixed_preview.h"
#include <string.h>
#include <stdio.h>
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "sdkconfig.h"
#include <stdbool.h>
#include "esp32s3/rom/tjpgd.h"
#if CONFIG_CAMERA_FAST_JPEG_PREVIEW
#include "jpeg_fixed_preview.h"
static void *s_fast_workspace;
#endif

static const char *TAG = "jpeg_preview";
static void *s_workspace;
static uint8_t *s_tile;
static uint8_t *s_band;
#if CONFIG_CAMERA_LCD_ST7735
static uint8_t *s_native_band;
#endif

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
    uint8_t *fixed_target;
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
    if(ctx->fixed_target) {
        for(unsigned i=0;i<w*h;++i) {
            const uint8_t *p=rgb+i*3;
            uint16_t color=((p[0]&0xf8)<<8)|((p[1]&0xfc)<<3)|(p[2]>>3);
            s_tile[i*2]=color>>8;s_tile[i*2+1]=color;
        }
        fixed_preview_blit(ctx->fixed_target,s_tile,rect->left,rect->top,w,h,false);
        return 1;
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
#if !CONFIG_CAMERA_FAST_JPEG_PREVIEW
    s_band = heap_caps_malloc(320*32*2,MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
#endif
#if CONFIG_CAMERA_LCD_ST7735
    s_native_band=heap_caps_malloc(160*8*2,MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA);
#endif
#if CONFIG_CAMERA_FAST_JPEG_PREVIEW
    s_fast_workspace=heap_caps_malloc(65536,MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    if(!s_fast_workspace)return ESP_ERR_NO_MEM;
    esp_err_t filter_error=jpeg_fixed_preview_init();
    if(filter_error!=ESP_OK)return filter_error;
    ESP_LOGI(TAG,"Preview JPEG: RGB565 table decoder, HVGA native rotation / VGA area reduction / QVGA interpolation");
#endif
    return s_workspace && s_tile ? ESP_OK : ESP_ERR_NO_MEM;
}

esp_err_t jpeg_preview_draw(const uint8_t *jpeg, size_t size)
{
    if (!jpeg || size < 4 || !s_workspace || !s_tile) {
        return ESP_ERR_INVALID_ARG;
    }
#if CONFIG_CAMERA_FAST_JPEG_PREVIEW
    size_t capacity=0;
    uint8_t *target=display_frame_buffer(&capacity);
    if(s_fast_workspace && target) {
        return jpeg_fixed_preview_decode(jpeg,size,target,capacity,s_fast_workspace,65536);
    }
#endif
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
#if !CONFIG_CAMERA_LCD_ST7735
    size_t frame_capacity=0;
    if(decoder.width==320 && decoder.height==240)ctx.fixed_target=display_frame_buffer(&frame_capacity);
#endif
    // ROM code runs on the CPU; this is not a JPEG hardware peripheral.
    result = jd_decomp(&decoder, draw_jpeg_tile, 0);
    if (ctx.error != ESP_OK) {
        return ctx.error;
    }
    return result == JDR_OK ? ESP_OK : ESP_FAIL;
}

esp_err_t jpeg_preview_present(const uint8_t *jpeg,size_t size)
{
    esp_err_t error=display_frame_begin();
    if(error!=ESP_OK)return error;
    error=jpeg_preview_draw(jpeg,size);
    esp_err_t present_error=display_frame_end(error==ESP_OK);
    return error==ESP_OK?present_error:error;
}

static esp_err_t preview_photo(decode_context_t *ctx,unsigned photo_turns,
                               unsigned *width,unsigned *height)
{
    JDEC decoder = {0};
    JRESULT result = jd_prepare(&decoder, read_jpeg, s_workspace, 4096, ctx);
    if (result != JDR_OK) { return ESP_FAIL; }
    *width = decoder.width; *height = decoder.height;
    unsigned scale = 0;
    while (scale < 3 && ((decoder.width >> scale) > 320 || (decoder.height >> scale) > 240)) { ++scale; }
    unsigned w = decoder.width >> scale, h = decoder.height >> scale;
    if (!w || !h || w > 320 || h > 240) { return ESP_ERR_INVALID_SIZE; }
#if CONFIG_CAMERA_LCD_ST7735
    (void)photo_turns;
#endif
    // Letterbox images without allocating a decoded full-resolution framebuffer.
    uint8_t black[640] = {0};
    for (int y = 0; y < 240; ++y) {
        esp_err_t err = display_draw(0, y, 320, 1, black);
        if (err != ESP_OK) {
            return err;
        }
    }
    ctx->origin_x = (320 - w) / 2; ctx->origin_y = (240 - h) / 2;
    ctx->image_width=w;
    result = jd_decomp(&decoder, draw_jpeg_tile, scale);
    esp_err_t error=result == JDR_OK && ctx->error == ESP_OK ? ESP_OK : ESP_FAIL;
#if !CONFIG_CAMERA_LCD_ST7735
    unsigned display_turns=photo_turns;
#if CONFIG_CAMERA_LCD_ROTATE_180
    display_turns=(display_turns+2)%4;
#endif
    if(error==ESP_OK)error=display_frame_transform_image(display_turns,ctx->origin_x,ctx->origin_y,w,h);
#endif
    if(error==ESP_OK && (photo_turns&1)) {
        unsigned original_width=*width;*width=*height;*height=original_width;
    }
    return error;
}

esp_err_t jpeg_preview_file(const char *path,unsigned *width,unsigned *height)
{
    if(!path || !width || !height || !s_workspace || !s_tile)return ESP_ERR_INVALID_ARG;
    FILE *file = fopen(path, "rb");
    if (!file) { return ESP_FAIL; }
    unsigned turns=photo_orientation_read(file);
    if(turns>3)turns=FIXED_PHOTO_TURNS;
    decode_context_t ctx = {0};
    ctx.file=file;ctx.enlarge=1;
    esp_err_t error=display_frame_begin();
    if(error==ESP_OK) {
        error=preview_photo(&ctx,turns,width,height);
        if(fclose(file)!=0 && error==ESP_OK)error=ESP_FAIL;
        file=NULL;
        esp_err_t present_error=display_frame_end(error==ESP_OK);
        if(error==ESP_OK)error=present_error;
    }
    if(file)fclose(file);
    return error;
}

esp_err_t jpeg_preview_memory_draw(const uint8_t *jpeg,size_t size,unsigned *width,unsigned *height)
{
    if(!jpeg || size<4 || !width || !height || !s_workspace || !s_tile)return ESP_ERR_INVALID_ARG;
#if !CONFIG_CAMERA_LCD_ST7735
    size_t capacity;
    if(!display_frame_buffer(&capacity))return ESP_ERR_INVALID_STATE;
#endif
    unsigned turns=photo_orientation_parse(jpeg,size);
    if(turns>3)turns=FIXED_PHOTO_TURNS;
    decode_context_t ctx={0};
    ctx.jpeg=jpeg;ctx.size=size;ctx.enlarge=1;
    return preview_photo(&ctx,turns,width,height);
}

esp_err_t jpeg_preview_memory(const uint8_t *jpeg,size_t size,unsigned *width,unsigned *height)
{
    esp_err_t error=display_frame_begin();
    if(error!=ESP_OK)return error;
    error=jpeg_preview_memory_draw(jpeg,size,width,height);
    esp_err_t present_error=display_frame_end(error==ESP_OK);
    return error==ESP_OK?present_error:error;
}
