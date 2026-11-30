#include "display_st7735.h"
#include "board.h"
#include "sdkconfig.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_check.h"

static const char *TAG="lcd_st7735";

esp_err_t display_st7735_init(esp_lcd_panel_io_handle_t io)
{
    ESP_RETURN_ON_ERROR(gpio_set_direction(BOARD_LCD_RESET,GPIO_MODE_OUTPUT),TAG,"reset GPIO");
    // A real hardware reset makes a second software reset unnecessary.
    gpio_set_level(BOARD_LCD_RESET,0);vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(BOARD_LCD_RESET,1);vTaskDelay(pdMS_TO_TICKS(120));
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(io,0x11,NULL,0),TAG,"sleep out");
    vTaskDelay(pdMS_TO_TICKS(120));
    // Common ST7735R/S 128x160 panel timings; module variants can differ.
    static const struct { uint8_t command,length,data[16]; } sequence[]={
        {0xb1,3,{0x01,0x2c,0x2d}}, {0xb2,3,{0x01,0x2c,0x2d}},
        {0xb3,6,{0x01,0x2c,0x2d,0x01,0x2c,0x2d}}, {0xb4,1,{0x07}},
        {0xc0,3,{0xa2,0x02,0x84}}, {0xc1,1,{0xc5}}, {0xc2,2,{0x0a,0x00}},
        {0xc3,2,{0x8a,0x2a}}, {0xc4,2,{0x8a,0xee}}, {0xc5,1,{0x0e}},
        {0x3a,1,{0x05}}, // ST7735 RGB565 is 0x05, unlike the ST7789 setup.
        {0xe0,16,{0x02,0x1c,0x07,0x12,0x37,0x32,0x29,0x2d,0x29,0x25,0x2b,0x39,0x00,0x01,0x03,0x10}},
        {0xe1,16,{0x03,0x1d,0x07,0x06,0x2e,0x2c,0x29,0x2d,0x2e,0x2e,0x37,0x3f,0x00,0x00,0x02,0x10}},
    };
    for (unsigned i=0;i<sizeof(sequence)/sizeof(sequence[0]);++i) {
        ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(io,sequence[i].command,sequence[i].data,sequence[i].length),TAG,"init command");
    }
    uint8_t madctl=0x20; // MV: logical landscape 160x128.
#if CONFIG_CAMERA_LCD_MIRROR_X
    madctl|=0x40;
#endif
#if CONFIG_CAMERA_LCD_MIRROR_Y
    madctl|=0x80;
#endif
#if CONFIG_CAMERA_LCD_BGR
    madctl|=0x08;
#endif
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(io,0x36,&madctl,1),TAG,"orientation");
#if CONFIG_CAMERA_LCD_INVERT
    const int inversion=0x21;
#else
    const int inversion=0x20;
#endif
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(io,inversion,NULL,0),TAG,"inversion");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(io,0x13,NULL,0),TAG,"normal mode");
    // Keep display off until display.c has cleared all visible RAM.
    return ESP_OK;
}

esp_err_t display_st7735_draw(esp_lcd_panel_io_handle_t io,int x,int y,int w,int h,const void *pixels)
{
    if (!io || !pixels || x<0 || y<0 || w<=0 || h<=0 || x+w>160 || y+h>128 || w*h*2>4096) {
        return ESP_ERR_INVALID_ARG;
    }
    x+=CONFIG_CAMERA_LCD_X_GAP;y+=CONFIG_CAMERA_LCD_Y_GAP;
    uint8_t columns[4],rows[4];
    columns[0]=x>>8;columns[1]=x;columns[2]=(x+w-1)>>8;columns[3]=x+w-1;
    rows[0]=y>>8;rows[1]=y;rows[2]=(y+h-1)>>8;rows[3]=y+h-1;
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(io,0x2a,columns,4),TAG,"columns");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(io,0x2b,rows,4),TAG,"rows");
    return esp_lcd_panel_io_tx_color(io,0x2c,pixels,(size_t)w*h*2);
}
