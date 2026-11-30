#include "display.h"
#include "board.h"
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"

static const char *TAG = "display";
static esp_lcd_panel_handle_t s_panel;
static esp_lcd_panel_io_handle_t s_io;
static SemaphoreHandle_t s_done;
static uint8_t *s_row;

static bool color_done(esp_lcd_panel_io_handle_t io,
                       esp_lcd_panel_io_event_data_t *event, void *ctx)
{
    (void)io;
    (void)event;
    BaseType_t wake = pdFALSE;
    xSemaphoreGiveFromISR((SemaphoreHandle_t)ctx, &wake);
    return wake == pdTRUE;
}

esp_err_t display_draw(int x, int y, int width, int height, const void *pixels)
{
    if (!s_panel || !pixels || x < 0 || y < 0 || width <= 0 || height <= 0 ||
        x + width > BOARD_LCD_WIDTH || y + height > BOARD_LCD_HEIGHT ||
        (size_t)width * height * 2 > 4096) {
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t err = esp_lcd_panel_draw_bitmap(s_panel, x, y, x + width, y + height, pixels);
    if (err != ESP_OK) {
        return err;
    }
    // Never reuse a JPEG tile while the SPI DMA still reads it. The panel IO
    // driver owns its transaction completion; a timeout must not free the tile.
    xSemaphoreTake(s_done, portMAX_DELAY);
    return ESP_OK;
}

esp_err_t display_init(void)
{
    s_done = xSemaphoreCreateBinary();
    s_row = heap_caps_malloc(BOARD_LCD_WIDTH * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    ESP_RETURN_ON_FALSE(s_done && s_row, ESP_ERR_NO_MEM, TAG, "LCD buffers");
#if CONFIG_CAMERA_BACKLIGHT_ACTIVE_LOW
    const int backlight_on = 0;
#else
    const int backlight_on = 1;
#endif
    gpio_set_level(BOARD_LCD_BACKLIGHT, !backlight_on);
    ESP_RETURN_ON_ERROR(gpio_set_direction(BOARD_LCD_BACKLIGHT, GPIO_MODE_OUTPUT), TAG, "Backlight GPIO");
    const spi_bus_config_t bus = {
        .sclk_io_num = BOARD_LCD_SCLK, .mosi_io_num = BOARD_LCD_MOSI,
        .miso_io_num = -1, .quadwp_io_num = -1, .quadhd_io_num = -1,
        .max_transfer_sz = 4096,
    };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO), TAG, "LCD SPI bus");
    const esp_lcd_panel_io_spi_config_t io = {
        .cs_gpio_num = BOARD_LCD_CS, .dc_gpio_num = BOARD_LCD_DC,
        .spi_mode = 0, .pclk_hz = CONFIG_CAMERA_LCD_CLOCK_MHZ * 1000000,
        .trans_queue_depth = 1, .lcd_cmd_bits = 8, .lcd_param_bits = 8,
        .on_color_trans_done = color_done, .user_ctx = s_done,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi(SPI2_HOST, &io, &s_io), TAG, "LCD IO");
    const esp_lcd_panel_dev_config_t panel = {
        .reset_gpio_num = BOARD_LCD_RESET,
#if CONFIG_CAMERA_LCD_BGR
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_BGR,
#else
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
#endif
        .data_endian = LCD_RGB_DATA_ENDIAN_BIG,
        .bits_per_pixel = 16,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_st7789(s_io, &panel, &s_panel), TAG, "ST7789");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(s_panel), TAG, "LCD reset");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(s_panel), TAG, "LCD init");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_swap_xy(s_panel, true), TAG, "LCD landscape");
    bool mirror_x = false, mirror_y = false, invert = false;
#if CONFIG_CAMERA_LCD_MIRROR_X
    mirror_x = true;
#endif
#if CONFIG_CAMERA_LCD_MIRROR_Y
    mirror_y = true;
#endif
#if CONFIG_CAMERA_LCD_INVERT
    invert = true;
#endif
    ESP_RETURN_ON_ERROR(esp_lcd_panel_mirror(s_panel, mirror_x, mirror_y), TAG, "LCD mirror");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_set_gap(s_panel, CONFIG_CAMERA_LCD_X_GAP,
                                           CONFIG_CAMERA_LCD_Y_GAP), TAG, "LCD offset");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_invert_color(s_panel, invert), TAG, "LCD inversion");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(s_panel, true), TAG, "LCD display on");
    ESP_RETURN_ON_ERROR(display_color_bars(), TAG, "LCD test pattern");
    gpio_set_level(BOARD_LCD_BACKLIGHT, backlight_on);
    ESP_LOGI(TAG, "ST7789 320x240 landscape, SPI %d MHz", CONFIG_CAMERA_LCD_CLOCK_MHZ);
    return ESP_OK;
}

esp_err_t display_color_bars(void)
{
    // Left to right: red, green, blue, white, black. Check RGB/BGR on hardware.
    static const uint16_t colors[] = {0xf800, 0x07e0, 0x001f, 0xffff, 0x0000};
    for (int x = 0; x < BOARD_LCD_WIDTH; ++x) {
        uint16_t c = colors[x / 64];
        s_row[2 * x] = c >> 8;
        s_row[2 * x + 1] = c & 0xff;
    }
    for (int y = 0; y < BOARD_LCD_HEIGHT; ++y) {
        ESP_RETURN_ON_ERROR(display_draw(0, y, BOARD_LCD_WIDTH, 1, s_row), TAG, "Color bars");
    }
    return ESP_OK;
}

esp_err_t display_status(uint16_t color)
{
    for (int x = 0; x < BOARD_LCD_WIDTH; ++x) {
        s_row[2 * x] = color >> 8;
        s_row[2 * x + 1] = color & 0xff;
    }
    for (int y = 0; y < 6; ++y) {
        ESP_RETURN_ON_ERROR(display_draw(0, y, BOARD_LCD_WIDTH, 1, s_row), TAG, "Status");
    }
    return ESP_OK;
}
