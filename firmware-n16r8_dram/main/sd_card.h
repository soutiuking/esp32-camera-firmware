#pragma once
#include "esp_err.h"
#include "photo_store.h"

esp_err_t sd_card_mount(void);
int sd_card_save(const unsigned char *jpeg, size_t size, photo_saved_t *saved);
