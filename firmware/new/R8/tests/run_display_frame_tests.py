"""Exercise real ST7789 display and UI code with a recorded panel/DMA stub."""
from pathlib import Path
import shutil
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
lcc = Path('E:/matlab-tools/sys/lcc64/lcc64')
with tempfile.TemporaryDirectory(prefix='s3-display-frame-') as directory:
    work = Path(directory)
    for name in ('display.c', 'display.h', 'display_scale.h', 'display_st7735.h',
                 'ui_display.c', 'ui_display.h', 'ui_model.c', 'ui_model.h',
                 'ui_pixels.c', 'ui_pixels.h', 'ui_render.c', 'ui_render.h',
                 'ui_render_small.c', 'ui_font_data.h'):
        shutil.copy2(root / 'main' / name, work / name)
    # LCC lacks designated initializers. Lower only local IDF config literals
    # in this temporary copy; the production frame/UI logic is compiled as-is.
    display = (work / 'display.c').read_text(encoding='utf-8')
    def lower_config(match):
        kind,name,body=match.groups()
        fields=re.findall(r'\.(\w+)\s*=\s*([^,]+)',body)
        return kind+' '+name+';\n'+''.join(name+'.'+key+'='+value.strip()+';\n' for key,value in fields)
    display=re.sub(r'const (spi_bus_config_t|esp_lcd_panel_io_spi_config_t) (\w+) = \{(.*?)\};',lower_config,display,flags=re.S)
    # Select the RGB branch in the third IDF config before lowering it.
    display=display.replace('''#if CONFIG_CAMERA_LCD_BGR
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_BGR,
#else
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
#endif''','        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,')
    display=re.sub(r'const (esp_lcd_panel_dev_config_t) (\w+) = \{(.*?)\};',lower_config,display,flags=re.S)
    (work / 'display.c').write_text(display,encoding='utf-8')
    headers = {
        'esp_err.h': '''#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_ERR_INVALID_ARG 1
#define ESP_ERR_INVALID_SIZE 2
#define ESP_ERR_INVALID_STATE 3
#define ESP_ERR_NO_MEM 4
#define ESP_FAIL 5
''',
        'board.h': '''#define BOARD_LCD_WIDTH 320
#define BOARD_LCD_HEIGHT 240
#define BOARD_LCD_SCLK 19
#define BOARD_LCD_MOSI 45
#define BOARD_LCD_CS 3
#define BOARD_LCD_DC 1
#define BOARD_LCD_RESET -1
#define BOARD_LCD_BACKLIGHT -1
''',
        'sdkconfig.h': '''#define CONFIG_CAMERA_LCD_ST7735 0
#define CONFIG_CAMERA_LCD_CLOCK_MHZ 40
#define CONFIG_CAMERA_LCD_ROTATE_180 1
#define CONFIG_CAMERA_LCD_MIRROR_X 1
#define CONFIG_CAMERA_LCD_X_GAP 0
#define CONFIG_CAMERA_LCD_Y_GAP 0
''',
        'freertos/FreeRTOS.h': '''#pragma once
#define portMAX_DELAY 0xffffffffU
#define pdFALSE 0
#define pdTRUE 1
#define pdPASS 1
typedef int BaseType_t;
''',
        'freertos/queue.h': '''#pragma once
#include <stddef.h>
typedef struct test_queue *QueueHandle_t;
QueueHandle_t xQueueCreate(unsigned,unsigned);
int xQueueSend(QueueHandle_t,const void *,unsigned);
int xQueueReceive(QueueHandle_t,void *,unsigned);
''',
        'freertos/task.h': 'int xTaskCreatePinnedToCore(void (*)(void *),const char *,unsigned,void *,unsigned,void *,int);\n',
        'esp_timer.h': '#include <stdint.h>\nint64_t esp_timer_get_time(void);\n',
        'freertos/semphr.h': '''#pragma once
typedef struct { int token,mutex; } *SemaphoreHandle_t;
SemaphoreHandle_t xSemaphoreCreateBinary(void);
SemaphoreHandle_t xSemaphoreCreateMutex(void);
int xSemaphoreTake(SemaphoreHandle_t,unsigned);
int xSemaphoreGive(SemaphoreHandle_t);
int xSemaphoreGiveFromISR(SemaphoreHandle_t,int *);
''',
        'driver/gpio.h': 'int gpio_set_level(int,int);\nint gpio_set_direction(int,int);\n#define GPIO_MODE_OUTPUT 1\n',
        'driver/spi_master.h': '''#pragma once
typedef struct { int sclk_io_num,mosi_io_num,miso_io_num,quadwp_io_num,quadhd_io_num,max_transfer_sz; } spi_bus_config_t;
#define SPI2_HOST 2
#define SPI_DMA_CH_AUTO 0
int spi_bus_initialize(int,const spi_bus_config_t *,int);
''',
        'esp_check.h': '''#define ESP_LOGI(...) ((void)0)
#define ESP_LOGW(...) ((void)0)
#define ESP_RETURN_ON_ERROR(expr,tag,msg) do { int e=(expr);if(e)return e; } while(0)
#define ESP_RETURN_ON_FALSE(expr,err,tag,msg) do { if(!(expr))return err; } while(0)
''',
        'esp_heap_caps.h': '''#include <stddef.h>
#define MALLOC_CAP_INTERNAL 1
#define MALLOC_CAP_DMA 2
#define MALLOC_CAP_8BIT 4
#define MALLOC_CAP_SPIRAM 8
void *heap_caps_malloc(size_t,unsigned);
''',
        'esp_lcd_panel_io.h': '''#pragma once
#include "esp_err.h"
typedef void *esp_lcd_panel_io_handle_t;
typedef struct { int unused; } esp_lcd_panel_io_event_data_t;
typedef struct {
 int cs_gpio_num,dc_gpio_num,spi_mode,pclk_hz,trans_queue_depth,lcd_cmd_bits,lcd_param_bits;
 bool (*on_color_trans_done)(esp_lcd_panel_io_handle_t,esp_lcd_panel_io_event_data_t *,void *);
 void *user_ctx;
} esp_lcd_panel_io_spi_config_t;
int esp_lcd_new_panel_io_spi(int,const esp_lcd_panel_io_spi_config_t *,void **);
''',
        'esp_lcd_panel_ops.h': '''#pragma once
typedef void *esp_lcd_panel_handle_t;
int esp_lcd_panel_draw_bitmap(void *,int,int,int,int,const void *);
int esp_lcd_panel_reset(void *);
int esp_lcd_panel_init(void *);
int esp_lcd_panel_swap_xy(void *,int);
int esp_lcd_panel_mirror(void *,int,int);
int esp_lcd_panel_set_gap(void *,int,int);
int esp_lcd_panel_invert_color(void *,int);
int esp_lcd_panel_disp_on_off(void *,int);
''',
        'esp_lcd_panel_vendor.h': '''#pragma once
typedef struct {int reset_gpio_num,rgb_ele_order,data_endian,bits_per_pixel;} esp_lcd_panel_dev_config_t;
#define LCD_RGB_ELEMENT_ORDER_RGB 0
#define LCD_RGB_ELEMENT_ORDER_BGR 1
#define LCD_RGB_DATA_ENDIAN_BIG 0
int esp_lcd_new_panel_st7789(void *,const esp_lcd_panel_dev_config_t *,void **);
''',
    }
    for name, content in headers.items():
        path = work / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content, encoding='utf-8')
    (work / 'test.c').write_text(r'''
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include "display.c"
#include "ui_display.h"
#include "ui_pixels.h"
#include "ui_render.h"
static unsigned calls,fail_at;
static uint8_t panel_pixels[320*240*2];
struct test_queue {unsigned count,capacity,size;uint8_t values[3][sizeof(frame_job_t)];};
static void pump(void);
QueueHandle_t xQueueCreate(unsigned n,unsigned size) {
    QueueHandle_t q=calloc(1,sizeof(*q));assert(n<=3 && size<=sizeof(frame_job_t));q->capacity=n;q->size=size;return q;
}
int xQueueSend(QueueHandle_t q,const void *value,unsigned ticks) {
    (void)ticks;assert(q->count<q->capacity);memcpy(q->values[q->count++],value,q->size);return 1;
}
int xQueueReceive(QueueHandle_t q,void *value,unsigned ticks) {
    if(!q->count && ticks)pump();
    if(!q->count)return 0;
    memcpy(value,q->values[0],q->size);--q->count;
    memmove(q->values[0],q->values[1],q->count*q->size);return 1;
}
static void pump(void) {frame_job_t job;assert(xQueueReceive(s_ready_frames,&job,0));process_frame(&job);}
int xTaskCreatePinnedToCore(void (*f)(void *),const char *name,unsigned stack,void *arg,unsigned priority,void *handle,int core) {
    (void)name;(void)stack;(void)arg;(void)priority;(void)handle;assert(f==lcd_worker && core==0);return 1;
}
int64_t esp_timer_get_time(void) {static int64_t ticks;return ticks+=1000;}
void *heap_caps_malloc(size_t size,unsigned caps) { (void)caps;return malloc(size); }
SemaphoreHandle_t xSemaphoreCreateBinary(void) { return calloc(1,sizeof(*s_done)); }
SemaphoreHandle_t xSemaphoreCreateMutex(void) { SemaphoreHandle_t s=xSemaphoreCreateBinary();s->mutex=1;return s; }
int xSemaphoreTake(SemaphoreHandle_t s,unsigned ticks) {
    (void)ticks;assert(s);if(!s->mutex){while(!s->token && s==s_present_done)pump();assert(s->token);s->token=0;}return 1;
}
int xSemaphoreGive(SemaphoreHandle_t s) { s->token=1;return 1; }
int xSemaphoreGiveFromISR(SemaphoreHandle_t s,int *wake) { *wake=0;return xSemaphoreGive(s); }
int gpio_set_level(int p,int v) { (void)p;(void)v;return 0; }
int gpio_set_direction(int p,int v) { (void)p;(void)v;return 0; }
int spi_bus_initialize(int p,const spi_bus_config_t *c,int d) { (void)p;(void)d;assert(c->max_transfer_sz>=10240);return 0; }
int esp_lcd_new_panel_io_spi(int p,const esp_lcd_panel_io_spi_config_t *c,void **io) { (void)p;assert(c->pclk_hz==40000000);*io=(void *)1;return 0; }
int esp_lcd_new_panel_st7789(void *io,const esp_lcd_panel_dev_config_t *c,void **panel) { (void)io;(void)c;*panel=(void *)1;return 0; }
int esp_lcd_panel_reset(void *p) { (void)p;return 0; }
int esp_lcd_panel_init(void *p) { (void)p;return 0; }
int esp_lcd_panel_swap_xy(void *p,int v) { (void)p;(void)v;return 0; }
int esp_lcd_panel_mirror(void *p,int a,int b) { (void)p;assert(a==0 && b==1);return 0; }
int esp_lcd_panel_set_gap(void *p,int a,int b) { (void)p;(void)a;(void)b;return 0; }
int esp_lcd_panel_invert_color(void *p,int v) { (void)p;(void)v;return 0; }
int esp_lcd_panel_disp_on_off(void *p,int v) { (void)p;(void)v;return 0; }
int esp_lcd_panel_draw_bitmap(void *p,int x,int y,int x1,int y1,const void *data) {
    assert(p && x>=0 && y>=0 && x1<=320 && y1<=240);
    if(++calls==fail_at)return ESP_FAIL;
    int w=x1-x,h=y1-y;
    assert(w*h*2<=10240);
    for(int row=0;row<h;++row)memcpy(panel_pixels+((y+row)*320+x)*2,(const uint8_t *)data+row*w*2,w*2);
    xSemaphoreGive(s_done);return 0;
}
static void video(unsigned color) {
    uint8_t stripe[320*4*2];
    for(unsigned i=0;i<sizeof(stripe);i+=2){stripe[i]=color>>8;stripe[i+1]=color;}
    for(int y=0;y<240;y+=4)assert(display_draw(0,y,320,4,stripe)==ESP_OK);
}
static unsigned footer_keys;
static void ignore_fill(void *ctx,int x,int y,int w,int h,uint16_t c) {
    (void)ctx;(void)x;(void)y;(void)w;(void)h;(void)c;
}
static void check_label(void *ctx,int x,int y,const char *text,uint16_t c) {
    (void)ctx;(void)c;
    if(y==223 && text[0]>='1' && text[0]<='4' && text[1]==' ') {
        unsigned key=text[0]-'0';assert(x==(4-key)*80+7);footer_keys|=1U<<key;
    }
}
int main(void) {
    assert(display_init()==ESP_OK);assert(ui_display_init()==ESP_OK);
    ui_model_t ui;ui_init(&ui,2);ui.camera=1;ui.sensor=3660;ui.grid=1;ui.card=1;
    ui_painter_t painter;painter.ctx=NULL;painter.fill=ignore_fill;painter.text=check_label;
    ui_render(&ui,&painter,0);assert(footer_keys==30); /* Four reversed labels, original key numbers. */
    uint8_t *snapshot=malloc(sizeof(panel_pixels));size_t bytes;int w,h;
    for(int frame=0;frame<4;++frame) {
        if(frame==1)ui.show_osd=0;
        if(frame==2){ui.grid=0;ui.show_osd=1;}
        if(frame==3){ui.page=UI_SETTINGS;ui.selected=7;}
        unsigned color=frame?0x4567:0x1234;unsigned before=calls;
        assert(display_frame_begin_preview()==ESP_OK);video(color);
        assert(ui_display_draw(&ui,0)==ESP_OK);
        assert(calls==before); /* Neither JPEG rectangles nor UI go to SPI yet. */
        assert(display_frame_end(true)==ESP_OK && calls==before);
        assert(pipeline_fence()==ESP_OK && calls-before==15);
        for(int y=0;y<240;y+=4) {
            uint16_t pixels[320*4];uint8_t mask[320*4];
            ui_render_region(&ui,0,y,4,pixels,mask);
            for(int i=0;i<320*4;++i) {
                unsigned value=(unsigned)panel_pixels[(y*320+i)*2]<<8|panel_pixels[(y*320+i)*2+1];
                assert(value==(mask[i]?pixels[i]:color));
                if(frame==1 && y>=196 && y<212)assert(value==color); /* No cached OSD ghost. */
            }
        }
        assert(display_snapshot_copy(snapshot,sizeof(panel_pixels),&bytes,&w,&h)==ESP_OK);
        assert(bytes==sizeof(panel_pixels) && w==320 && h==240);
        assert(!memcmp(snapshot,panel_pixels,bytes));
    }
    /* Two queued frames remain immutable while the producer starts a third.
       A full pool applies backpressure, not reuse of an in-flight DMA frame. */
    assert(s_free_frames->count==2);
    unsigned pipeline_before=calls;
    assert(display_frame_begin_preview()==ESP_OK);video(0x1111);uint8_t *first=s_frame;
    assert(display_frame_end(true)==ESP_OK);
    assert(display_frame_begin_preview()==ESP_OK);video(0x2222);assert(s_frame!=first);
    assert(display_frame_end(true)==ESP_OK && calls==pipeline_before);
    assert(s_free_frames->count==0);
    assert(display_frame_begin_preview()==ESP_OK); /* Completes only first frame. */
    assert(panel_pixels[0]==0x11 && panel_pixels[1]==0x11);
    assert(s_frame!=first);video(0x3333);assert(display_frame_end(true)==ESP_OK);
    assert(pipeline_fence()==ESP_OK && s_free_frames->count==2);
    assert(panel_pixels[0]==0x33 && panel_pixels[1]==0x33);
    display_stats_t stats;display_get_stats(&stats);assert(stats.preview_frames==7 && stats.errors==0);
    assert(display_snapshot_copy(snapshot,sizeof(panel_pixels),&bytes,&w,&h)==ESP_OK);
    /* A synchronous menu drains prior video before preserving the last frame. */
    assert(display_frame_begin_preview()==ESP_OK);video(0x4444);assert(display_frame_end(true)==ESP_OK);
    assert(display_frame_begin()==ESP_OK);assert(s_frame[0]==0x44 && s_frame[1]==0x44);
    video(0x5555);assert(display_frame_end(true)==ESP_OK && s_ready_frames->count==0);
    assert(panel_pixels[0]==0x55 && panel_pixels[1]==0x55);
    assert(display_snapshot_copy(snapshot,sizeof(panel_pixels),&bytes,&w,&h)==ESP_OK);
    unsigned before=calls;
    assert(display_frame_begin()==ESP_OK);video(0xffff);
    assert(display_frame_end(false)==ESP_OK && calls==before);
    assert(!memcmp(s_screen,snapshot,sizeof(panel_pixels))); /* Failed decode preserves last frame. */
    assert(display_frame_begin()==ESP_OK);video(0x1234);fail_at=calls+1;
    assert(display_frame_end(true)==ESP_FAIL);fail_at=0;
    assert(display_frame_begin()==ESP_OK);video(0x4567);assert(display_frame_end(true)==ESP_OK);
    /* Async LCD failure returns its buffer and is surfaced to the producer. */
    assert(display_frame_begin_preview()==ESP_OK);video(0x1234);fail_at=calls+1;
    assert(display_frame_end(true)==ESP_OK);pump();fail_at=0;
    assert(display_frame_begin_preview()==ESP_FAIL);
    assert(display_frame_begin_preview()==ESP_OK);video(0x4567);assert(display_frame_end(true)==ESP_OK);
    assert(pipeline_fence()==ESP_OK && s_free_frames->count==2);
    /* Distinct corner pixels verify clockwise rotation and full-width crop. */
    for(unsigned turn=1;turn<=3;++turn) {
        assert(display_frame_begin()==ESP_OK);
        memset(s_frame,0,320*240*2);
        for(int y=0;y<240;++y)for(int x=0;x<320;++x) {
            unsigned c=y<120?(x<160?0xf800:0x07e0):(x<160?0x001f:0xffff);
            size_t p=(y*320+x)*2;s_frame[p]=c>>8;s_frame[p+1]=c;
        }
        assert(display_frame_transform_image(turn,0,0,320,240)==ESP_OK);
        int left=0,right=319;
        unsigned tl=(unsigned)s_frame[left*2]<<8|s_frame[left*2+1];
        unsigned tr=(unsigned)s_frame[right*2]<<8|s_frame[right*2+1];
        assert(tl==(turn==1?0x001f:turn==2?0xffff:0x07e0));
        assert(tr==(turn==1?0xf800:turn==2?0x001f:0xffff));
        assert(s_frame[0] || s_frame[1]); /* Full width, no letterbox. */
        assert(display_frame_end(false)==ESP_OK);
    }
    assert(display_frame_transform_image(4,0,0,320,240)==ESP_ERR_INVALID_ARG);
    puts("PASS: video+real UI composition, no premature SPI writes, 15 DMA bands, full-width rotations, panel mount, snapshots, abort and transfer failure recovery");
    return 0;
}
''', encoding='utf-8')
    sources = ('test.c', 'ui_display.c', 'ui_model.c', 'ui_pixels.c', 'ui_render.c', 'ui_render_small.c')
    for source in sources:
        subprocess.run([str(lcc / 'bin/lcc64.exe'), '-I' + str(lcc / 'include64'),
                        '-I' + str(work), '-Fo' + Path(source).stem + '.obj', source], cwd=work, check=True)
    subprocess.run([str(lcc / 'bin/lcclnk64.exe'), '-subsystem', 'console',
                    '-L' + str(lcc / 'lib64'), '-o', 'test.exe',
                    *(Path(s).stem + '.obj' for s in sources)], cwd=work, check=True)
    subprocess.run([str(work / 'test.exe')], cwd=work, check=True)
