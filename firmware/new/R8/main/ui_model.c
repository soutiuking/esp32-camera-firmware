#include "ui_model.h"
#include <string.h>
#include <stdio.h>
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif
#ifndef CONFIG_CAMERA_PREVIEW_JPEG_QUALITY
#define CONFIG_CAMERA_PREVIEW_JPEG_QUALITY 9
#endif

void ui_init(ui_model_t *ui, int profile)
{
    memset(ui, 0, sizeof(*ui));
    ui->profile = profile;
    ui->sensor = 5640;
    ui->quality = 2;
    ui->grid = 0;
    ui->review = 1;
    ui->show_osd = 1;
    ui->wifi = 1;
    ui->battery = -1; // No fabricated battery reading on the board.
    ui->max_resolution = profile ? 4 : 0;
    ui->preview_width = profile ? 320 : 160;
    ui->preview_height = profile ? 240 : 120;
    ui->led1_percent = ui->led2_percent = 20;
}

void ui_tick(ui_model_t *ui, uint32_t now)
{
    if (ui->notice && (int32_t)(now - ui->notice_until) >= 0) {
        ui->notice = 0;
        if (ui->error != UI_ERR_CAMERA) { ui->error = UI_ERR_NONE; }
    }
}

static int capture(ui_model_t *ui)
{
    if (!ui->camera) { ui->error = UI_ERR_CAMERA; return UI_ACT_NONE; }
    if (!ui->card) { ui->error = UI_ERR_NO_CARD; return UI_ACT_NONE; }
    ui->error = 0;
    ui->busy = 1;
    return UI_ACT_CAPTURE;
}

int ui_key(ui_model_t *ui, int key, uint32_t now)
{
    ui_tick(ui, now);
    if (key < UI_KEY1 || key > UI_KEY4 || ui->busy) { return UI_ACT_NONE; }
    // An album scan/first-image wait keeps K1 available to return to live view,
    // but does not queue stale gallery navigation behind the storage job.
    if (ui->loading && ui->page == UI_GALLERY) {
        if (key == UI_KEY1) {
            ui->page = UI_LIVE; ui->loading = 0;
            ui->error = ui->camera ? UI_ERR_NONE : UI_ERR_CAMERA;
        }
        return UI_ACT_NONE;
    }
    ui->notice = 0;
    if(ui->page==UI_GALLERY && ui->selected==1) {
        if(key==UI_KEY4 && ui->card && ui->photo_count>0) {
            ui->selected=0;ui->busy=1;ui->error=UI_ERR_NONE;
            return UI_ACT_DELETE;
        }
        // Reload the photo to remove the confirmation panel after cancellation.
        ui->selected=0;ui->error=ui->card?UI_ERR_NONE:UI_ERR_NO_CARD;
        return ui->card && ui->photo_count>0?UI_ACT_LOAD:UI_ACT_NONE;
    }
    if (key == UI_KEY1) {
        if (ui->page == UI_LIVE) { ui->page = UI_MENU; ui->selected = 0; }
        else { ui->page = UI_LIVE; }
        ui->error = ui->camera ? UI_ERR_NONE : UI_ERR_CAMERA;
        return UI_ACT_NONE;
    }
    if (ui->page == UI_LIVE) {
        if (key == UI_KEY2) {
            ui->page = UI_GALLERY;
            ui->selected=0;
            return UI_ACT_GALLERY;
        }
        if (key == UI_KEY3) { ui->page = UI_SETTINGS; ui->selected = 0; return UI_ACT_NONE; }
        return capture(ui);
    }
    if (ui->page == UI_MENU) {
        if (key == UI_KEY2) { ui->selected = (ui->selected + 3) % 4; }
        if (key == UI_KEY3) { ui->selected = (ui->selected + 1) % 4; }
        if (key != UI_KEY4) { return UI_ACT_NONE; }
        int selection = ui->selected;
        ui->selected = 0;
        if (selection == 0) { ui->page = UI_LIVE; }
        if (selection == 1) { ui->page = UI_GALLERY; return UI_ACT_GALLERY; }
        if (selection == 2) { ui->page = UI_SETTINGS; }
        if (selection == 3) { ui->page = UI_INFO; }
        return UI_ACT_NONE;
    }
    if (ui->page == UI_GALLERY) {
        if (key == UI_KEY4) {
            if(ui->card && ui->photo_count>0) {ui->selected=1;ui->error=UI_ERR_NONE;}
            else {ui->page=UI_LIVE;}
            return UI_ACT_NONE;
        }
        if (!ui->card) {
            ui->error = UI_ERR_NO_CARD;
            // K2 explicitly retries mounting/scanning even when already in
            // the gallery; K4 remains available to leave a failed gallery.
            return key == UI_KEY2 ? UI_ACT_GALLERY : UI_ACT_NONE;
        }
        if (ui->photo_count > 0) {
            ui->photo_index = (ui->photo_index + (key == UI_KEY2 ? ui->photo_count - 1 : 1)) % ui->photo_count;
            ui->error = 0;
            return UI_ACT_LOAD;
        }
    }
    if (ui->page == UI_SETTINGS) {
        if (key == UI_KEY2) { ui->selected = (ui->selected + UI_SETTINGS_COUNT - 1) % UI_SETTINGS_COUNT; }
        if (key == UI_KEY3) { ui->selected = (ui->selected + 1) % UI_SETTINGS_COUNT; }
        if (key == UI_KEY4) {
            if (ui->selected == 0) { ui->resolution = (ui->resolution + 1) % (ui->max_resolution + 1); }
            if (ui->selected == 1) { ui->quality = (ui->quality + 1) % 3; }
            if (ui->selected == 2) { ui->grid = !ui->grid; }
            if (ui->selected == 3) { ui->review = !ui->review; }
            if (ui->selected == 4) { ui->wifi = !ui->wifi; }
            if (ui->selected == 5) { ui->led1_percent = (ui->led1_percent + 10) % 110; }
            if (ui->selected == 6) { ui->led2_percent = (ui->led2_percent + 10) % 110; }
            if (ui->selected == 7) { ui->show_osd = !ui->show_osd; }
            return UI_ACT_APPLY;
        }
    }
    if (ui->page == UI_INFO && key == UI_KEY4) { ui->page = UI_LIVE; }
    return UI_ACT_NONE;
}

void ui_settings_encode(const ui_model_t *ui, uint8_t output[UI_SETTINGS_BYTES])
{
    memset(output, 0, UI_SETTINGS_BYTES);
    output[0] = 'S'; output[1] = '3'; output[2] = 6;
    output[3] = ui->resolution; output[4] = ui->quality;
    output[5] = ui->grid; output[6] = ui->review; output[7] = ui->wifi;
    output[8] = ui->led1_percent; output[9] = ui->led2_percent;
    output[11] = !!ui->show_osd;
    uint32_t checksum = 2166136261U;
    for (int i = 0; i < 16; ++i) { checksum = (checksum ^ output[i]) * 16777619U; }
    for (int i = 0; i < 4; ++i) { output[16 + i] = checksum >> (i * 8); }
}

bool ui_settings_decode(ui_model_t *ui, const uint8_t *data, unsigned size)
{
    if (size != UI_SETTINGS_BYTES || data[0] != 'S' || data[1] != '3' ||
        (data[2] < 1 || data[2] > 6) || (data[2] == 4 && data[10] > 3) ||
        (data[2] >= 6 && data[11] > 1) ||
        data[3] > 4 || data[4] > 2 || data[5] > 1 || data[6] > 1 || data[7] > 1 ||
        data[8] > 100 || data[9] > 100) { return false; }
    uint32_t checksum = 2166136261U, stored = 0;
    for (int i = 0; i < 16; ++i) { checksum = (checksum ^ data[i]) * 16777619U; }
    for (int i = 0; i < 4; ++i) { stored |= (uint32_t)data[16 + i] << (i * 8); }
    if (stored != checksum) { return false; }
    ui->resolution = data[3] > ui->max_resolution ? 0 : data[3];
    ui->quality = data[4];
    ui->grid = data[5]; ui->review = data[6];
    // Defaults apply only when no valid settings record exists.
    ui->wifi = data[7];
    ui->led1_percent = data[8]; ui->led2_percent = data[9];
    ui->show_osd = data[2] >= 6 ? data[11] : 1;
    return true;
}

int ui_status_json(const ui_model_t *ui, uint32_t now, char *output, unsigned capacity)
{
    int led1, led2, width, height;
    ui_leds(ui, now, &led1, &led2); ui_photo_size(ui, &width, &height);
    return snprintf(output, capacity,
        "{\"page\":%d,\"selected\":%d,\"profile\":%d,\"sensor\":%d,"
        "\"card\":%d,\"camera\":%d,\"busy\":%d,\"loading\":%d,\"error\":%d,\"notice\":%d,"
        "\"width\":%d,\"height\":%d,\"quality\":%d,\"grid\":%d,\"review\":%d,"
        "\"photoIndex\":%d,\"photoCount\":%d,\"photoSession\":%lu,\"photoNumber\":%lu,\"session\":%lu,\"number\":%lu,"
        "\"led1\":%d,\"led2\":%d,\"led1Percent\":%d,\"led2Percent\":%d,"
        "\"wifi\":%d,\"wifiActive\":%d,\"wifiError\":%d,\"settingsError\":%d,"
        "\"fps\":%d.%d,\"previewWidth\":%d,\"previewHeight\":%d,\"previewQuality\":%d,\"rotation\":270,\"rotationFixed\":true,\"showOsd\":%d,\"settingsCount\":%d}",
        ui->page,ui->selected,ui->profile,ui->sensor,ui->card,ui->camera,ui->busy,ui->loading,ui->error,ui->notice,
        width,height,ui_jpeg_quality(ui),ui->grid,ui->review,ui->photo_index,ui->photo_count,
        (unsigned long)ui->photo.session,(unsigned long)ui->photo.number,
        (unsigned long)ui->session,(unsigned long)ui->number,led1,led2,ui->led1_percent,ui->led2_percent,
        ui->wifi,ui->wifi_active,ui->wifi_error,ui->settings_error,ui->fps10 / 10,ui->fps10 % 10,
        ui->preview_width,ui->preview_height,CONFIG_CAMERA_PREVIEW_JPEG_QUALITY,ui->show_osd,UI_SETTINGS_COUNT);
}

void ui_capture_result(ui_model_t *ui, int error, uint32_t session, uint32_t number, uint32_t now)
{
    ui->busy = 0;
    ui->error = error;
    ui->notice = error ? 2 : 1;
    ui->notice_until = now + (error ? 2200 : 1300);
    if (!error) { ui->session = session; ui->number = number; }
}

void ui_leds(const ui_model_t *ui, uint32_t now, int *led1, int *led2)
{
    *led1 = ui->page == UI_LIVE ? ui->camera : (int)((now / 700) % 2);
    *led2 = ui->busy ? 1 : ui->error ? (int)((now / 180) % 2) :
            (ui->notice == 1 && (int32_t)(now - ui->notice_until) < 0);
}

void ui_photo_size(const ui_model_t *ui, int *width, int *height)
{
    static const int widths[] = {320, 640, 800, 1600, 1920};
    static const int heights[] = {240, 480, 600, 1200, 1080};
    int index = ui->resolution;
    if (index < 0 || index > ui->max_resolution || index > 4) { index = 0; }
    *width = ui->profile ? widths[index] : ui->preview_width;
    *height = ui->profile ? heights[index] : ui->preview_height;
}

int ui_jpeg_quality(const ui_model_t *ui)
{
    static const int values[] = {20, 15, 10};
    return values[ui->quality >= 0 && ui->quality < 3 ? ui->quality : 1];
}

void ui_button_init(ui_button_t *button, int down, uint32_t now)
{
    button->candidate = button->stable = !!down;
    button->changed_at = now;
}

// A press edge only needs to survive two 5 ms samples, while a release must be
// stable for 30 ms. This catches short tactile taps (common on K2) without
// allowing contact chatter to fire a second event before the button is released.
enum { BUTTON_PRESS_DEBOUNCE_MS = 5, BUTTON_RELEASE_DEBOUNCE_MS = 30 };

bool ui_button_sample(ui_button_t *button, int down, uint32_t now)
{
    down = !!down;
    if (down != button->candidate) {
        button->candidate = down;
        button->changed_at = now;
    }
    unsigned threshold = button->candidate ? BUTTON_PRESS_DEBOUNCE_MS : BUTTON_RELEASE_DEBOUNCE_MS;
    if (button->candidate != button->stable &&
        (uint32_t)(now - button->changed_at) >= threshold) {
        button->stable = button->candidate;
        return button->stable != 0;
    }
    return false;
}
