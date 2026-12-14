#include "settings_store.h"
#include "nvs.h"
#include "nvs_flash.h"

esp_err_t settings_store_init(void)
{
    // Do not erase an existing NVS partition automatically on an error.
    return nvs_flash_init();
}
esp_err_t settings_store_load(ui_model_t *ui)
{
    nvs_handle_t handle;
    esp_err_t error = nvs_open("camera", NVS_READONLY, &handle);
    if (error == ESP_ERR_NVS_NOT_FOUND) { return ESP_OK; }
    if (error != ESP_OK) { return error; }
    uint8_t bytes[UI_SETTINGS_BYTES]; size_t size = sizeof(bytes);
    error = nvs_get_blob(handle, "settings", bytes, &size);
    nvs_close(handle);
    if (error == ESP_ERR_NVS_NOT_FOUND) { return ESP_OK; }
    if (error != ESP_OK) { return error; }
    return ui_settings_decode(ui, bytes, size) ? ESP_OK : ESP_ERR_INVALID_CRC;
}
esp_err_t settings_store_save(const ui_model_t *ui)
{
    uint8_t bytes[UI_SETTINGS_BYTES]; ui_settings_encode(ui, bytes);
    nvs_handle_t handle;
    esp_err_t error = nvs_open("camera", NVS_READWRITE, &handle);
    if (error != ESP_OK) { return error; }
    error = nvs_set_blob(handle, "settings", bytes, sizeof(bytes));
    if (error == ESP_OK) { error = nvs_commit(handle); }
    nvs_close(handle);
    return error;
}
