#pragma once
#include "ui_model.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
esp_err_t web_service_init(SemaphoreHandle_t storage_lock, QueueHandle_t key_queue);
esp_err_t web_service_wifi(bool enabled);
void web_service_publish(const ui_model_t *ui);
void web_service_preview(const unsigned char *jpeg, size_t size);
