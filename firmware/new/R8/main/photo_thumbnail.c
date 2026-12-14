#include "photo_thumbnail.h"
#include <stdlib.h>
#include "sdkconfig.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "jpeg_decoder.h"
#include "img_converters.h"

#if !defined(CONFIG_JD_FORMAT) || CONFIG_JD_FORMAT != 1
#error "Thumbnail generation requires the RGB565 JPEG decoder build"
#endif

static const char *TAG = "photo_thumb";
enum { THUMB_DECODE_WORKSPACE = 65536 };

static esp_err_t encode_thumbnail(const uint8_t *pixels, size_t pixel_bytes,
                                  uint16_t width, uint16_t height,
                                  uint16_t display_width, uint16_t display_height,
                                  unsigned turns, uint8_t **output, size_t *output_size)
{
    static const uint8_t qualities[] = {80, 65, 50, 35, 25, 15};
    uint8_t header[PHOTO_THUMB_HEADER_BYTES];
    if (!photo_thumbnail_header(header, display_width, display_height, turns)) {
        return ESP_ERR_INVALID_ARG;
    }
    size_t limit = PHOTO_THUMB_MAX_BYTES - sizeof(header);
    for (size_t i = 0; i < sizeof(qualities) / sizeof(qualities[0]); ++i) {
        uint8_t *encoded = NULL;
        size_t encoded_size = 0;
        if (!fmt2jpg((uint8_t *)pixels, pixel_bytes, width, height, PIXFORMAT_RGB565,
                     qualities[i], &encoded, &encoded_size)) {
            ESP_LOGE(TAG, "JPEG encoder unavailable");
            return ESP_FAIL;
        }
        if (encoded_size <= 2 || encoded_size - 2 > limit) {
            free(encoded);
            continue;
        }
        size_t total = sizeof(header) + encoded_size - 2;
        uint8_t *result = heap_caps_malloc(total, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!result) {
            free(encoded);
            return ESP_ERR_NO_MEM;
        }
        memcpy(result, header, sizeof(header));
        memcpy(result + sizeof(header), encoded + 2, encoded_size - 2);
        free(encoded);
        *output = result;
        *output_size = total;
        ESP_LOGI(TAG, "Thumbnail %ux%u Q%u -> %u bytes",
                 (unsigned)width, (unsigned)height, qualities[i], (unsigned)total);
        return ESP_OK;
    }
    return ESP_ERR_INVALID_SIZE;
}

esp_err_t photo_thumbnail_generate(const uint8_t *jpeg, size_t size, unsigned turns,
                                   uint8_t **output, size_t *output_size)
{
    if (!jpeg || !output || !output_size || size < 4 || turns > 3) { return ESP_ERR_INVALID_ARG; }
    *output = NULL;
    *output_size = 0;
    esp_jpeg_image_cfg_t info = {0};
    info.indata = (uint8_t *)jpeg;
    info.indata_size = size;
    info.out_scale = JPEG_IMAGE_SCALE_0;
    esp_jpeg_image_output_t original = {0};
    esp_err_t error = esp_jpeg_get_image_info(&info, &original);
    if (error != ESP_OK || !original.width || !original.height) {
        ESP_LOGW(TAG, "JPEG header: %s", esp_err_to_name(error));
        return error != ESP_OK ? error : ESP_FAIL;
    }
    unsigned scale = 0;
    while (scale < 3 && ((original.width >> scale) > PHOTO_THUMB_MAX_WIDTH ||
                         (original.height >> scale) > PHOTO_THUMB_MAX_HEIGHT)) {
        ++scale;
    }
    unsigned width = original.width >> scale;
    unsigned height = original.height >> scale;
    if (!width || !height || width > PHOTO_THUMB_MAX_WIDTH || height > PHOTO_THUMB_MAX_HEIGHT) {
        return ESP_ERR_INVALID_SIZE;
    }
    size_t pixels_size = (size_t)width * height * 2;
    uint8_t *pixels = heap_caps_malloc(pixels_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    uint8_t *workspace = heap_caps_malloc(THUMB_DECODE_WORKSPACE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!pixels || !workspace) {
        free(pixels);
        free(workspace);
        return ESP_ERR_NO_MEM;
    }
    esp_jpeg_image_cfg_t decode = {0};
    decode.indata = (uint8_t *)jpeg;
    decode.indata_size = size;
    decode.outbuf = pixels;
    decode.outbuf_size = pixels_size;
    decode.out_format = JPEG_IMAGE_FORMAT_RGB565;
    decode.out_scale = (esp_jpeg_image_scale_t)scale;
    // fmt2jpg() expects RGB565 with the high byte first.
    decode.flags.swap_color_bytes = 1;
    decode.advanced.working_buffer = workspace;
    decode.advanced.working_buffer_size = THUMB_DECODE_WORKSPACE;
    esp_jpeg_image_output_t scaled = {0};
    error = esp_jpeg_decode(&decode, &scaled);
    free(workspace);
    if (error != ESP_OK || scaled.width != width || scaled.height != height ||
        scaled.output_len != pixels_size) {
        free(pixels);
        ESP_LOGW(TAG, "JPEG decode: %s (%ux%u)", esp_err_to_name(error), (unsigned)width, (unsigned)height);
        return error != ESP_OK ? error : ESP_FAIL;
    }
    uint16_t display_width = (uint16_t)((turns & 1) ? original.height : original.width);
    uint16_t display_height = (uint16_t)((turns & 1) ? original.width : original.height);
    error = encode_thumbnail(pixels, pixels_size, (uint16_t)width, (uint16_t)height,
                             display_width, display_height, turns, output, output_size);
    free(pixels);
    return error;
}
