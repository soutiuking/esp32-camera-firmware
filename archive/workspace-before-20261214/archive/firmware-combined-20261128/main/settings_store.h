#pragma once
#include "ui_model.h"
#include "esp_err.h"
esp_err_t settings_store_init(void);
esp_err_t settings_store_load(ui_model_t *ui);
esp_err_t settings_store_save(const ui_model_t *ui);
