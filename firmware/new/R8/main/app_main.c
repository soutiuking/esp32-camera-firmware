#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sdkconfig.h"
#include "board.h"
#include "camera_service.h"
#include "display.h"
#include "jpeg_preview.h"
#include "fixed_preview.h"
#include "photo_gallery.h"
#include "photo_thumb_cache.h"
#include "photo_thumbnail.h"
#include "sd_card.h"
#include "storage_worker.h"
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
static volatile uint32_t s_review_hold_until;
static bool s_settings_pending;
static uint32_t s_settings_changed;
static QueueHandle_t s_storage_events;
static uint8_t *s_thumbnail_pool;
static bool s_gallery_valid;
static bool s_scan_pending,s_load_pending;
static uint32_t s_scan_seq,s_load_seq;
static uint32_t s_load_session,s_load_number;
static bool s_display_valid;
static uint32_t s_display_session,s_display_number;
static bool s_gallery_frame_ui_valid;
static ui_model_t s_gallery_frame_ui;
static uint32_t now_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }
static int sensor_max_photo_resolution(int pid)
{ return pid == OV2640_PID ? 3 : 4; }

static void buttons_and_leds(void *arg)
{
    (void)arg;
    const int pins[] = {BOARD_KEY1, BOARD_KEY2, BOARD_KEY3, BOARD_KEY4};
    ui_button_t buttons[4];
    int levels[4];
    bool held_warning[4]={0};
    uint32_t held_since[4];
    for (int i = 0; i < 4; ++i) {
        levels[i] = gpio_get_level(pins[i]);
        ui_button_init(buttons + i, !levels[i], now_ms());
        held_since[i]=now_ms();
        ESP_LOGI(TAG, "K%d GPIO%d initial=%d (released=1, pressed=0)", i + 1, pins[i], levels[i]);
    }
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(5));
        uint32_t now = now_ms();
        for (uint8_t i = 0; i < 4; ++i) {
            int level = gpio_get_level(pins[i]);
            if (level != levels[i]) {
                levels[i] = level;
                held_since[i]=now;held_warning[i]=false;
                ESP_LOGI(TAG, "K%d GPIO%d raw=%d", i + 1, pins[i], level);
            }
            if(!level && !held_warning[i] && (uint32_t)(now-held_since[i])>=5000) {
                held_warning[i]=true;
                ESP_LOGW(TAG,"K%d GPIO%d LOW for 5s: held key or switch/wiring fault; release to check",i+1,pins[i]);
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
    xSemaphoreTake(s_lcd_lock,portMAX_DELAY);
    xSemaphoreTake(s_ui_lock, portMAX_DELAY);
    ui_tick(&s_ui, now_ms()); snapshot = s_ui;
    xSemaphoreGive(s_ui_lock);
    // Keep the completed photo and its labels together while another loads.
    // A successful photo transaction already included this exact UI.
    if(snapshot.page==UI_GALLERY && s_gallery_frame_ui_valid &&
       (s_load_pending || !memcmp(&snapshot,&s_gallery_frame_ui,sizeof(snapshot)))) {
        xSemaphoreGive(s_lcd_lock);return;
    }
    if(snapshot.page!=UI_GALLERY)s_gallery_frame_ui_valid=false;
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

static void cancel_gallery_background(void)
{
    ++s_scan_seq;++s_load_seq;
    s_scan_pending=false;s_load_pending=false;
    s_gallery_valid=false;s_display_valid=false;
    storage_worker_cancel();
}

static esp_err_t show_gallery_photo(const gallery_item_t *item,const uint8_t *jpeg,size_t size,
                                    uint16_t width,uint16_t height)
{
    unsigned decoded_width=0,decoded_height=0;
    ui_model_t composed;
    xSemaphoreTake(s_ui_lock,portMAX_DELAY);composed=s_ui;xSemaphoreGive(s_ui_lock);
    if(composed.page!=UI_GALLERY)return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_lcd_lock,portMAX_DELAY);
    esp_err_t error=display_frame_begin();
    if(error==ESP_OK) {
        error=jpeg_preview_memory_draw(jpeg,size,&decoded_width,&decoded_height);
        if(error==ESP_OK) {
            composed.photo=item->info;
            composed.photo.width=width?width:(uint16_t)decoded_width;
            composed.photo.height=height?height:(uint16_t)decoded_height;
            composed.error=UI_ERR_NONE;composed.loading=0;composed.card=1;
            error=ui_display_draw(&composed,now_ms());
        }
        esp_err_t present_error=display_frame_end(error==ESP_OK);
        if(error==ESP_OK)error=present_error;
    }
    bool shown=false;
    xSemaphoreTake(s_ui_lock,portMAX_DELAY);
    if(s_ui.page==UI_GALLERY) {
        if(error==ESP_OK) {
            s_ui.photo=composed.photo;
            s_ui.error=UI_ERR_NONE;
            s_ui.loading=0;
            s_ui.card=1;
            shown=true;
        } else {
            s_ui.error=UI_ERR_READ;
            s_ui.loading=0;
        }
    }
    xSemaphoreGive(s_ui_lock);
    if(shown) {
        s_display_session=item->info.session;
        s_display_number=item->info.number;
        s_display_valid=true;
        s_gallery_frame_ui=composed;s_gallery_frame_ui_valid=true;
    } else {
        s_display_valid=false;
    }
    xSemaphoreGive(s_lcd_lock);
    return error;
}

static bool request_scan(void)
{
    if(s_scan_pending)return true;
    storage_job_t job={.type=STORAGE_JOB_SCAN,.seq=++s_scan_seq};
    s_gallery_valid=false;
    s_scan_pending=true;
    if(storage_worker_submit(&job)!=ESP_OK) {
        s_scan_pending=false;++s_scan_seq;
        ESP_LOGE(TAG,"Gallery scan could not be queued");
        return false;
    }
    return true;
}

static bool request_photo_load(const gallery_item_t *item,bool allow_original)
{
    if(!item || s_load_pending)return false;
    storage_job_t job={.type=STORAGE_JOB_LOAD,.seq=++s_load_seq,
                       .session=item->info.session,.number=item->info.number,
                       .allow_original=allow_original};
    snprintf(job.path,sizeof(job.path),"%s",item->path);
    s_load_session=item->info.session;s_load_number=item->info.number;
    s_load_pending=true;
    if(storage_worker_submit(&job)!=ESP_OK) {
        s_load_pending=false;++s_load_seq;
        ESP_LOGE(TAG,"Photo load could not be queued");
        return false;
    }
    return true;
}

static bool request_photo_display(void)
{
    ui_model_t view;
    xSemaphoreTake(s_ui_lock,portMAX_DELAY);view=s_ui;xSemaphoreGive(s_ui_lock);
    if(view.page!=UI_GALLERY)return false;
    if(!s_gallery_valid) {
        xSemaphoreTake(s_ui_lock,portMAX_DELAY);
        if(s_ui.page==UI_GALLERY)s_ui.loading=1;
        xSemaphoreGive(s_ui_lock);
        if(!s_scan_pending && !request_scan()) {
            xSemaphoreTake(s_ui_lock,portMAX_DELAY);
            if(s_ui.page==UI_GALLERY){s_ui.error=UI_ERR_READ;s_ui.loading=0;}
            xSemaphoreGive(s_ui_lock);
        }
        return true;
    }
    const gallery_item_t *item=photo_gallery_item(view.photo_index);
    if(!item)return false;
    if(s_display_valid && s_display_session==item->info.session &&
       s_display_number==item->info.number) {
        if(view.loading) {
            xSemaphoreTake(s_ui_lock,portMAX_DELAY);
            if(s_ui.page==UI_GALLERY)s_ui.loading=0;
            xSemaphoreGive(s_ui_lock);
            return true;
        }
        return false;
    }
    if(s_load_pending) {
        if(s_load_session==item->info.session && s_load_number==item->info.number)return false;
        // The user moved to another photo. Drop the stale request instead of
        // making every further key wait behind a large old original.
        ++s_load_seq;s_load_pending=false;
        storage_worker_cancel();
    }
    const uint8_t *data;size_t size;uint16_t width,height;
    if(photo_thumb_cache_get(item->info.session,item->info.number,
                             &data,&size,&width,&height)) {
        esp_err_t error=show_gallery_photo(item,data,size,width,height);
        if(error!=ESP_OK)photo_thumb_cache_remove(item->info.session,item->info.number);
        return true;
    }
    if(!request_photo_load(item,true)) {
        xSemaphoreTake(s_ui_lock,portMAX_DELAY);
        if(s_ui.page==UI_GALLERY){s_ui.error=UI_ERR_READ;s_ui.loading=0;}
        xSemaphoreGive(s_ui_lock);
        return true;
    }
    return true;
}

static void preheat_latest(void)
{
    int count=photo_gallery_count();
    if(count<1 || s_load_pending)return;
    const gallery_item_t *item=photo_gallery_item(count-1);
    if(!item)return;
    const uint8_t *data;size_t size;uint16_t width,height;
    if(photo_thumb_cache_get(item->info.session,item->info.number,
                             &data,&size,&width,&height))return;
    if(!request_photo_load(item,false))ESP_LOGW(TAG,"Latest thumbnail preload skipped");
}

static void enter_gallery(void)
{
    bool valid=s_gallery_valid;
    int count=valid?photo_gallery_count():0;
    s_display_valid=false;
    xSemaphoreTake(s_ui_lock,portMAX_DELAY);
    s_ui.loading=1;
    s_ui.selected=0;
    s_ui.error=UI_ERR_NONE;
    if(valid) {
        s_ui.photo_count=count;
        s_ui.photo_index=count?count-1:0;
        s_ui.loading=count>0;
    }
    xSemaphoreGive(s_ui_lock);
    if(valid) {
        if(count>0)request_photo_display();
    } else if(!request_scan()) {
        xSemaphoreTake(s_ui_lock,portMAX_DELAY);
        s_ui.loading=0;s_ui.error=UI_ERR_READ;
        xSemaphoreGive(s_ui_lock);
    }
}

static bool handle_scan_event(const storage_event_t *event)
{
    if(!s_scan_pending || event->seq!=s_scan_seq)return false;
    s_scan_pending=false;
    bool mounted=event->mount_error==ESP_OK;
    if(event->error==ECANCELED) {
        s_gallery_valid=false;
        bool retry=false;
        xSemaphoreTake(s_ui_lock,portMAX_DELAY);
        if(s_ui.page==UI_GALLERY && s_ui.loading)retry=true;
        xSemaphoreGive(s_ui_lock);
        if(retry)request_scan();
        return true;
    }
    bool success=mounted && event->error==0;
    s_gallery_valid=success;
    if(success)s_display_valid=false;
    bool page_gallery=false;
    int count=success?event->count:0;
    xSemaphoreTake(s_ui_lock,portMAX_DELAY);
    s_ui.card=mounted;
    page_gallery=s_ui.page==UI_GALLERY;
    if(success) {
        s_ui.photo_count=count;
        s_ui.photo_index=count?count-1:0;
        if(page_gallery) {
            s_ui.error=UI_ERR_NONE;s_ui.loading=count>0;s_ui.selected=0;
        } else {
            s_ui.loading=0;
        }
    } else if(page_gallery) {
        s_ui.error=mounted?UI_ERR_READ:UI_ERR_NO_CARD;
        s_ui.loading=0;s_ui.selected=0;
    } else {
        s_ui.loading=0;
    }
    xSemaphoreGive(s_ui_lock);
    if(success && count>0) {
        if(page_gallery)request_photo_display();
        else preheat_latest();
    }
    return true;
}

static bool handle_load_event(storage_event_t *event)
{
    if(!s_load_pending || event->seq!=s_load_seq) {
        free(event->data);return false;
    }
    s_load_pending=false;
    bool ok=event->error==0 && event->data && event->size>=4;
    if(ok && event->thumbnail) {
        photo_thumb_cache_put(event->session,event->number,event->width,event->height,
                              event->data,event->size);
    }
    ui_model_t view;
    xSemaphoreTake(s_ui_lock,portMAX_DELAY);view=s_ui;xSemaphoreGive(s_ui_lock);
    const gallery_item_t *item=NULL;
    bool matches=false;
    if(view.page==UI_GALLERY && s_gallery_valid) {
        item=photo_gallery_item(view.photo_index);
        matches=item && item->info.session==event->session &&
                item->info.number==event->number;
    }
    bool fatal_current=false;
    if(matches) {
        if(ok) {
            esp_err_t error=show_gallery_photo(item,event->data,event->size,
                                               event->width,event->height);
            if(error!=ESP_OK) {
                if(event->thumbnail)photo_thumb_cache_remove(event->session,event->number);
                fatal_current=true;
            }
        } else if(event->error==ECANCELED) {
            /* The final request below retries the selected photo. */
        } else if(!event->allow_original) {
            /* No THM: retry through the original fallback path below. */
        } else {
            int error=event->mount_error==ESP_OK?UI_ERR_READ:UI_ERR_NO_CARD;
            xSemaphoreTake(s_ui_lock,portMAX_DELAY);
            if(s_ui.page==UI_GALLERY) {
                s_ui.error=error;s_ui.loading=0;s_ui.selected=0;
                if(error==UI_ERR_NO_CARD)s_ui.card=0;
            }
            xSemaphoreGive(s_ui_lock);
            if(error==UI_ERR_NO_CARD)s_gallery_valid=false;
            s_display_valid=false;
            fatal_current=true;
        }
    }
    free(event->data);
    bool changed=matches;
    if(view.page==UI_GALLERY && s_gallery_valid && !fatal_current) {
        if(request_photo_display())changed=true;
    }
    return changed;
}

static bool service_storage_events(void)
{
    bool changed=false;
    storage_event_t event;
    while(xQueueReceive(s_storage_events,&event,0)==pdTRUE) {
        if(event.type==STORAGE_EVENT_SCAN)changed|=handle_scan_event(&event);
        else if(event.type==STORAGE_EVENT_LOAD)changed|=handle_load_event(&event);
    }
    return changed;
}

static void delete_photo(void)
{
    xSemaphoreTake(s_ui_lock,portMAX_DELAY);ui_model_t selected=s_ui;xSemaphoreGive(s_ui_lock);
    bool was_valid=s_gallery_valid;
    draw_ui();web_service_publish(&selected);
    cancel_gallery_background();
    storage_job_t job={.type=STORAGE_JOB_DELETE,.index=selected.photo_index,
                       .session=selected.photo.session,.number=selected.photo.number};
    storage_result_t result;
    storage_worker_call(&job,&result);
    bool mounted=result.mount_error==ESP_OK;
    bool deleted=result.error==0;
    bool scan_ok=deleted && result.scan_error==0;
    int count=mounted?result.count:0;
    int error=mounted?(deleted?(scan_ok?UI_ERR_NONE:UI_ERR_READ):UI_ERR_DELETE):UI_ERR_NO_CARD;
    if(deleted)photo_thumb_cache_remove(selected.photo.session,selected.photo.number);
    if(mounted) {
        s_gallery_valid=deleted?scan_ok:was_valid;
    } else {
        s_gallery_valid=false;
    }
    uint32_t now=now_ms();
    xSemaphoreTake(s_ui_lock,portMAX_DELAY);
    s_ui.busy=0;s_ui.selected=0;
    s_ui.card=mounted;
    s_ui.error=error;
    s_ui.photo_count=count;
    s_ui.photo_index=count?(selected.photo_index<count?selected.photo_index:count-1):0;
    if(!count)memset(&s_ui.photo,0,sizeof(s_ui.photo));
    s_ui.loading=deleted && scan_ok && count>0;
    s_ui.notice=error?2:3;s_ui.notice_until=now+(error?2200:1300);
    xSemaphoreGive(s_ui_lock);
    if(deleted && scan_ok && count>0)request_photo_display();
    ESP_LOGI(TAG,"Delete S%06lu/IMG %06lu: %s; scan=%d; gallery=%d",
             (unsigned long)selected.photo.session,(unsigned long)selected.photo.number,
             deleted?"OK":strerror(result.error),result.scan_error,count);
}

static void take_photo(void)
{
    s_preview_paused=true;
    xSemaphoreTake(s_camera_lock,portMAX_DELAY);
    // Drop keys queued before the modal capture. New presses are already
    // rejected by the button task while busy; presses after busy clears stay.
    xQueueReset(s_keys);
    draw_ui();
    xSemaphoreTake(s_ui_lock,portMAX_DELAY);ui_model_t status=s_ui;xSemaphoreGive(s_ui_lock);
    web_service_publish(&status);
    cancel_gallery_background();
    int failure = UI_ERR_WRITE;
    photo_saved_t saved = {0};
    uint8_t *thumbnail=NULL;
    size_t thumbnail_size=0;
    bool review_ok=false;
    esp_err_t error = camera_service_photo_mode(true);
    if (error != ESP_OK) { failure = UI_ERR_CAMERA; goto restore; }
    camera_fb_t *frame = camera_service_get();
    if (frame) { camera_service_return(frame); }
    frame = camera_service_get();
    if (!frame) { failure = UI_ERR_CAMERA; goto restore; }
    storage_job_t job={.type=STORAGE_JOB_SAVE,.jpeg=frame->buf,.jpeg_size=frame->len,
                        .turns=FIXED_PHOTO_TURNS};
    storage_result_t result;
    storage_worker_call(&job,&result);
    saved=result.saved;
    failure = result.mount_error != ESP_OK ? UI_ERR_NO_CARD :
              result.error == 0 ? UI_ERR_NONE :
              result.error == ENOSPC ? UI_ERR_FULL : UI_ERR_WRITE;
    if (!failure) { ESP_LOGI(TAG, "Saved %s (%ux%u, %u bytes)", saved.path,
                             (unsigned)frame->width, (unsigned)frame->height, (unsigned)frame->len); }
    else { ESP_LOGE(TAG, "Save: %s", strerror(result.error)); }
    if (!failure) {
        esp_err_t thumb_error=photo_thumbnail_generate(frame->buf,frame->len,
                                                       FIXED_PHOTO_TURNS,
                                                       &thumbnail,&thumbnail_size);
        if(thumb_error==ESP_OK) {
            uint16_t display_width=0,display_height=0;
            if(photo_thumbnail_info(thumbnail,thumbnail_size,
                                    &display_width,&display_height)) {
                photo_thumb_cache_put(saved.session,saved.photo,display_width,display_height,
                                      thumbnail,thumbnail_size);
            }
            storage_job_t thumb_job={.type=STORAGE_JOB_SAVE_THUMB,
                                     .jpeg=thumbnail,.jpeg_size=thumbnail_size};
            snprintf(thumb_job.path,sizeof(thumb_job.path),"%s",saved.path);
            storage_result_t thumb_result;
            storage_worker_call(&thumb_job,&thumb_result);
            if(thumb_result.error) {
                ESP_LOGW(TAG,"Thumbnail save failed: %s",strerror(thumb_result.error));
            }
        } else {
            ESP_LOGW(TAG,"Thumbnail generation failed: %s",esp_err_to_name(thumb_error));
        }
    }
    if (!failure && status.review) {
#if !CONFIG_CAMERA_HEADLESS_UI
        unsigned w, h;
        xSemaphoreTake(s_lcd_lock,portMAX_DELAY);
        const uint8_t *review_data=thumbnail ? thumbnail : frame->buf;
        size_t review_size=thumbnail ? thumbnail_size : frame->len;
        ui_model_t review_ui=status;
        ui_capture_result(&review_ui,UI_ERR_NONE,saved.session,saved.photo,now_ms());
        review_ui.loading=0;
        esp_err_t review_error=display_frame_begin();
        if(review_error==ESP_OK) {
            review_error=jpeg_preview_memory_draw(review_data,review_size,&w,&h);
            if(review_error==ESP_OK)review_error=ui_display_draw(&review_ui,now_ms());
            esp_err_t present_error=display_frame_end(review_error==ESP_OK);
            if(review_error==ESP_OK)review_error=present_error;
        }
        xSemaphoreGive(s_lcd_lock);
        if (review_error!=ESP_OK) { ESP_LOGW(TAG, "Saved photo review failed"); }
        else { review_ok=true; }
#endif
    }
    free(thumbnail);
    camera_service_return(frame);
restore:
    error = camera_service_photo_mode(false);
    if (error != ESP_OK) { ESP_LOGW(TAG, "Preview restore: %s", esp_err_to_name(error)); }
    // Hold the finished review frame without stalling the key loop. Any key or
    // the timeout clears it; the preview task simply waits while it is active.
    s_review_hold_until=review_ok?now_ms()+1000:0;
    xSemaphoreGive(s_camera_lock);
    s_preview_paused=false;
    xSemaphoreTake(s_ui_lock, portMAX_DELAY);
    ui_capture_result(&s_ui, failure, saved.session, saved.photo, now_ms());
    if (failure == UI_ERR_NO_CARD) { s_ui.card = 0; }
    s_ui.loading=0;
    xSemaphoreGive(s_ui_lock);
    draw_ui();
    xSemaphoreTake(s_ui_lock,portMAX_DELAY);status=s_ui;xSemaphoreGive(s_ui_lock);
    web_service_publish(&status);
    if(status.card)request_scan();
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
        bool review_hold=s_review_hold_until &&
                         (int32_t)(now_ms()-s_review_hold_until)<0;
        if (s_preview_paused || snapshot.page!=UI_LIVE || snapshot.busy || review_hold) {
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
    s_storage_events = xQueueCreate(6, sizeof(storage_event_t));
    ESP_ERROR_CHECK(s_ui_lock && s_camera_lock && s_lcd_lock && s_keys && s_storage &&
                    s_storage_events ? ESP_OK : ESP_ERR_NO_MEM);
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
    s_thumbnail_pool=heap_caps_malloc(PHOTO_THUMB_CACHE_BYTES,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!s_thumbnail_pool || !photo_thumb_cache_init(s_thumbnail_pool,PHOTO_THUMB_CACHE_BYTES)) {
        ESP_LOGW(TAG,"Thumbnail PSRAM cache unavailable (%u bytes requested)",PHOTO_THUMB_CACHE_BYTES);
        free(s_thumbnail_pool);
        s_thumbnail_pool=NULL;
    } else {
        ESP_LOGI(TAG,"Thumbnail cache: %u slots x %u bytes in PSRAM; free PSRAM=%u",
                 PHOTO_THUMB_CACHE_SLOTS,PHOTO_THUMB_CACHE_SLOT_BYTES,
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    }
    ESP_LOGI(TAG, "After peripherals: key GPIO input/pull configuration follows");
    gpio_dump_io_configuration(stdout,(1ULL<<BOARD_KEY1)|(1ULL<<BOARD_KEY2)|
                                      (1ULL<<BOARD_KEY3)|(1ULL<<BOARD_KEY4));
    apply_settings();
    ESP_ERROR_CHECK(xTaskCreatePinnedToCore(camera_preview_task,"camera_preview",8192,NULL,5,NULL,1)==pdPASS?ESP_OK:ESP_ERR_NO_MEM);
    esp_err_t worker_error=storage_worker_start(s_storage,s_storage_events);
    if(worker_error!=ESP_OK) {
        ESP_LOGE(TAG,"Storage worker unavailable: %s",esp_err_to_name(worker_error));
    } else if(card_ready) {
        request_scan();
    }
    bool dirty = true;
    for (;;) {
        uint32_t now = now_ms();
        if(service_storage_events()){dirty=true;}
        xSemaphoreTake(s_ui_lock, portMAX_DELAY);
        int had_notice = s_ui.notice;
        ui_tick(&s_ui, now);
        dirty |= had_notice != s_ui.notice;
        xSemaphoreGive(s_ui_lock);
        uint8_t key;
        if (xQueueReceive(s_keys, &key, 0) == pdTRUE) {
            s_review_hold_until=0;
            bool retry_mount=false;
            xSemaphoreTake(s_ui_lock,portMAX_DELAY);
            retry_mount=key==UI_KEY4 && s_ui.page==UI_LIVE && !s_ui.card;
            xSemaphoreGive(s_ui_lock);
            if (retry_mount) {
                cancel_gallery_background();
                storage_job_t mount_job={.type=STORAGE_JOB_MOUNT};
                storage_result_t mount_result;
                storage_worker_call(&mount_job,&mount_result);
                bool card=mount_result.mount_error==ESP_OK;
                xSemaphoreTake(s_ui_lock, portMAX_DELAY);s_ui.card=card;xSemaphoreGive(s_ui_lock);
            }
            xSemaphoreTake(s_ui_lock, portMAX_DELAY);
            int old_page=s_ui.page;
            int action = ui_key(&s_ui, key, now);
            int new_page=s_ui.page;
            if(new_page!=UI_GALLERY)s_ui.loading=0;
            xSemaphoreGive(s_ui_lock);
            ESP_LOGI(TAG, "K%d handled: page %d -> %d, action=%d", key + 1, old_page, new_page, action);
            if (old_page==UI_SETTINGS && new_page!=UI_SETTINGS) { commit_settings(); }
            if (action == UI_ACT_CAPTURE) { commit_settings();take_photo(); }
            if (action == UI_ACT_GALLERY) { enter_gallery(); }
            if (action == UI_ACT_LOAD) {
                // Also restore image pixels covered by a cancelled modal.
                s_display_valid=false;request_photo_display();
            }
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
