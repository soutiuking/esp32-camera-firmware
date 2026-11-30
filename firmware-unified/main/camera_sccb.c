#include "camera_sccb.h"
#include <stdio.h>
#include "board.h"
#include "sdkconfig.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_log.h"

#if !CONFIG_SCCB_HARDWARE_I2C_DRIVER_NEW
#error "External 2.8 V SCCB bus requires the new I2C driver"
#endif

static const char *TAG = "camera_sccb";
static i2c_master_bus_handle_t s_bus;

int camera_sccb_port(void)
{
#if CONFIG_SCCB_HARDWARE_I2C_PORT1
    return 1;
#else
    return 0;
#endif
}

esp_err_t camera_sccb_prepare(void)
{
    if (s_bus) { return ESP_OK; }
    // R11/R12 already pull GPIO4/5 to camera DOVDD (2.8 V). No internal
    // pullups to the ESP32's 3.3 V rail, including before the first probe.
    gpio_config_t pins = {0};
    pins.pin_bit_mask = (1ULL << BOARD_CAM_SDA) | (1ULL << BOARD_CAM_SCL);
    pins.mode = GPIO_MODE_INPUT;
    esp_err_t err = gpio_config(&pins);
    if (err != ESP_OK) { return err; }

    i2c_master_bus_config_t config = {0};
    config.i2c_port = camera_sccb_port();
    config.sda_io_num = BOARD_CAM_SDA;
    config.scl_io_num = BOARD_CAM_SCL;
    config.clk_source = I2C_CLK_SRC_DEFAULT;
    config.glitch_ignore_cnt = 7;
    config.flags.enable_internal_pullup = false;
    i2c_master_bus_handle_t bus = NULL;
    err = i2c_new_master_bus(&config, &bus);
    if (err != ESP_OK) {
        // Failed bus creation can reset pads to default pullups in IDF.
        esp_err_t sda = gpio_pullup_dis(BOARD_CAM_SDA);
        esp_err_t scl = gpio_pullup_dis(BOARD_CAM_SCL);
        if (sda != ESP_OK || scl != ESP_OK) {
            ESP_LOGE(TAG, "SCCB pullup cleanup: SDA=%s SCL=%s", esp_err_to_name(sda), esp_err_to_name(scl));
        }
        return err;
    }
    // esp32-camera uses this existing bus and removes its devices on deinit,
    // while the application keeps the bus for the entire program lifetime.
    s_bus = bus;
    ESP_LOGI(TAG, "SCCB GPIO%d/%d: internal 3.3V pullups OFF; external R11/R12 to 2.8V",
             BOARD_CAM_SDA, BOARD_CAM_SCL);
    gpio_dump_io_configuration(stdout, pins.pin_bit_mask);
    return ESP_OK;
}
