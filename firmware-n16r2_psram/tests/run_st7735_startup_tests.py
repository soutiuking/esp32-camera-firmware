"""Run real ST7735 initialization against GPIO/time/SPI command recorders."""
from pathlib import Path
import shutil
import subprocess
import tempfile

project=Path(__file__).resolve().parents[1]
lcc=Path('E:/matlab-tools/sys/lcc64/lcc64')
with tempfile.TemporaryDirectory(prefix='s3-startup-') as directory:
    work=Path(directory)
    shutil.copy2(project/'main/display_st7735.c',work/'display_st7735.c')
    shutil.copy2(project/'main/display_st7735.h',work/'display_st7735.h')
    headers={
        'esp_err.h':'#pragma once\n#include <stddef.h>\n#include <stdint.h>\ntypedef int esp_err_t;\n#define ESP_OK 0\n#define ESP_ERR_INVALID_ARG 2\n',
        'esp_lcd_panel_io.h':'#pragma once\n#include "esp_err.h"\ntypedef void *esp_lcd_panel_io_handle_t;\nint esp_lcd_panel_io_tx_param(void *,int,const void *,size_t);\nint esp_lcd_panel_io_tx_color(void *,int,const void *,size_t);\n',
        'board.h':'#define BOARD_LCD_RESET 36\n',
        'sdkconfig.h':'#define CONFIG_CAMERA_LCD_MIRROR_X 1\n#define CONFIG_CAMERA_LCD_BGR 1\n#define CONFIG_CAMERA_LCD_X_GAP 1\n#define CONFIG_CAMERA_LCD_Y_GAP 2\n',
        'driver/gpio.h':'#define GPIO_MODE_OUTPUT 1\nint gpio_set_direction(int,int);\nint gpio_set_level(int,int);\n',
        'freertos/FreeRTOS.h':'#define pdMS_TO_TICKS(ms) (ms)\n',
        'freertos/task.h':'void vTaskDelay(unsigned);\n',
        'esp_check.h':'#define ESP_RETURN_ON_ERROR(expr,tag,message) do {int error=(expr);if(error)return error;}while(0)\n',
    }
    for name,text in headers.items():
        path=work/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(text)
    (work/'test.c').write_text(r'''
#include <assert.h>
#include <stdio.h>
#include "display_st7735.c"
static unsigned clock_ms,reset_low_at,reset_high_at,sleep_at,commands;
static int sleeping_out,fail_command;
int gpio_set_direction(int pin,int mode) { assert(pin==36 && mode==1);return 0; }
int gpio_set_level(int pin,int value) {
    assert(pin==36);if(value)reset_high_at=clock_ms;else reset_low_at=clock_ms;return 0;
}
void vTaskDelay(unsigned ms) { clock_ms+=ms; }
int esp_lcd_panel_io_tx_param(void *io,int cmd,const void *data,size_t length) {
    assert(io);++commands;
    if(cmd==fail_command)return 7;
    assert(cmd!=0x01 && cmd!=0x29); /* no redundant SWRESET or visible uninitialized RAM */
    if(cmd==0x11) {
        assert(reset_high_at-reset_low_at>=10);
        assert(clock_ms-reset_high_at>=120);sleeping_out=1;sleep_at=clock_ms;
    } else if(sleeping_out)assert(clock_ms-sleep_at>=120);
    if(cmd==0x3a)assert(length==1 && *(const unsigned char *)data==5);
    return 0;
}
int esp_lcd_panel_io_tx_color(void *io,int cmd,const void *data,size_t length) {
    (void)io;(void)cmd;(void)data;(void)length;return 0;
}
int main(void) {
    assert(display_st7735_init((void *)1)==0);
    assert(clock_ms==260 && commands>=15);
    fail_command=0x11;assert(display_st7735_init((void *)1)==7);
    puts("PASS: hardware reset + wake timing preserved, 260ms explicit delays, hidden panel until clear, SPI errors propagated");
    return 0;
}
''')
    subprocess.run([str(lcc/'bin/lcc64.exe'),'-I'+str(lcc/'include64'),'-I'+str(work),'-Fotest.obj','test.c'],cwd=work,check=True)
    subprocess.run([str(lcc/'bin/lcclnk64.exe'),'-subsystem','console','-L'+str(lcc/'lib64'),'-o','test.exe','test.obj'],cwd=work,check=True)
    subprocess.run([str(work/'test.exe')],cwd=work,check=True)
