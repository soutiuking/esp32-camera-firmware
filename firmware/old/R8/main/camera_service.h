#pragma once
#include <stdbool.h>
#include "esp_camera.h"

esp_err_t camera_service_init(void);
esp_err_t camera_service_photo_mode(bool photo);
esp_err_t camera_service_settings(int resolution, int jpeg_quality);
camera_fb_t *camera_service_get(void);
void camera_service_return(camera_fb_t *frame);
