#pragma once
#include "ui_model.h"
#include "esp_err.h"
esp_err_t ui_display_init(void);
esp_err_t ui_display_startup(const char *stage);
esp_err_t ui_display_draw(const ui_model_t *ui, uint32_t now);
