#include "display.h"
#include "board.h"
#include "sdkconfig.h"
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "display_st7735.h"
#include "display_scale.h"

static const char *TAG = "display";
#if !CONFIG_CAMERA_LCD_ST7735
static esp_lcd_panel_handle_t s_panel;
#endif
static esp_lcd_panel_io_handle_t s_io;
static SemaphoreHandle_t s_done;
static SemaphoreHandle_t s_screen_lock;
static uint8_t *s_row;
#if CONFIG_CAMERA_LCD_ST7735
#define SCREEN_WIDTH 160
#define SCREEN_HEIGHT 128
#else
#define SCREEN_WIDTH BOARD_LCD_WIDTH
#define SCREEN_HEIGHT BOARD_LCD_HEIGHT
#endif
static uint8_t *s_screen;

static void mirror_draw(int x,int y,int width,int height,const void *pixels)
{
    if (!s_screen || !s_screen_lock || !pixels || x<0 || y<0 ||
        width<=0 || height<=0 || x+width>SCREEN_WIDTH || y+height>SCREEN_HEIGHT) { return; }
    const uint8_t *source=pixels;
    xSemaphoreTake(s_screen_lock,portMAX_DELAY);
    for (int row=0;row<height;++row) {
        memcpy(s_screen+((size_t)(y+row)*SCREEN_WIDTH+x)*2,
               source+(size_t)row*width*2,(size_t)width*2);
    }
    xSemaphoreGive(s_screen_lock);
}

esp_err_t display_snapshot_copy(void *pixels,size_t capacity,size_t *bytes,int *width,int *height)
{
    if (!pixels || !bytes || !width || !height) { return ESP_ERR_INVALID_ARG; }
    const size_t size=(size_t)SCREEN_WIDTH*SCREEN_HEIGHT*2;
    if (capacity<size) { return ESP_ERR_INVALID_SIZE; }
    if (!s_screen || !s_screen_lock) { return ESP_ERR_NO_MEM; }
    xSemaphoreTake(s_screen_lock,portMAX_DELAY);
    memcpy(pixels,s_screen,size);
    xSemaphoreGive(s_screen_lock);
    *bytes=size;*width=SCREEN_WIDTH;*height=SCREEN_HEIGHT;
    return ESP_OK;
}
#if CONFIG_CAMERA_LCD_ST7735
static uint8_t *s_scaled;
static bool s_small_ready;

static esp_err_t small_draw(int x,int y,int w,int h,const void *pixels)
{
    ESP_RETURN_ON_ERROR(display_st7735_draw(s_io,x,y,w,h,pixels),TAG,"ST7735 pixels");
    xSemaphoreTake(s_done,portMAX_DELAY);
    mirror_draw(x,y,w,h,pixels);
    return ESP_OK;
}
#endif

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
    if (!pixels || x < 0 || y < 0 || width <= 0 || height <= 0 ||
        x + width > BOARD_LCD_WIDTH || y + height > BOARD_LCD_HEIGHT ||
        (size_t)width * height * 2 > 4096) {
        return ESP_ERR_INVALID_ARG;
    }
#if CONFIG_CAMERA_LCD_ST7735
    if (!s_small_ready) { return ESP_ERR_INVALID_STATE; }
    display_scaled_region_t region;
    if (!display_scale_region(x,y,width,height,&region)) { return ESP_OK; }
    display_scale_pack(pixels,width,&region,s_scaled);
    return small_draw(region.x,region.y,region.width,region.height,s_scaled);
#else
    if (!s_panel) { return ESP_ERR_INVALID_STATE; }
    esp_err_t err = esp_lcd_panel_draw_bitmap(s_panel, x, y, x + width, y + height, pixels);
    if (err != ESP_OK) {
        return err;
    }
    // Never reuse a JPEG tile while the SPI DMA still reads it. The panel IO
    // driver owns its transaction completion; a timeout must not free the tile.
    xSemaphoreTake(s_done, portMAX_DELAY);
    mirror_draw(x,y,width,height,pixels);
    return ESP_OK;
#endif
}

esp_err_t display_init(void)
{
    ESP_RETURN_ON_ERROR(display_backlight(false),TAG,"Backlight off");
    s_done = xSemaphoreCreateBinary();
    s_screen_lock=xSemaphoreCreateMutex();
    s_screen=heap_caps_malloc(SCREEN_WIDTH*SCREEN_HEIGHT*2,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    s_row = heap_caps_malloc(BOARD_LCD_WIDTH * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    ESP_RETURN_ON_FALSE(s_done && s_screen_lock && s_row, ESP_ERR_NO_MEM, TAG, "LCD buffers");
    if (s_screen) { memset(s_screen,0,SCREEN_WIDTH*SCREEN_HEIGHT*2); }
    else { ESP_LOGW(TAG,"LCD mirror unavailable; Wi-Fi screen sharing disabled"); }
#if CONFIG_CAMERA_LCD_ST7735
    s_scaled=heap_caps_malloc(4096,MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA);
    ESP_RETURN_ON_FALSE(s_scaled,ESP_ERR_NO_MEM,TAG,"ST7735 scale buffer");
#endif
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
#if CONFIG_CAMERA_LCD_ST7735
    ESP_RETURN_ON_ERROR(display_st7735_init(s_io),TAG,"ST7735 init");
    s_small_ready=true;
    memset(s_row,0,320);
    for (int y=0;y<128;++y) { ESP_RETURN_ON_ERROR(small_draw(0,y,160,1,s_row),TAG,"ST7735 clear"); }
#else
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
    // Clear while hidden so stale power-up RAM is never intentionally shown.
    memset(s_row,0,BOARD_LCD_WIDTH*2);
    for (int y=0;y<BOARD_LCD_HEIGHT;++y) {
        ESP_RETURN_ON_ERROR(display_draw(0,y,BOARD_LCD_WIDTH,1,s_row),TAG,"LCD clear");
    }
    ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(s_panel, true), TAG, "LCD display on");
#endif
#if CONFIG_CAMERA_LCD_ST7735
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(s_io,0x29,NULL,0),TAG,"ST7735 display on");
#endif
#if CONFIG_CAMERA_LCD_TEST_ONLY
    ESP_RETURN_ON_ERROR(display_color_bars(), TAG, "LCD test pattern");
    ESP_RETURN_ON_ERROR(display_backlight(true),TAG,"Backlight on");
#endif
#if CONFIG_CAMERA_LCD_ST7735
    ESP_LOGI(TAG,"ST7735 160x128; 320x240 content -> 160x120, y=4; SPI %d MHz, gap=%d,%d",CONFIG_CAMERA_LCD_CLOCK_MHZ,CONFIG_CAMERA_LCD_X_GAP,CONFIG_CAMERA_LCD_Y_GAP);
#else
    ESP_LOGI(TAG, "ST7789 320x240 landscape, SPI %d MHz", CONFIG_CAMERA_LCD_CLOCK_MHZ);
#endif
    return ESP_OK;
}

esp_err_t display_backlight(bool enabled)
{
    if (BOARD_LCD_BACKLIGHT < 0) {
        (void)enabled;
        return ESP_OK;
    }
#if CONFIG_CAMERA_BACKLIGHT_ACTIVE_LOW
    const int on=0;
#else
    const int on=1;
#endif
    ESP_RETURN_ON_ERROR(gpio_set_level(BOARD_LCD_BACKLIGHT,enabled?on:!on),TAG,"Backlight level");
    return gpio_set_direction(BOARD_LCD_BACKLIGHT,GPIO_MODE_OUTPUT);
}

esp_err_t display_draw_native(int x,int y,int width,int height,const void *pixels)
{
#if CONFIG_CAMERA_LCD_ST7735
    if (!s_small_ready) { return ESP_ERR_INVALID_STATE; }
    return small_draw(x,y,width,height,pixels);
#else
    return display_draw(x,y,width,height,pixels);
#endif
}

esp_err_t display_color_bars(void)
{
    // Left to right: red, green, blue, white, black. Check RGB/BGR on hardware.
    static const uint16_t colors[] = {0xf800, 0x07e0, 0x001f, 0xffff, 0x0000};
#if CONFIG_CAMERA_LCD_ST7735 && CONFIG_CAMERA_LCD_TEST_ONLY
    // Native pixels: five bars, white outline, yellow upper-left marker.
    for (int y=0;y<128;++y) {
        for (int x=0;x<160;++x) {
            uint16_t c=colors[x/32];
            if (!x || x==159 || !y || y==127) { c=0xffff; }
            if (x>=3 && x<11 && y>=3 && y<11) { c=0xffe0; }
            s_row[x*2]=c>>8;s_row[x*2+1]=c;
        }
        ESP_RETURN_ON_ERROR(small_draw(0,y,160,1,s_row),TAG,"Native ST7735 bars");
    }
    return ESP_OK;
#else
    for (int x = 0; x < BOARD_LCD_WIDTH; ++x) {
        uint16_t c = colors[x / 64];
        s_row[2 * x] = c >> 8;
        s_row[2 * x + 1] = c & 0xff;
    }
    for (int y = 0; y < BOARD_LCD_HEIGHT; ++y) {
        ESP_RETURN_ON_ERROR(display_draw(0, y, BOARD_LCD_WIDTH, 1, s_row), TAG, "Color bars");
    }
    return ESP_OK;
#endif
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
