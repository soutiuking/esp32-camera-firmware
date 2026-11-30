#pragma once

#include <stdbool.h>
#include "esp_err.h"

// Final Board1 / P1 schematic revision, 2026-11-29. These are GPIO numbers.
enum {
    BOARD_CAM_SDA = 4, BOARD_CAM_SCL = 5,
    BOARD_CAM_VSYNC = 6, BOARD_CAM_HREF = 7,
    BOARD_CAM_XCLK = 15, BOARD_CAM_PCLK = 13,
    BOARD_CAM_D0 = 11, BOARD_CAM_D1 = 9, BOARD_CAM_D2 = 8,
    BOARD_CAM_D3 = 10, BOARD_CAM_D4 = 12, BOARD_CAM_D5 = 18,
    BOARD_CAM_D6 = 17, BOARD_CAM_D7 = 16,
    BOARD_LCD_SCLK = 19, BOARD_LCD_MOSI = 45, BOARD_LCD_RESET = -1,
    BOARD_LCD_DC = 1, BOARD_LCD_CS = 3, BOARD_LCD_BACKLIGHT = -1,
    BOARD_SD_CMD = 38, BOARD_SD_CLK = 39, BOARD_SD_D0 = 40,
    BOARD_KEY1 = 14, BOARD_KEY2 = 21, BOARD_KEY3 = 47, BOARD_KEY4 = 48,
    BOARD_KEY_PHOTO = BOARD_KEY4,
    BOARD_LED_READY = 42, BOARD_LED_WRITE = 41,
    BOARD_LCD_WIDTH = 320, BOARD_LCD_HEIGHT = 240,
};

esp_err_t board_init(void);
void board_led_ready(bool on);
void board_led_write(bool on);
void board_led_levels(int led1_percent, int led2_percent);
const char *board_profile_name(void);
