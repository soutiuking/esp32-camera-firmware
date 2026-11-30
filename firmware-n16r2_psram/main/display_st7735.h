#pragma once
#include "esp_lcd_panel_io.h"
#include "esp_err.h"

esp_err_t display_st7735_init(esp_lcd_panel_io_handle_t io);
esp_err_t display_st7735_draw(esp_lcd_panel_io_handle_t io,int x,int y,int width,int height,const void *pixels);
