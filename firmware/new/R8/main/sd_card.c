#include "sd_card.h"
#include "board.h"
#include <dirent.h>
#include <errno.h>
#include <string.h>
#include "sdkconfig.h"
#include "driver/gpio.h"
#include "driver/sdmmc_host.h"
#include "diskio_impl.h"
#include "diskio_sdmmc.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdmmc_cmd.h"

static const char *TAG = "sd_card";
static sdmmc_card_t s_card;
static photo_store_t s_store;
static bool s_mounted, s_probing;
static bool s_clock_known, s_clock_continuous;

// Keep the clock continuous throughout identification, including idle clocks.
static esp_err_t probe_clock(int slot, bool always_on)
{
    bool continuous = s_probing || always_on;
    // IDF issues an UPDATE_CLK command even when the setting is unchanged.
    // Avoid another update at ACMD41 when probing already keeps clocks on.
    if (s_clock_known && s_clock_continuous == continuous) { return ESP_OK; }
    esp_err_t err = sdmmc_host_set_cclk_always_on(slot, continuous);
    if (err == ESP_OK) {
        s_clock_known = true;
        s_clock_continuous = continuous;
    }
    return err;
}

static esp_err_t set_clock(int slot, uint32_t frequency)
{
    esp_err_t err = sdmmc_host_set_card_clk(slot, frequency);
    // IDF set_card_clk re-enables low-power clock gating on success.
    s_clock_known = err == ESP_OK;
    s_clock_continuous = false;
    return err == ESP_OK ? probe_clock(slot, false) : err;
}

#if CONFIG_CAMERA_SD_TEST_ONLY
static esp_err_t sample_idle_bus(int clock_level)
{
    esp_err_t err = gpio_set_level(BOARD_SD_CLK, clock_level);
    if (err != ESP_OK) { return err; }
    vTaskDelay(pdMS_TO_TICKS(5));
    unsigned cmd_high = 0, d0_high = 0;
    for (unsigned i = 0; i < 32; ++i) {
        cmd_high += gpio_get_level(BOARD_SD_CMD) != 0;
        d0_high += gpio_get_level(BOARD_SD_D0) != 0;
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    ESP_LOGI(TAG, "GPIO-only test before SDMMC: CLK=%d CMD high=%u/32 DAT0 high=%u/32",
             clock_level, cmd_high, d0_high);
    return ESP_OK;
}
#endif

static esp_err_t transaction(int slot, sdmmc_command_t *cmd)
{
    int64_t started = esp_timer_get_time();
    esp_err_t err = sdmmc_host_do_transaction(slot, cmd);
    if (s_probing) {
        // IDF returns transport completion here; response errors are reported
        // separately in cmd->error. On failure RESP can contain stale data.
        esp_err_t result = err == ESP_OK ? cmd->error : err;
        bool response_valid = result == ESP_OK && (cmd->flags & SCF_RSP_PRESENT);
        ESP_LOGI(TAG, "probe CMD%d arg=0x%08lx: %s (transport=%s, command=%s), %lld ms; CMD=%d DAT0=%d",
                 (int)cmd->opcode, (unsigned long)cmd->arg, esp_err_to_name(result),
                 esp_err_to_name(err), err == ESP_OK ? esp_err_to_name(cmd->error) : "not completed",
                 (long long)((esp_timer_get_time() - started) / 1000),
                 gpio_get_level(BOARD_SD_CMD), gpio_get_level(BOARD_SD_D0));
        if (response_valid) {
            ESP_LOGI(TAG, "CMD%d response=0x%08lx", (int)cmd->opcode, (unsigned long)cmd->response[0]);
        }
    }
    // Keep the transport API contract; sdmmc_send_cmd checks cmd->error itself.
    return err;
}

static esp_err_t prepare_pins(void)
{
    // Release CMD/DAT0; never drive against the card. Fixed 3.3 V supply:
    // this is a bus settling delay, NOT a software power cycle.
    gpio_config_t inputs = {0};
    inputs.pin_bit_mask = (1ULL << BOARD_SD_CMD) | (1ULL << BOARD_SD_D0);
    inputs.mode = GPIO_MODE_INPUT;
    inputs.pull_up_en = GPIO_PULLUP_ENABLE;
    esp_err_t err = gpio_config(&inputs);
    if (err != ESP_OK) { return err; }
    err = gpio_set_level(BOARD_SD_CLK, 0);
    if (err != ESP_OK) { return err; }
    gpio_config_t clock = {0};
    clock.pin_bit_mask = 1ULL << BOARD_SD_CLK;
    clock.mode = GPIO_MODE_OUTPUT;
    err = gpio_config(&clock);
    if (err != ESP_OK) { return err; }
    vTaskDelay(pdMS_TO_TICKS(100));
#if CONFIG_CAMERA_SD_TEST_ONLY
    // No SD commands, no data-line outputs. Compare input readings with CLK
    // held low/high/low to expose unexpected coupling or an input-path issue.
    gpio_dump_io_configuration(stdout, inputs.pin_bit_mask | clock.pin_bit_mask);
    err = sample_idle_bus(0);
    if (err == ESP_OK) { err = sample_idle_bus(1); }
    if (err == ESP_OK) { err = sample_idle_bus(0); }
    if (err != ESP_OK) { return err; }
#endif
    int cmd = gpio_get_level(BOARD_SD_CMD), d0 = gpio_get_level(BOARD_SD_D0);
    ESP_LOGI(TAG, "Released bus: CMD=%d DAT0=%d (normally both 1; not card detection)", cmd, d0);
    if (!cmd || !d0) {
        ESP_LOGW(TAG, "Bus held low: check card supply, socket, shorts and external pullups");
    }
    return ESP_OK;
}

// This board has one SDMMC user. Caller holds the application storage mutex.
static esp_err_t mount_once(int frequency, bool *retryable)
{
    bool host_ready = false, vfs_ready = false, disk_ready = false;
    BYTE drive = FF_DRV_NOT_USED;
    char volume[3] = {0};
    const char *stage = "GPIO preparation";
    *retryable = false;
    s_clock_known = false;
    esp_err_t err = prepare_pins();
    if (err != ESP_OK) { goto fail; }

    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    // Preserve DEINIT_ARG and its matching deinit_p(slot) callback.
    host.flags &= ~(SDMMC_HOST_FLAG_8BIT | SDMMC_HOST_FLAG_4BIT | SDMMC_HOST_FLAG_DDR);
    host.max_freq_khz = frequency;
    host.set_card_clk = set_clock;
    host.set_cclk_always_on = probe_clock;
    host.do_transaction = transaction;
    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.width = 1;
    slot.clk = BOARD_SD_CLK; slot.cmd = BOARD_SD_CMD; slot.d0 = BOARD_SD_D0;
    slot.d1 = slot.d2 = slot.d3 = GPIO_NUM_NC;
    slot.d4 = slot.d5 = slot.d6 = slot.d7 = GPIO_NUM_NC;
    slot.gpio_cd = slot.gpio_wp = GPIO_NUM_NC;
    slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
    ESP_LOGI(TAG, "SD diagnostic v4: slot=%d CMD=%d CLK=%d DAT0=%d, max=%d kHz",
             host.slot, slot.cmd, slot.clk, slot.d0, frequency);

    stage = "host initialization";
    err = sdmmc_host_init();
    if (err != ESP_OK) { goto fail; }
    host_ready = true;
    stage = "slot / initial 400 kHz clock";
    err = sdmmc_host_init_slot(host.slot, &slot);
    if (err != ESP_OK) { goto fail; }
    s_probing = true;
    stage = "initial continuous clock";
    err = probe_clock(host.slot, true);
    if (err != ESP_OK) { goto fail; }
    // 10 ms at 400 kHz supplies far more than the required 74 idle clocks.
    vTaskDelay(pdMS_TO_TICKS(10));
    stage = "card identification (before filesystem)";
    err = sdmmc_card_init(&host, &s_card);
    s_probing = false;
    if (err != ESP_OK) { goto fail; }
    err = probe_clock(host.slot, false);
    if (err != ESP_OK) { goto fail; }
    sdmmc_card_print_info(stdout, &s_card);

    stage = "FAT drive allocation";
    err = ff_diskio_get_drive(&drive);
    if (err != ESP_OK) { goto fail; }
    ff_diskio_register_sdmmc(drive, &s_card);
    ff_sdmmc_set_disk_status_check(drive, false);
    disk_ready = true;
    volume[0] = '0' + drive; volume[1] = ':';
    FATFS *fs = NULL;
    esp_vfs_fat_conf_t config = {0};
    config.base_path = "/sdcard";
    config.fat_drive = volume;
    config.max_files = 3;
    stage = "VFS registration";
    err = esp_vfs_fat_register_cfg(&config, &fs);
    if (err != ESP_OK) { goto fail; }
    vfs_ready = true;
    stage = "FAT filesystem mount";
    FRESULT result = f_mount(fs, volume, 1);
    if (result != FR_OK) {
        ESP_LOGE(TAG, "f_mount FRESULT=%d%s", result,
                 result == FR_NO_FILESYSTEM ? "; use FAT32 (exFAT/NTFS unsupported); no formatting performed" : "");
        *retryable = result == FR_DISK_ERR || result == FR_NOT_READY;
        err = ESP_FAIL;
        goto fail;
    }
    stage = "root directory read";
    DIR *root = opendir("/sdcard");
    if (!root) {
        ESP_LOGE(TAG, "opendir /sdcard errno=%d (%s)", errno, strerror(errno));
        err = ESP_FAIL;
        goto fail;
    }
    errno = 0;
    (void)readdir(root); // Empty root is valid; an I/O error is not.
    int read_error = errno;
    int close_error = closedir(root);
    if (read_error || close_error != 0) {
        ESP_LOGE(TAG, "Root read/close failed: errno=%d", read_error ? read_error : errno);
        err = ESP_FAIL;
        goto fail;
    }
    int store_error = photo_store_init(&s_store, "/sdcard/DCIM");
    if (store_error) { err = ESP_FAIL; goto fail; }
    s_mounted = true;
    ESP_LOGI(TAG, "SD ready: card identified, FAT mounted, root readable; max=%d kHz", frequency);
    return ESP_OK;

fail:
    s_probing = false;
    ESP_LOGE(TAG, "SD failed at [%s]: %s (0x%x)", stage, esp_err_to_name(err), (unsigned)err);
    if (vfs_ready) {
        f_mount(NULL, volume, 0);
        esp_vfs_fat_unregister_path("/sdcard");
    }
    if (disk_ready) { ff_diskio_unregister(drive); }
    if (host_ready) {
        // Reset the whole host, including a partially initialized controller.
        esp_err_t cleanup = sdmmc_host_deinit();
        if (cleanup != ESP_OK) {
            ESP_LOGE(TAG, "Host cleanup failed: %s; power cycle before retry", esp_err_to_name(cleanup));
            *retryable = false;
            return cleanup;
        }
    }
    *retryable |= err == ESP_ERR_TIMEOUT || err == ESP_ERR_INVALID_CRC || err == ESP_ERR_INVALID_RESPONSE;
    return err;
}

esp_err_t sd_card_mount(void)
{
    if (s_mounted) { return ESP_OK; }
    // Start at the configured rate and step down only after a transport-level
    // failure. Each retry uses a completely fresh host; the card supply is fixed.
    static const uint32_t fallback_rates[] = {4000, 400};
    uint32_t previous = CONFIG_CAMERA_SD_CLOCK_KHZ;
    bool retryable = false;
    esp_err_t err = mount_once(previous, &retryable);
    for (unsigned i = 0; err != ESP_OK && retryable &&
         i < sizeof(fallback_rates) / sizeof(fallback_rates[0]); ++i) {
        uint32_t frequency = fallback_rates[i];
        if (frequency >= previous) { continue; }
        ESP_LOGW(TAG, "SD mount at %lu kHz failed; retrying at %lu kHz",
                 (unsigned long)previous, (unsigned long)frequency);
        vTaskDelay(pdMS_TO_TICKS(200));
        retryable = false;
        err = mount_once(frequency, &retryable);
        previous = frequency;
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "SD unavailable; retry with K2/K4. Identification timeouts cannot be fixed by formatting");
    }
    return err;
}

int sd_card_save(const unsigned char *jpeg, size_t size, photo_saved_t *saved)
{
    return s_mounted ? photo_store_save(&s_store, jpeg, size, saved) : ENODEV;
}

int sd_card_save_oriented(const unsigned char *jpeg,size_t size,unsigned turns,photo_saved_t *saved)
{ return s_mounted ? photo_store_save_oriented(&s_store,jpeg,size,turns,saved) : ENODEV; }

int sd_card_save_thumbnail(const char *photo_path,const unsigned char *jpeg,size_t size)
{ return s_mounted ? photo_store_save_thumbnail(photo_path,jpeg,size) : ENODEV; }
