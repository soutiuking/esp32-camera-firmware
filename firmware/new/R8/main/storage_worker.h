#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "photo_store.h"

typedef enum {
    STORAGE_JOB_SCAN = 1,
    STORAGE_JOB_LOAD,
    STORAGE_JOB_MOUNT,
    STORAGE_JOB_SAVE,
    STORAGE_JOB_SAVE_THUMB,
    STORAGE_JOB_DELETE,
} storage_job_type_t;

typedef enum {
    STORAGE_EVENT_SCAN = 1,
    STORAGE_EVENT_LOAD,
} storage_event_type_t;

typedef struct {
    int type;
    uint32_t seq;
    char path[PHOTO_PATH_MAX];
    uint32_t session, number;
    bool allow_original;
    const uint8_t *jpeg;
    size_t jpeg_size;
    unsigned turns;
    int index;
} storage_job_t;

typedef struct {
    int type;
    uint32_t seq;
    esp_err_t mount_error;
    int error;
    int count;
    uint8_t *data;              // PSRAM, ownership passes to the receiver
    size_t size;
    bool thumbnail;
    bool allow_original;
    uint16_t width, height;     // final display dimensions for a THM
    uint32_t session, number;
} storage_event_t;

typedef struct {
    esp_err_t mount_error;
    int error;
    int scan_error;
    int count;
    photo_saved_t saved;
} storage_result_t;

// The worker owns all application SD I/O. Scan/load are asynchronous and report
// through events; mount/save/delete are modal and return through result.
esp_err_t storage_worker_start(SemaphoreHandle_t storage_lock,QueueHandle_t events);
esp_err_t storage_worker_submit(const storage_job_t *job);
void storage_worker_call(storage_job_t *job,storage_result_t *result);
void storage_worker_cancel(void);
