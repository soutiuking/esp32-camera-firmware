#include "sd_card.h"
#include "board.h"
#include <errno.h>
#include "sdkconfig.h"
#include "driver/sdmmc_host.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"

static const char *TAG = "sd_card";
static sdmmc_card_t *s_card;
static photo_store_t s_store;

esp_err_t sd_card_mount(void)
{
    if (s_card) {
        return ESP_OK;
    }
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.flags = SDMMC_HOST_FLAG_1BIT;
    host.max_freq_khz = CONFIG_CAMERA_SD_CLOCK_KHZ;
    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.width = 1;
    slot.clk = BOARD_SD_CLK;
    slot.cmd = BOARD_SD_CMD;
    slot.d0 = BOARD_SD_D0;
    slot.d1 = slot.d2 = slot.d3 = GPIO_NUM_NC;
    slot.gpio_cd = slot.gpio_wp = GPIO_NUM_NC;
    slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
    const esp_vfs_fat_sdmmc_mount_config_t mount = {
        .format_if_mount_failed = false,
        .max_files = 3,
        .allocation_unit_size = 16 * 1024,
    };
    esp_err_t err = esp_vfs_fat_sdmmc_mount("/sdcard", &host, &slot, &mount, &s_card);
    if (err != ESP_OK) {
        s_card = NULL;
        ESP_LOGW(TAG, "SD mount failed: %s; preview continues. Retry on next shutter press.",
                 esp_err_to_name(err));
        return err;
    }
    int store_err = photo_store_init(&s_store, "/sdcard/DCIM");
    if (store_err) {
        esp_vfs_fat_sdcard_unmount("/sdcard", s_card);
        s_card = NULL;
        return ESP_FAIL;
    }
    sdmmc_card_print_info(stdout, s_card);
    ESP_LOGI(TAG, "SDMMC 1-bit, %d kHz; session directory is created only on save",
             CONFIG_CAMERA_SD_CLOCK_KHZ);
    return ESP_OK;
}

int sd_card_save(const unsigned char *jpeg, size_t size, photo_saved_t *saved)
{
    return s_card ? photo_store_save(&s_store, jpeg, size, saved) : ENODEV;
}
