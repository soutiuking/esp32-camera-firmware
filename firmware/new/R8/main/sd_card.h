#pragma once
#include "esp_err.h"
#include "photo_store.h"

// Caller serializes all SD operations with the application's storage mutex.
esp_err_t sd_card_mount(void);
int sd_card_save(const unsigned char *jpeg, size_t size, photo_saved_t *saved);
int sd_card_save_oriented(const unsigned char *jpeg,size_t size,unsigned turns,photo_saved_t *saved);
int sd_card_save_thumbnail(const char *photo_path,const unsigned char *jpeg,size_t size);
