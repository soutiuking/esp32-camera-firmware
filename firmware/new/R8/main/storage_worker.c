#include "storage_worker.h"
#include "sd_card.h"
#include "photo_gallery.h"
#include "photo_thumbnail_format.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifndef ECANCELED
#define ECANCELED EINTR
#endif

static const char *TAG = "storage";
enum {
    NORMAL_JOBS = 3,
    URGENT_JOBS = 2,
    WORKER_STACK = 8192,
    WORKER_PRIORITY = 1,
    LOAD_MAX_BYTES = 2 * 1024 * 1024,
};

static SemaphoreHandle_t s_storage_lock;
static QueueHandle_t s_normal_jobs, s_urgent_jobs, s_events;
static SemaphoreHandle_t s_jobs_ready, s_call_done;
static storage_result_t *s_call_result;
static volatile uint32_t s_cancel_generation;
static bool s_worker_running;

static bool is_blocking(int type)
{
    return type == STORAGE_JOB_MOUNT || type == STORAGE_JOB_SAVE ||
           type == STORAGE_JOB_SAVE_THUMB || type == STORAGE_JOB_DELETE;
}

static bool jpeg_complete(const uint8_t *jpeg,size_t size)
{
    return jpeg && size >= 4 && jpeg[0] == 0xff && jpeg[1] == 0xd8 &&
           jpeg[size - 2] == 0xff && jpeg[size - 1] == 0xd9;
}

typedef struct { uint32_t generation; } cancel_context_t;
static bool cancel_check(void *context)
{
    cancel_context_t *cancel=context;
    return s_cancel_generation != cancel->generation;
}

static int read_photo_file(const char *path,size_t max_bytes,uint32_t generation,
                           uint8_t **data,size_t *size)
{
    *data=NULL;*size=0;
    struct stat info;
    if(stat(path,&info))return errno?errno:EIO;
    if(!S_ISREG(info.st_mode))return EINVAL;
    if(info.st_size<=0 || (uint64_t)info.st_size>max_bytes)return EFBIG;
    size_t length=(size_t)info.st_size;
    uint8_t *buffer=heap_caps_malloc(length,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!buffer)return ENOMEM;
    FILE *file=fopen(path,"rb");
    if(!file){free(buffer);return errno?errno:EIO;}
    size_t offset=0;
    while(offset<length) {
        if(s_cancel_generation!=generation) {
            fclose(file);free(buffer);return ECANCELED;
        }
        size_t want=length-offset;
        if(want>4096)want=4096;
        size_t got=fread(buffer+offset,1,want,file);
        if(!got) {
            int error=ferror(file)?(errno?errno:EIO):EIO;
            fclose(file);free(buffer);return error;
        }
        offset+=got;
    }
    if(fclose(file)!=0){free(buffer);return errno?errno:EIO;}
    if(s_cancel_generation!=generation){free(buffer);return ECANCELED;}
    *data=buffer;*size=length;
    return 0;
}

static void send_event(const storage_event_t *event)
{
    if(!s_events)return;
    if(xQueueSend(s_events,event,portMAX_DELAY)!=pdTRUE) {
        ESP_LOGE(TAG,"Storage event queue unavailable");
        if(event->type==STORAGE_EVENT_LOAD && event->data)free(event->data);
    }
}

static void process_scan(const storage_job_t *job)
{
    storage_event_t event={.type=STORAGE_EVENT_SCAN,.seq=job->seq};
    cancel_context_t cancel={.generation=s_cancel_generation};
    int64_t started=esp_timer_get_time();
    xSemaphoreTake(s_storage_lock,portMAX_DELAY);
    event.mount_error=sd_card_mount();
    if(event.mount_error==ESP_OK) {
        event.error=photo_gallery_scan_cancelable("/sdcard/DCIM",cancel_check,&cancel);
        event.count=event.error?0:photo_gallery_count();
    } else {
        event.error=ENODEV;
    }
    xSemaphoreGive(s_storage_lock);
    ESP_LOGI(TAG,"Scan after %lld ms: mount=%s scan=%d count=%d",
             (long long)((esp_timer_get_time()-started)/1000),
             esp_err_to_name(event.mount_error),event.error,event.count);
    send_event(&event);
}

static bool try_thumbnail(const storage_job_t *job,uint32_t generation,
                          uint8_t **data,size_t *size,uint16_t *width,uint16_t *height,
                          int *error)
{
    char thumb_path[PHOTO_PATH_MAX];
    if(!photo_thumbnail_path(job->path,thumb_path,sizeof(thumb_path))) {
        *error=EINVAL;return false;
    }
    int result=read_photo_file(thumb_path,PHOTO_THUMB_MAX_BYTES,generation,data,size);
    if(result) { *error=result;return false; }
    if(!jpeg_complete(*data,*size) ||
       !photo_thumbnail_info(*data,*size,width,height)) {
        free(*data);*data=NULL;*size=0;*error=EINVAL;return false;
    }
    return true;
}

static void process_load(const storage_job_t *job)
{
    storage_event_t event={.type=STORAGE_EVENT_LOAD,.seq=job->seq,
                           .session=job->session,.number=job->number,
                           .allow_original=job->allow_original};
    uint32_t generation=s_cancel_generation;
    int64_t started=esp_timer_get_time();
    xSemaphoreTake(s_storage_lock,portMAX_DELAY);
    event.mount_error=sd_card_mount();
    if(event.mount_error!=ESP_OK) {
        event.error=ENODEV;
    } else if(try_thumbnail(job,generation,&event.data,&event.size,
                            &event.width,&event.height,&event.error)) {
        event.thumbnail=true;
    } else if(job->allow_original && event.error!=ECANCELED) {
        event.error=read_photo_file(job->path,LOAD_MAX_BYTES,generation,&event.data,&event.size);
        if(!event.error && !jpeg_complete(event.data,event.size)) {
            free(event.data);event.data=NULL;event.size=0;event.error=EINVAL;
        }
        event.thumbnail=false;
    }
    xSemaphoreGive(s_storage_lock);
    ESP_LOGI(TAG,"Load S%06lu/%06lu %s after %lld ms: error=%d bytes=%u",
             (unsigned long)job->session,(unsigned long)job->number,
             event.thumbnail?"THM":"JPG",(long long)((esp_timer_get_time()-started)/1000),
             event.error,(unsigned)event.size);
    if(event.error==ECANCELED) {
        free(event.data);event.data=NULL;event.size=0;
    }
    send_event(&event);
}

static void complete_call(const storage_result_t *result)
{
    if(s_call_result)*s_call_result=*result;
    xSemaphoreGive(s_call_done);
}

static void process_blocking(const storage_job_t *job)
{
    storage_result_t result={0};
    xSemaphoreTake(s_storage_lock,portMAX_DELAY);
    switch(job->type) {
    case STORAGE_JOB_MOUNT:
        result.mount_error=sd_card_mount();
        break;
    case STORAGE_JOB_SAVE:
        result.mount_error=sd_card_mount();
        result.error=result.mount_error==ESP_OK
            ? sd_card_save_oriented(job->jpeg,job->jpeg_size,job->turns,&result.saved)
            : ENODEV;
        ESP_LOGI(TAG,"Save %u bytes turns=%u: error=%d",
                 (unsigned)job->jpeg_size,job->turns,result.error);
        break;
    case STORAGE_JOB_SAVE_THUMB:
        result.error=sd_card_save_thumbnail(job->path,job->jpeg,job->jpeg_size);
        break;
    case STORAGE_JOB_DELETE:
        result.mount_error=sd_card_mount();
        if(result.mount_error==ESP_OK) {
            result.error=photo_gallery_delete("/sdcard/DCIM",job->index,
                                              job->session,job->number);
            if(!result.error) {
                result.scan_error=photo_gallery_scan("/sdcard/DCIM");
            }
            result.count=photo_gallery_count();
        } else {
            result.error=ENODEV;
        }
        ESP_LOGI(TAG,"Delete S%06lu/%06lu: error=%d scan=%d count=%d",
                 (unsigned long)job->session,(unsigned long)job->number,
                 result.error,result.scan_error,result.count);
        break;
    default:
        result.error=EINVAL;
        break;
    }
    xSemaphoreGive(s_storage_lock);
    complete_call(&result);
}

static void storage_worker_task(void *arg)
{
    (void)arg;
    for(;;) {
        if(xSemaphoreTake(s_jobs_ready,portMAX_DELAY)!=pdTRUE)continue;
        for(;;) {
            storage_job_t job;
            if(xQueueReceive(s_urgent_jobs,&job,0)!=pdTRUE &&
               xQueueReceive(s_normal_jobs,&job,0)!=pdTRUE)break;
            if(is_blocking(job.type))process_blocking(&job);
            else if(job.type==STORAGE_JOB_SCAN)process_scan(&job);
            else if(job.type==STORAGE_JOB_LOAD)process_load(&job);
        }
    }
}

esp_err_t storage_worker_start(SemaphoreHandle_t storage_lock,QueueHandle_t events)
{
    if(s_worker_running)return ESP_OK;
    if(!storage_lock || !events)return ESP_ERR_INVALID_ARG;
    s_storage_lock=storage_lock;s_events=events;
    s_normal_jobs=xQueueCreate(NORMAL_JOBS,sizeof(storage_job_t));
    s_urgent_jobs=xQueueCreate(URGENT_JOBS,sizeof(storage_job_t));
    s_jobs_ready=xSemaphoreCreateCounting(NORMAL_JOBS+URGENT_JOBS,0);
    s_call_done=xSemaphoreCreateBinary();
    if(!s_normal_jobs || !s_urgent_jobs || !s_jobs_ready || !s_call_done) {
        if(s_normal_jobs){vQueueDelete(s_normal_jobs);s_normal_jobs=NULL;}
        if(s_urgent_jobs){vQueueDelete(s_urgent_jobs);s_urgent_jobs=NULL;}
        if(s_jobs_ready){vSemaphoreDelete(s_jobs_ready);s_jobs_ready=NULL;}
        if(s_call_done){vSemaphoreDelete(s_call_done);s_call_done=NULL;}
        s_storage_lock=NULL;s_events=NULL;
        return ESP_ERR_NO_MEM;
    }
    if(xTaskCreatePinnedToCore(storage_worker_task,"storage",WORKER_STACK,NULL,
                               WORKER_PRIORITY,NULL,0)!=pdPASS) {
        vQueueDelete(s_normal_jobs);s_normal_jobs=NULL;
        vQueueDelete(s_urgent_jobs);s_urgent_jobs=NULL;
        vSemaphoreDelete(s_jobs_ready);s_jobs_ready=NULL;
        vSemaphoreDelete(s_call_done);s_call_done=NULL;
        s_storage_lock=NULL;s_events=NULL;
        return ESP_ERR_NO_MEM;
    }
    s_worker_running=true;
    return ESP_OK;
}

esp_err_t storage_worker_submit(const storage_job_t *job)
{
    if(!job || !s_worker_running || is_blocking(job->type))return ESP_ERR_INVALID_ARG;
    if(xQueueSend(s_normal_jobs,job,0)!=pdTRUE)return ESP_ERR_NO_MEM;
    xSemaphoreGive(s_jobs_ready);
    return ESP_OK;
}

void storage_worker_call(storage_job_t *job,storage_result_t *result)
{
    if(!job || !result || !s_worker_running || !is_blocking(job->type)) {
        if(result) {
            memset(result,0,sizeof(*result));
            result->mount_error=ESP_ERR_INVALID_STATE;
            result->error=EIO;
        }
        return;
    }
    // Abort an active background scan/load before the modal operation.
    storage_worker_cancel();
    xSemaphoreTake(s_call_done,0);
    s_call_result=result;
    if(xQueueSend(s_urgent_jobs,job,portMAX_DELAY)!=pdTRUE) {
        memset(result,0,sizeof(*result));
        return;
    }
    xSemaphoreGive(s_jobs_ready);
    xSemaphoreTake(s_call_done,portMAX_DELAY);
    s_call_result=NULL;
}

void storage_worker_cancel(void)
{
    ++s_cancel_generation;
}
