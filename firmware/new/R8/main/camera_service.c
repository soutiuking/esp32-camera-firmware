#include "camera_service.h"
#include "camera_sccb.h"
#include "board.h"
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "driver/gpio.h"

static const char *TAG = "camera_service";
static bool s_ready;
static framesize_t s_size = FRAMESIZE_INVALID;
static int s_photo_resolution;
static int s_quality = CONFIG_CAMERA_JPEG_QUALITY;
static bool s_photo_mode;
static bool s_configured_photo;
static int s_configured_quality = -1;
enum { PREVIEW_JPEG_QUALITY = CONFIG_CAMERA_PREVIEW_JPEG_QUALITY };

static framesize_t preview_size(void)
{
#if CONFIG_CAMERA_PREVIEW_QQVGA
    return FRAMESIZE_QQVGA;
#elif CONFIG_CAMERA_PREVIEW_VGA
    return FRAMESIZE_VGA;
#elif CONFIG_CAMERA_PREVIEW_HVGA
    return FRAMESIZE_HVGA;
#else
    return FRAMESIZE_QVGA;
#endif
}

static framesize_t photo_size(void)
{
    const framesize_t sizes[] = {FRAMESIZE_QVGA, FRAMESIZE_VGA, FRAMESIZE_SVGA, FRAMESIZE_UXGA, FRAMESIZE_FHD};
    return sizes[s_photo_resolution];
}

void camera_service_return(camera_fb_t *frame)
{
    if (frame) {
        esp_camera_fb_return(frame);
    }
}

camera_fb_t *camera_service_get(void)
{
    if (!s_ready) {
        return NULL;
    }
    camera_fb_t *frame = esp_camera_fb_get();
    if (frame && (frame->format != PIXFORMAT_JPEG || frame->len < 4 ||
                  frame->buf[0] != 0xff || frame->buf[1] != 0xd8 ||
                  frame->buf[frame->len - 2] != 0xff || frame->buf[frame->len - 1] != 0xd9)) {
        ESP_LOGW(TAG, "Rejected incomplete JPEG frame");
        camera_service_return(frame);
        return NULL;
    }
    return frame;
}

static esp_err_t configure(framesize_t size)
{
    int quality = s_photo_mode ? s_quality : PREVIEW_JPEG_QUALITY;
    if (s_ready && size == s_size && s_photo_mode == s_configured_photo) {
        if (quality != s_configured_quality) {
            sensor_t *sensor = esp_camera_sensor_get();
            if (sensor->set_quality(sensor, quality)) { return ESP_FAIL; }
            s_configured_quality = quality;
        }
        return ESP_OK;
    }
    // Only the application task owns camera buffers. Reinitialize with no
    // outstanding buffers so the sensor and DMA geometry change together.
    if (s_ready) {
        esp_err_t err = esp_camera_deinit();
        s_ready = false;
        s_size = FRAMESIZE_INVALID;
        if (err != ESP_OK) {
            return err;
        }
    }
    esp_err_t err = camera_sccb_prepare();
    if (err != ESP_OK) { return err; }
    // Reserve room for the LCD/UI, network snapshots and photo-mode recovery.
    bool double_buffer=!s_photo_mode && size!=FRAMESIZE_VGA &&
        heap_caps_get_free_size(MALLOC_CAP_SPIRAM)>=5*1024*1024;
    camera_config_t config = {
        .pin_pwdn = -1, .pin_reset = -1, // RESET is wired to MCU EN!
        .pin_xclk = BOARD_CAM_XCLK,
        // Reuse application-owned SCCB: external 2.8 V pullups only.
        .pin_sccb_sda = -1, .pin_sccb_scl = -1,
        .sccb_i2c_port = camera_sccb_port(),
        .pin_d0 = BOARD_CAM_D0, .pin_d1 = BOARD_CAM_D1,
        .pin_d2 = BOARD_CAM_D2, .pin_d3 = BOARD_CAM_D3,
        .pin_d4 = BOARD_CAM_D4, .pin_d5 = BOARD_CAM_D5,
        .pin_d6 = BOARD_CAM_D6, .pin_d7 = BOARD_CAM_D7,
        .pin_vsync = BOARD_CAM_VSYNC, .pin_href = BOARD_CAM_HREF,
        .pin_pclk = BOARD_CAM_PCLK,
        .xclk_freq_hz = CONFIG_CAMERA_XCLK_MHZ * 1000000,
        .ledc_timer = LEDC_TIMER_0, .ledc_channel = LEDC_CHANNEL_0,
        .pixel_format = PIXFORMAT_JPEG, .frame_size = size,
        .jpeg_quality = quality,
        .fb_count = double_buffer ? 2 : 1,
        .fb_location = CAMERA_FB_IN_PSRAM,
        .grab_mode = double_buffer ? CAMERA_GRAB_LATEST : CAMERA_GRAB_WHEN_EMPTY,
    };
    ESP_LOGI(TAG,"Camera memory: PSRAM free=%u largest=%u; internal largest=%u; slots=%u",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
             (unsigned)config.fb_count);
    err = esp_camera_init(&config);
    if(err!=ESP_OK && double_buffer) {
        // esp_camera_init cleans up a failed allocation. Recover with one slot
        // instead of leaving a detected sensor permanently marked disconnected.
        ESP_LOGW(TAG,"Double-buffer init failed (%s); retrying with one slot",esp_err_to_name(err));
        config.fb_count=1;config.grab_mode=CAMERA_GRAB_WHEN_EMPTY;
        err=esp_camera_init(&config);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Camera initialization failed: %s (0x%x)", esp_err_to_name(err), (unsigned)err);
        if (err == ESP_ERR_NOT_SUPPORTED) {
            ESP_LOGE(TAG, "No supported sensor ID was read; this also occurs when SCCB has no response");
            ESP_LOGW(TAG, "SCCB idle levels: SDA GPIO%d=%d, SCL GPIO%d=%d; expected external 2.8V pullups",
                     BOARD_CAM_SDA, gpio_get_level(BOARD_CAM_SDA),
                     BOARD_CAM_SCL, gpio_get_level(BOARD_CAM_SCL));
        }
        return err;
    }
    sensor_t *sensor = esp_camera_sensor_get();
    const char *name = NULL;
    switch (sensor->id.PID) {
    case OV5640_PID: name = "OV5640"; break;
    case OV3660_PID: name = "OV3660"; break;
    case OV2640_PID: name = "OV2640"; break;
    default:
        ESP_LOGE(TAG, "Unsupported sensor PID=0x%04x", sensor->id.PID);
        esp_camera_deinit();
        return ESP_ERR_NOT_SUPPORTED;
    }
    int mirror = 0, flip = 0;
#if CONFIG_CAMERA_SENSOR_HMIRROR
    mirror = 1;
#endif
#if CONFIG_CAMERA_SENSOR_VFLIP
    flip = 1;
#endif
    if (sensor->set_hmirror(sensor, mirror) || sensor->set_vflip(sensor, flip)) {
        esp_camera_deinit();
        return ESP_FAIL;
    }
    ESP_LOGI(TAG,"Sensor orientation: hmirror=%d vflip=%d (applies to preview and photos)",mirror,flip);
    s_ready = true;
    s_size = size;
    s_configured_photo = s_photo_mode;
    s_configured_quality = quality;
    ESP_LOGI(TAG, "%s detected; JPEG %ux%u, quality=%d, buffer=%d bytes",
             name, resolution[size].width, resolution[size].height,
             quality, CONFIG_CAMERA_JPEG_MODE_FRAME_SIZE);
    vTaskDelay(pdMS_TO_TICKS(150));
    for (int i = 0; i < 3; ++i) {
        camera_fb_t *frame = camera_service_get();
        if (!frame) {
            ESP_LOGE(TAG, "Camera warm-up frame %d timed out", i + 1);
            esp_camera_deinit();
            s_ready = false;
            s_size = FRAMESIZE_INVALID;
            return ESP_ERR_TIMEOUT;
        }
        camera_service_return(frame);
    }
    return ESP_OK;
}

esp_err_t camera_service_init(void)
{
    // Explicit initialization also serves as recovery after repeated timeouts.
    s_size = FRAMESIZE_INVALID;
    s_photo_mode = false;
    return configure(preview_size());
}
esp_err_t camera_service_photo_mode(bool photo)
{
    s_photo_mode = photo;
    return configure(photo ? photo_size() : preview_size());
}

esp_err_t camera_service_settings(int resolution, int jpeg_quality)
{
    if (resolution < 0 || resolution > 4 || jpeg_quality < 10 || jpeg_quality > 40) {
        return ESP_ERR_INVALID_ARG;
    }
    s_photo_resolution = resolution;
    s_quality = jpeg_quality;
    // Changing the saved-photo setting must never degrade the live preview.
    return ESP_OK;
}
