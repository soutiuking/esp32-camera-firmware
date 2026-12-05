#include <errno.h>
#include <string.h>
#include "sdkconfig.h"
#include "board.h"
#include "camera_service.h"
#include "display.h"
#include "jpeg_preview.h"
#include "fixed_preview.h"
#include "photo_gallery.h"
#include "sd_card.h"
#include "ui_model.h"
#include "ui_display.h"
#include "settings_store.h"
#include "web_service.h"
#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "camera_app";
static QueueHandle_t s_keys;
static SemaphoreHandle_t s_ui_lock;
static SemaphoreHandle_t s_camera_lock, s_lcd_lock;
static ui_model_t s_ui;
static SemaphoreHandle_t s_storage;
static volatile bool s_preview_paused;
static bool s_settings_pending;
static uint32_t s_settings_changed;
static uint32_t now_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }
static int sensor_max_photo_resolution(int pid)
{ return pid == OV2640_PID ? 3 : 4; }

static void buttons_and_leds(void *arg)
{
    (void)arg;
    const int pins[] = {BOARD_KEY1, BOARD_KEY2, BOARD_KEY3, BOARD_KEY4};
    ui_button_t buttons[4];
    int levels[4];
    for (int i = 0; i < 4; ++i) {
        levels[i] = gpio_get_level(pins[i]);
        ui_button_init(buttons + i, !levels[i], now_ms());
        ESP_LOGI(TAG, "K%d GPIO%d initial=%d (released=1, pressed=0)", i + 1, pins[i], levels[i]);
    }
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(5));
        uint32_t now = now_ms();
        for (uint8_t i = 0; i < 4; ++i) {
            int level = gpio_get_level(pins[i]);
            if (level != levels[i]) {
                levels[i] = level;
                ESP_LOGI(TAG, "K%d GPIO%d raw=%d", i + 1, pins[i], level);
            }
            if (ui_button_sample(buttons + i, !level, now)) {
                xSemaphoreTake(s_ui_lock, portMAX_DELAY);
                bool busy = s_ui.busy;
                xSemaphoreGive(s_ui_lock);
                ESP_LOGI(TAG, "K%d debounced; busy=%d", i + 1, busy);
                if (!busy && xQueueSend(s_keys, &i, 0) != pdTRUE) { ESP_LOGW(TAG, "Key queue full"); }
            }
        }
        int ready, activity;
        xSemaphoreTake(s_ui_lock, portMAX_DELAY);
        ui_leds(&s_ui, now, &ready, &activity);
        board_led_levels(s_ui.led1_percent, s_ui.led2_percent);
        xSemaphoreGive(s_ui_lock);
        board_led_ready(ready); board_led_write(activity);
    }
}

static void draw_ui(void)
{
#if CONFIG_CAMERA_HEADLESS_UI
    return;
#else
    ui_model_t snapshot;
    xSemaphoreTake(s_ui_lock, portMAX_DELAY);
    ui_tick(&s_ui, now_ms()); snapshot = s_ui;
    xSemaphoreGive(s_ui_lock);
    xSemaphoreTake(s_lcd_lock,portMAX_DELAY);
    esp_err_t error = display_frame_begin();
    if (error==ESP_OK) {
        error=ui_display_draw(&snapshot,now_ms());
        esp_err_t present_error=display_frame_end(error==ESP_OK);
        if (error==ESP_OK) { error=present_error; }
    }
    xSemaphoreGive(s_lcd_lock);
    if (error != ESP_OK) { ESP_LOGW(TAG, "UI: %s", esp_err_to_name(error)); }
#endif
}

static void load_photo(void)
{
    const gallery_item_t *item = photo_gallery_item(s_ui.photo_index);
    if (!item) { return; }
    unsigned width = 0, height = 0;
#if CONFIG_CAMERA_HEADLESS_UI
    esp_err_t error = ESP_OK;
#else
    xSemaphoreTake(s_storage,portMAX_DELAY);
    xSemaphoreTake(s_lcd_lock,portMAX_DELAY);
    esp_err_t error = jpeg_preview_file(item->path,&width,&height);
    xSemaphoreGive(s_lcd_lock);
    xSemaphoreGive(s_storage);
#endif
    xSemaphoreTake(s_ui_lock, portMAX_DELAY);
    s_ui.photo = item->info;
    s_ui.photo.width = width; s_ui.photo.height = height;
    s_ui.error = error == ESP_OK ? UI_ERR_NONE : UI_ERR_READ;
    xSemaphoreGive(s_ui_lock);
}

static void gallery(void)
{
    xSemaphoreTake(s_storage,portMAX_DELAY);
    esp_err_t mount = sd_card_mount();
    int error = mount == ESP_OK ? photo_gallery_scan("/sdcard/DCIM") : ENODEV;
    xSemaphoreGive(s_storage);
    xSemaphoreTake(s_ui_lock, portMAX_DELAY);
    s_ui.card = mount == ESP_OK;
    s_ui.photo_count = error ? 0 : photo_gallery_count();
    s_ui.photo_index = s_ui.photo_count ? s_ui.photo_count - 1 : 0;
    s_ui.error = mount != ESP_OK ? UI_ERR_NO_CARD : error ? UI_ERR_READ : UI_ERR_NONE;
    xSemaphoreGive(s_ui_lock);
    if (!error && s_ui.photo_count) { load_photo(); }
}

static void delete_photo(void)
{
    xSemaphoreTake(s_ui_lock,portMAX_DELAY);ui_model_t selected=s_ui;xSemaphoreGive(s_ui_lock);
    draw_ui();web_service_publish(&selected);
    xSemaphoreTake(s_storage,portMAX_DELAY);
    int error=photo_gallery_delete("/sdcard/DCIM",selected.photo_index,selected.photo.session,selected.photo.number);
    int scan_error=error?0:photo_gallery_scan("/sdcard/DCIM");
    int count=photo_gallery_count();
    xSemaphoreGive(s_storage);
    xSemaphoreTake(s_ui_lock,portMAX_DELAY);
    s_ui.busy=0;s_ui.selected=0;
    s_ui.error=UI_ERR_NONE;
    s_ui.photo_count=count;
    s_ui.photo_index=count?(selected.photo_index<count?selected.photo_index:count-1):0;
    if(!count)memset(&s_ui.photo,0,sizeof(s_ui.photo));
    xSemaphoreGive(s_ui_lock);
    // Reload also removes the confirmation/busy overlay after a failed delete.
    if(count)load_photo();
    xSemaphoreTake(s_ui_lock,portMAX_DELAY);
    if(error || scan_error) {
        s_ui.error=error?UI_ERR_DELETE:UI_ERR_READ;s_ui.notice=2;s_ui.notice_until=now_ms()+2200;
    } else if(s_ui.error==UI_ERR_NONE) {
        s_ui.notice=3;s_ui.notice_until=now_ms()+1300;
    }
    xSemaphoreGive(s_ui_lock);
    ESP_LOGI(TAG,"Delete S%06lu/IMG %06lu: %s; gallery=%d",
             (unsigned long)selected.photo.session,(unsigned long)selected.photo.number,
             error?strerror(error):"OK",count);
}

static void take_photo(void)
{
    s_preview_paused=true;
    xSemaphoreTake(s_camera_lock,portMAX_DELAY);
    draw_ui();
    xSemaphoreTake(s_ui_lock,portMAX_DELAY);ui_model_t status=s_ui;xSemaphoreGive(s_ui_lock);
    web_service_publish(&status);
    xSemaphoreTake(s_storage,portMAX_DELAY);
    int failure = UI_ERR_WRITE;
    photo_saved_t saved = {0};
    if (sd_card_mount() != ESP_OK) { failure = UI_ERR_NO_CARD; goto finish; }
    esp_err_t error = camera_service_photo_mode(true);
    if (error != ESP_OK) { failure = UI_ERR_CAMERA; goto restore; }
    camera_fb_t *frame = camera_service_get();
    if (frame) { camera_service_return(frame); }
    frame = camera_service_get();
    if (!frame) { failure = UI_ERR_CAMERA; goto restore; }
    int result = sd_card_save_oriented(frame->buf,frame->len,FIXED_PHOTO_TURNS,&saved);
    failure = result == 0 ? UI_ERR_NONE : result == ENOSPC ? UI_ERR_FULL : UI_ERR_WRITE;
    if (!failure) { ESP_LOGI(TAG, "Saved %s (%ux%u, %u bytes)", saved.path,
                             (unsigned)frame->width, (unsigned)frame->height, (unsigned)frame->len); }
    else { ESP_LOGE(TAG, "Save: %s", strerror(result)); }
    camera_service_return(frame);
    if (!failure && s_ui.review) {
#if !CONFIG_CAMERA_HEADLESS_UI
        unsigned w, h;
        xSemaphoreTake(s_lcd_lock,portMAX_DELAY);
        esp_err_t review_error=jpeg_preview_file(saved.path,&w,&h);
        xSemaphoreGive(s_lcd_lock);
        if (review_error!=ESP_OK) { ESP_LOGW(TAG, "Saved photo review failed"); }
#endif
    }
restore:
    error = camera_service_photo_mode(false);
    if (error != ESP_OK) { ESP_LOGW(TAG, "Preview restore: %s", esp_err_to_name(error)); }
finish:
    xSemaphoreGive(s_camera_lock);
    s_preview_paused=false;
    xSemaphoreGive(s_storage);
    xSemaphoreTake(s_ui_lock, portMAX_DELAY);
    ui_capture_result(&s_ui, failure, saved.session, saved.photo, now_ms());
    if (failure == UI_ERR_NO_CARD) { s_ui.card = 0; }
    xSemaphoreGive(s_ui_lock);
    draw_ui();
    xSemaphoreTake(s_ui_lock,portMAX_DELAY);status=s_ui;xSemaphoreGive(s_ui_lock);
    web_service_publish(&status);
    vTaskDelay(pdMS_TO_TICKS(!failure && s_ui.review ? 1000 : 350));
    xQueueReset(s_keys);
}

static void camera_preview_task(void *arg)
{
    (void)arg;
    uint32_t retry_at=now_ms(),stats_at=retry_at;
    unsigned displayed=0,failures=0;
    uint64_t capture_us=0,decode_us=0,overlay_us=0,wait_us=0;
    display_stats_t previous;display_get_stats(&previous);
    for (;;) {
        ui_model_t snapshot;
        xSemaphoreTake(s_ui_lock,portMAX_DELAY);snapshot=s_ui;xSemaphoreGive(s_ui_lock);
        if (s_preview_paused || snapshot.page!=UI_LIVE || snapshot.busy) {
            displayed=0;stats_at=now_ms();
            capture_us=decode_us=overlay_us=wait_us=0;display_get_stats(&previous);
            vTaskDelay(pdMS_TO_TICKS(3));
            continue;
        }
        if (!snapshot.camera) {
            uint32_t now=now_ms();
            if ((uint32_t)(now-retry_at)<2000) { vTaskDelay(pdMS_TO_TICKS(10));continue; }
            retry_at=now;
            xSemaphoreTake(s_camera_lock,portMAX_DELAY);
            bool ready=camera_service_init()==ESP_OK;
            int sensor_id=5640;
            sensor_t *sensor=ready?esp_camera_sensor_get():NULL;
            int max_resolution=sensor?sensor_max_photo_resolution(sensor->id.PID):3;
            if (sensor) { sensor_id=sensor->id.PID==OV5640_PID?5640:sensor->id.PID==OV3660_PID?3660:2640; }
            xSemaphoreTake(s_ui_lock,portMAX_DELAY);
            int photo_resolution=s_ui.resolution>max_resolution?0:s_ui.resolution;
            int photo_quality=ui_jpeg_quality(&s_ui);
            xSemaphoreGive(s_ui_lock);
            camera_service_settings(photo_resolution,photo_quality);
            xSemaphoreGive(s_camera_lock);
            xSemaphoreTake(s_ui_lock,portMAX_DELAY);
            s_ui.camera=ready;s_ui.error=ready?UI_ERR_NONE:UI_ERR_CAMERA;
            if(ready){s_ui.sensor=sensor_id;s_ui.max_resolution=max_resolution;s_ui.resolution=photo_resolution;}
            snapshot=s_ui;
            xSemaphoreGive(s_ui_lock);
            draw_ui();web_service_publish(&snapshot);
            continue;
        }
        xSemaphoreTake(s_camera_lock,portMAX_DELAY);
        int64_t capture_started=esp_timer_get_time();
        camera_fb_t *frame=camera_service_get();
        capture_us+=esp_timer_get_time()-capture_started;
        if (frame) {
            xSemaphoreTake(s_ui_lock,portMAX_DELAY);
            snapshot=s_ui;
            bool live=s_ui.page==UI_LIVE&&!s_ui.busy&&!s_preview_paused;
            xSemaphoreGive(s_ui_lock);
#if CONFIG_CAMERA_HEADLESS_UI
            if(live){web_service_preview(frame->buf,frame->len);}
            esp_err_t draw_error=ESP_OK;
#else
            xSemaphoreTake(s_lcd_lock,portMAX_DELAY);
            // The menu may have changed while we waited for LCD ownership.
            xSemaphoreTake(s_ui_lock,portMAX_DELAY);
            snapshot=s_ui;live=s_ui.page==UI_LIVE&&!s_ui.busy&&!s_preview_paused;
            xSemaphoreGive(s_ui_lock);
            esp_err_t draw_error=ESP_ERR_INVALID_STATE;
            if (live) {
                int64_t waiting=esp_timer_get_time();
                draw_error=display_frame_begin_preview();
                wait_us+=esp_timer_get_time()-waiting;
                if (draw_error==ESP_OK) {
                    int64_t phase=esp_timer_get_time();
                    draw_error=jpeg_preview_draw(frame->buf,frame->len);
                    decode_us+=esp_timer_get_time()-phase;phase=esp_timer_get_time();
                    if (draw_error==ESP_OK) { draw_error=ui_display_draw(&snapshot,now_ms()); }
                    overlay_us+=esp_timer_get_time()-phase;phase=esp_timer_get_time();
                    esp_err_t present_error=display_frame_end(draw_error==ESP_OK);
                    wait_us+=esp_timer_get_time()-phase;
                    if (draw_error==ESP_OK) { draw_error=present_error; }
                }
            }
            xSemaphoreGive(s_lcd_lock);
            if(live){web_service_preview(frame->buf,frame->len);}
#endif
            size_t preview_bytes=frame->len;
            camera_service_return(frame);
            if (!live) { failures=0; }
            else if (draw_error==ESP_OK) {
                ++displayed;failures=0;
                xSemaphoreTake(s_ui_lock,portMAX_DELAY);
                if(s_ui.error==UI_ERR_PREVIEW)s_ui.error=UI_ERR_NONE;
                xSemaphoreGive(s_ui_lock);
            } else {
                // A decoder/LCD error does not mean the sensor disconnected.
                ESP_LOGW(TAG,"Preview render %ux%u (%u bytes): %s",
                         (unsigned)snapshot.preview_width,(unsigned)snapshot.preview_height,
                         (unsigned)preview_bytes,esp_err_to_name(draw_error));
                xSemaphoreTake(s_ui_lock,portMAX_DELAY);s_ui.error=UI_ERR_PREVIEW;xSemaphoreGive(s_ui_lock);
            }
        } else if (++failures>=3) {
            failures=0;
            xSemaphoreGive(s_camera_lock);
            xSemaphoreTake(s_ui_lock,portMAX_DELAY);s_ui.camera=0;s_ui.error=UI_ERR_CAMERA;snapshot=s_ui;xSemaphoreGive(s_ui_lock);
            draw_ui();web_service_publish(&snapshot);
            continue;
        }
        xSemaphoreGive(s_camera_lock);
        uint32_t now=now_ms();
        if ((uint32_t)(now-stats_at)>=5000) {
            display_stats_t current;display_get_stats(&current);
            unsigned completed=current.preview_frames-previous.preview_frames;
#if CONFIG_CAMERA_HEADLESS_UI || CONFIG_CAMERA_LCD_ST7735
            completed=displayed;
#endif
            xSemaphoreTake(s_ui_lock,portMAX_DELAY);
            s_ui.fps10=(int)(completed*10000.0/(uint32_t)(now-stats_at));
            snapshot=s_ui;
            xSemaphoreGive(s_ui_lock);
            ESP_LOGI(TAG,"Preview display %.1f fps; internal=%u PSRAM=%u; page=%d",
                     completed*1000.0/(uint32_t)(now-stats_at),
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),snapshot.page);
            if (displayed) {
                ESP_LOGI(TAG,"Pipeline ms: capture-wait=%.1f JPEG+AA=%.1f UI=%.1f buffer-wait=%.1f LCD=%.1f (overlap); LCD errors=%lu",
                         capture_us/(1000.0*displayed),
                         decode_us/(1000.0*displayed),
                         overlay_us/(1000.0*displayed),wait_us/(1000.0*displayed),
                         completed?(current.lcd_us-previous.lcd_us)/(1000.0*completed):0.0,
                         (unsigned long)(current.errors-previous.errors));
            }
            capture_us=decode_us=overlay_us=wait_us=0;previous=current;
            displayed=0;stats_at=now;
            web_service_publish(&snapshot);
        }
        vTaskDelay(pdMS_TO_TICKS(1));
    }
}

static void apply_settings(void)
{
    ui_model_t snapshot;
    xSemaphoreTake(s_ui_lock,portMAX_DELAY);snapshot=s_ui;xSemaphoreGive(s_ui_lock);
    camera_service_settings(snapshot.resolution,ui_jpeg_quality(&snapshot));
    esp_err_t error=web_service_wifi(snapshot.wifi);
    xSemaphoreTake(s_ui_lock,portMAX_DELAY);
    s_ui.wifi_active=error==ESP_OK && snapshot.wifi;s_ui.wifi_error=error!=ESP_OK;
    xSemaphoreGive(s_ui_lock);
    if (error!=ESP_OK) { ESP_LOGW(TAG,"Wi-Fi: %s",esp_err_to_name(error)); }
}

static void commit_settings(void)
{
    if (!s_settings_pending) { return; }
    ui_model_t snapshot;
    xSemaphoreTake(s_ui_lock,portMAX_DELAY);snapshot=s_ui;xSemaphoreGive(s_ui_lock);
    esp_err_t error=settings_store_save(&snapshot);
    xSemaphoreTake(s_ui_lock,portMAX_DELAY);s_ui.settings_error=error!=ESP_OK;xSemaphoreGive(s_ui_lock);
    s_settings_pending=false;
    if (error!=ESP_OK) { ESP_LOGE(TAG,"NVS settings save failed: %s",esp_err_to_name(error)); }
}

#if CONFIG_CAMERA_POWER_DIAGNOSTIC
static void camera_power_diagnostic(void)
{
    // The camera supply is hard-wired. This only isolates digital activity;
    // RESET is MCU EN and PWDN is tied low, so neither can be controlled here.
    const int inputs[] = {BOARD_CAM_SDA, BOARD_CAM_SCL, BOARD_CAM_VSYNC,
        BOARD_CAM_HREF, BOARD_CAM_PCLK, BOARD_CAM_D0, BOARD_CAM_D1,
        BOARD_CAM_D2, BOARD_CAM_D3, BOARD_CAM_D4, BOARD_CAM_D5,
        BOARD_CAM_D6, BOARD_CAM_D7};
    gpio_config_t pins = {0};
    pins.mode = GPIO_MODE_INPUT;
    for (unsigned i = 0; i < sizeof(inputs) / sizeof(inputs[0]); ++i) {
        pins.pin_bit_mask |= 1ULL << inputs[i];
    }
    ESP_ERROR_CHECK(gpio_config(&pins));
    ESP_ERROR_CHECK(gpio_set_level(BOARD_CAM_XCLK, 0));
    ESP_ERROR_CHECK(gpio_set_direction(BOARD_CAM_XCLK, GPIO_MODE_OUTPUT));
    ESP_ERROR_CHECK(display_backlight(false));
    gpio_config_t key = {.pin_bit_mask = 1ULL << BOARD_KEY4,
        .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE};
    ESP_ERROR_CHECK(gpio_config(&key));
    ESP_LOGW(TAG, "POWER A: camera supply remains connected; XCLK=0, SCCB inputs/no pulls; LCD/SD/Wi-Fi not initialized; revised-board backlight is hard-wired ON");
    ESP_LOGW(TAG, "Measure PSU CV/CC, current, 3.3V, camera 2.8V and 1.5V. K4 starts camera ONCE; do not hot-plug");
    // Require a released key followed by a stable press.
    while (!gpio_get_level(BOARD_KEY4)) { vTaskDelay(pdMS_TO_TICKS(20)); }
    unsigned stable = 0;
    while (stable < 3) {
        vTaskDelay(pdMS_TO_TICKS(20));
        stable = gpio_get_level(BOARD_KEY4) ? 0 : stable + 1;
    }
    ESP_LOGW(TAG, "POWER B: enabling XCLK and probing sensor now; compare supply/current with POWER A");
    esp_err_t error = camera_service_init();
    ESP_LOGW(TAG, "POWER B result: %s; no automatic camera retry; reset to repeat", esp_err_to_name(error));
    for (;;) { vTaskDelay(pdMS_TO_TICKS(1000)); }
}
#endif

void app_main(void)
{
#if CONFIG_CAMERA_POWER_DIAGNOSTIC
    camera_power_diagnostic();
    return;
#endif
    uint32_t boot_at=now_ms();
#if !CONFIG_CAMERA_HEADLESS_UI
    ESP_ERROR_CHECK(display_backlight(false));
#endif
    ESP_ERROR_CHECK(board_init());
#if !CONFIG_CAMERA_HEADLESS_UI
    ESP_ERROR_CHECK(display_init());
#endif
#if CONFIG_CAMERA_LCD_TEST_ONLY
    ESP_LOGI(TAG, "LCD color bars only");
    return;
#endif
#if !CONFIG_CAMERA_HEADLESS_UI
    ESP_ERROR_CHECK(ui_display_init());
    ESP_ERROR_CHECK(ui_display_startup("STARTING..."));
    ESP_ERROR_CHECK(display_backlight(true));
#endif
    ESP_LOGI(TAG,"Startup screen ready after %lu ms from app_main",(unsigned long)(now_ms()-boot_at));
#if CONFIG_CAMERA_SD_TEST_ONLY
    ESP_LOGI(TAG, "SD-only diagnostic: camera and Wi-Fi have not been initialized");
    esp_err_t sd_test = sd_card_mount();
    ESP_ERROR_CHECK(ui_display_startup(sd_test == ESP_OK ? "SD READ OK" : "SD FAIL: SEE UART"));
    ESP_LOGI(TAG, "SD-only diagnostic finished: %s; reset to repeat", esp_err_to_name(sd_test));
    return;
#endif
#if !CONFIG_CAMERA_HEADLESS_UI
    ESP_ERROR_CHECK(jpeg_preview_init());
#endif
    s_ui_lock = xSemaphoreCreateMutex();
    s_camera_lock = xSemaphoreCreateMutex();s_lcd_lock=xSemaphoreCreateMutex();
    s_storage = xSemaphoreCreateMutex();
    s_keys = xQueueCreate(4, sizeof(uint8_t));
    ESP_ERROR_CHECK(s_ui_lock && s_camera_lock && s_lcd_lock && s_keys && s_storage ? ESP_OK : ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(web_service_init(s_storage,s_keys));
#if CONFIG_CAMERA_BOARD_N16R2_PSRAM
    ui_init(&s_ui, 1);
#else
    ui_init(&s_ui, 2);
#endif
    // Do not report the ui_model's OV5640 fallback as detected hardware.
    s_ui.sensor=0;
#if CONFIG_CAMERA_PREVIEW_QQVGA
    s_ui.preview_width=160;s_ui.preview_height=120;
#elif CONFIG_CAMERA_PREVIEW_VGA
    s_ui.preview_width=640;s_ui.preview_height=480;
#elif CONFIG_CAMERA_PREVIEW_HVGA
    s_ui.preview_width=480;s_ui.preview_height=320;
#else
    s_ui.preview_width=320;s_ui.preview_height=240;
#endif
    esp_err_t setting_error=settings_store_init();
    if (setting_error==ESP_OK) { setting_error=settings_store_load(&s_ui); }
    s_ui.settings_error=setting_error!=ESP_OK;
    if (setting_error!=ESP_OK) { ESP_LOGW(TAG,"NVS load: %s; using defaults",esp_err_to_name(setting_error)); }
    ESP_ERROR_CHECK(xTaskCreate(buttons_and_leds, "keys_leds", 3072, NULL, 3, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
    camera_service_settings(s_ui.resolution, ui_jpeg_quality(&s_ui));
#if !CONFIG_CAMERA_HEADLESS_UI
    ESP_ERROR_CHECK(ui_display_startup("CAMERA..."));
#endif
    bool camera_ok = camera_service_init() == ESP_OK;
    sensor_t *initial_sensor=camera_ok?esp_camera_sensor_get():NULL;
    if(initial_sensor){
        s_ui.sensor=initial_sensor->id.PID==OV5640_PID?5640:initial_sensor->id.PID==OV3660_PID?3660:2640;
        s_ui.max_resolution=sensor_max_photo_resolution(initial_sensor->id.PID);
        if(s_ui.resolution>s_ui.max_resolution){s_ui.resolution=0;}
        camera_service_settings(s_ui.resolution,ui_jpeg_quality(&s_ui));
    }
    // Show the first valid camera frame before SD mounting or Wi-Fi startup.
    xSemaphoreTake(s_ui_lock,portMAX_DELAY);s_ui.camera=camera_ok;xSemaphoreGive(s_ui_lock);
    if (camera_ok) {
#if !CONFIG_CAMERA_HEADLESS_UI
        camera_fb_t *first=camera_service_get();
        if (first) {
            esp_err_t first_error=jpeg_preview_present(first->buf,first->len);
            camera_service_return(first);
            if (first_error==ESP_OK) {
                ESP_LOGI(TAG,"First preview ready after %lu ms from app_main",(unsigned long)(now_ms()-boot_at));
            } else {
                ESP_LOGW(TAG,"First preview render failed: %s; sensor remains connected",esp_err_to_name(first_error));
                s_ui.error=UI_ERR_PREVIEW;
            }
        } else { ESP_LOGW(TAG,"First preview frame unavailable; preview task will retry"); }
#endif
    }
    xSemaphoreTake(s_ui_lock,portMAX_DELAY);s_ui.camera=camera_ok;xSemaphoreGive(s_ui_lock);
    draw_ui();
    int card_ready=sd_card_mount()==ESP_OK;
    xSemaphoreTake(s_ui_lock,portMAX_DELAY);s_ui.card=card_ready;xSemaphoreGive(s_ui_lock);
    ESP_LOGI(TAG, "After SD mount: K1 GPIO14=%d; input configuration follows", gpio_get_level(BOARD_KEY1));
    gpio_dump_io_configuration(stdout, 1ULL << BOARD_KEY1);
    apply_settings();
    ESP_ERROR_CHECK(xTaskCreatePinnedToCore(camera_preview_task,"camera_preview",8192,NULL,5,NULL,1)==pdPASS?ESP_OK:ESP_ERR_NO_MEM);
    bool dirty = true;
    for (;;) {
        uint32_t now = now_ms();
        xSemaphoreTake(s_ui_lock, portMAX_DELAY);
        int had_notice = s_ui.notice;
        ui_tick(&s_ui, now);
        dirty |= had_notice != s_ui.notice;
        bool restore_photo=had_notice && !s_ui.notice && s_ui.page==UI_GALLERY && s_ui.photo_count>0;
        xSemaphoreGive(s_ui_lock);
        if(restore_photo)load_photo();
        uint8_t key;
        if (xQueueReceive(s_keys, &key, 0) == pdTRUE) {
            if (key == UI_KEY4 && s_ui.page == UI_LIVE && !s_ui.card) {
                xSemaphoreTake(s_storage,portMAX_DELAY);
                int card = sd_card_mount() == ESP_OK;
                xSemaphoreGive(s_storage);
                xSemaphoreTake(s_ui_lock, portMAX_DELAY); s_ui.card = card; xSemaphoreGive(s_ui_lock);
            }
            xSemaphoreTake(s_ui_lock, portMAX_DELAY);
            int old_page=s_ui.page;
            int action = ui_key(&s_ui, key, now);
            int new_page=s_ui.page;
            xSemaphoreGive(s_ui_lock);
            ESP_LOGI(TAG, "K%d handled: page %d -> %d, action=%d", key + 1, old_page, new_page, action);
            if (old_page==UI_SETTINGS && s_ui.page!=UI_SETTINGS) { commit_settings(); }
            if (action == UI_ACT_CAPTURE) { commit_settings();take_photo(); }
            if (action == UI_ACT_GALLERY) { gallery(); }
            if (action == UI_ACT_LOAD) { load_photo(); }
            if (action == UI_ACT_DELETE) { delete_photo(); }
            if (action == UI_ACT_APPLY) {
                apply_settings();s_settings_pending=true;s_settings_changed=now_ms();
            }
            dirty = true;
        }
        if (dirty) { draw_ui(); dirty = false; }
        now = now_ms(); // Capturing / decoding may have crossed a statistics boundary.
        if (s_settings_pending && (uint32_t)(now-s_settings_changed)>=700) {
            commit_settings();dirty=true;
        }
        xSemaphoreTake(s_ui_lock,portMAX_DELAY);ui_model_t status=s_ui;xSemaphoreGive(s_ui_lock);
        web_service_publish(&status);
        vTaskDelay(pdMS_TO_TICKS(s_ui.page == UI_LIVE ? 1 : 10));
    }
}
