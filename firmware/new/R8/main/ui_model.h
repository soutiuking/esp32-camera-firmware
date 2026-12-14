#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { UI_LIVE, UI_MENU, UI_GALLERY, UI_SETTINGS, UI_INFO };
enum { UI_ACT_NONE, UI_ACT_CAPTURE, UI_ACT_GALLERY, UI_ACT_LOAD, UI_ACT_APPLY, UI_ACT_DELETE };
#define UI_HAS_GALLERY_DELETE 1
enum { UI_ERR_NONE, UI_ERR_NO_CARD, UI_ERR_FULL, UI_ERR_CAMERA, UI_ERR_WRITE, UI_ERR_READ, UI_ERR_DELETE, UI_ERR_PREVIEW };
enum { UI_KEY1 = 0, UI_KEY2, UI_KEY3, UI_KEY4 };
typedef struct {
    uint32_t session, number;
    uint16_t width, height;
} ui_photo_t;
typedef struct {
    int page, selected, photo_index, photo_count;
    int profile, sensor, resolution, quality, grid, review;
    int card, camera, busy, error, notice, battery;
    int fps10, max_resolution, preview_width, preview_height;
    int wifi, wifi_active, wifi_error, led1_percent, led2_percent, settings_error;
    uint32_t session, number, notice_until;
    ui_photo_t photo;
    int show_osd;
    int loading;
} ui_model_t;

void ui_init(ui_model_t *ui, int profile);
int ui_key(ui_model_t *ui, int key, uint32_t now);
void ui_tick(ui_model_t *ui, uint32_t now);
void ui_capture_result(ui_model_t *ui, int error, uint32_t session, uint32_t number, uint32_t now);
void ui_leds(const ui_model_t *ui, uint32_t now, int *led1, int *led2);
void ui_photo_size(const ui_model_t *ui, int *width, int *height);
int ui_jpeg_quality(const ui_model_t *ui);
enum { UI_SETTINGS_COUNT = 8, UI_SETTINGS_BYTES = 20 };
// Stable versioned storage format, independent of compiler struct packing.
void ui_settings_encode(const ui_model_t *ui, uint8_t output[UI_SETTINGS_BYTES]);
bool ui_settings_decode(ui_model_t *ui, const uint8_t *data, unsigned size);
int ui_status_json(const ui_model_t *ui, uint32_t now, char *output, unsigned capacity);

// Both firmware and local preview feed physical levels through this filter.
typedef struct {
    uint8_t candidate, stable;
    uint32_t changed_at;
} ui_button_t;
void ui_button_init(ui_button_t *button, int down, uint32_t now);
bool ui_button_sample(ui_button_t *button, int down, uint32_t now);
