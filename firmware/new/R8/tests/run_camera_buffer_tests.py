"""Verify capture buffer budgeting and recovery in the actual camera service."""
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

root=Path(__file__).resolve().parents[1]
lcc=Path('E:/matlab-tools/sys/lcc64/lcc64')
with tempfile.TemporaryDirectory(prefix='s3-camera-budget-') as directory:
    work=Path(directory)
    source=(root/'main/camera_service.c').read_text(encoding='utf-8')
    # LCC lacks designated initializers; lower only the local config literal.
    match=re.search(r'camera_config_t config = \{(.*?)\n    \};',source,re.S)
    assert match
    fields=re.findall(r'\.(\w+)\s*=\s*([^,]+)',match[1])
    source=source[:match.start()]+'camera_config_t config={0};\n'+''.join(f'    config.{name}={value.strip()};\n' for name,value in fields)+source[match.end():]
    (work/'camera_service.c').write_text(source,encoding='utf-8')
    common=r'''
#pragma once
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_NOT_SUPPORTED 1
#define ESP_ERR_TIMEOUT 2
#define ESP_ERR_INVALID_ARG 3
#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_INTERNAL 2
#define MALLOC_CAP_8BIT 4
#define CONFIG_CAMERA_PREVIEW_HVGA 1
#define CONFIG_CAMERA_JPEG_QUALITY 15
#define CONFIG_CAMERA_PREVIEW_JPEG_QUALITY 9
#define CONFIG_CAMERA_XCLK_MHZ 20
#define CONFIG_CAMERA_JPEG_MODE_FRAME_SIZE 1572864
#define LEDC_TIMER_0 0
#define LEDC_CHANNEL_0 0
#define PIXFORMAT_JPEG 1
#define CAMERA_FB_IN_PSRAM 1
#define CAMERA_GRAB_WHEN_EMPTY 1
#define CAMERA_GRAB_LATEST 2
#define OV5640_PID 0x5640
#define OV3660_PID 0x3660
#define OV2640_PID 0x26
#define ESP_LOGI(...) ((void)0)
#define ESP_LOGW(...) ((void)0)
#define ESP_LOGE(...) ((void)0)
#define pdMS_TO_TICKS(n) (n)
typedef enum {FRAMESIZE_QQVGA,FRAMESIZE_QVGA,FRAMESIZE_VGA,FRAMESIZE_SVGA,FRAMESIZE_UXGA,FRAMESIZE_FHD,FRAMESIZE_HVGA,FRAMESIZE_INVALID} framesize_t;
typedef struct {unsigned width,height;} resolution_info_t;
extern resolution_info_t resolution[FRAMESIZE_INVALID];
typedef struct {int format;size_t len;uint8_t *buf;} camera_fb_t;
typedef struct sensor sensor_t;
struct sensor {struct {int PID;} id;int (*set_quality)(sensor_t *,int);int (*set_hmirror)(sensor_t *,int);int (*set_vflip)(sensor_t *,int);};
'''
    common+='typedef struct {'+''.join(f'int {name};' for name,_ in fields)+'} camera_config_t;\n'
    common+='''
int esp_camera_init(const camera_config_t *);
int esp_camera_deinit(void);
sensor_t *esp_camera_sensor_get(void);
camera_fb_t *esp_camera_fb_get(void);
void esp_camera_fb_return(camera_fb_t *);
int camera_sccb_prepare(void);
int camera_sccb_port(void);
size_t heap_caps_get_free_size(unsigned);
size_t heap_caps_get_largest_free_block(unsigned);
void vTaskDelay(int);
int gpio_get_level(int);
const char *esp_err_to_name(int);
'''
    common+=''.join(f'#define {name} {i}\n' for i,name in enumerate(sorted(set(re.findall(r'BOARD_CAM_\w+',source)))))
    (work/'stub.h').write_text(common)
    for name in ('camera_service.h','camera_sccb.h','board.h','sdkconfig.h','freertos/FreeRTOS.h','freertos/task.h','esp_log.h','esp_heap_caps.h','driver/gpio.h'):
        p=work/name;p.parent.mkdir(parents=True,exist_ok=True);p.write_text('#include "stub.h"\n')
    (work/'test.c').write_text(r'''
#include <assert.h>
#include <stdio.h>
#include "camera_service.c"
static size_t psram=8*1024*1024;
static int init_calls,deinit_calls,fail_double,fail_all,returned;
static camera_config_t configured;
static int setter(sensor_t *s,int n){(void)s;(void)n;return 0;}
static sensor_t sensor;
resolution_info_t resolution[FRAMESIZE_INVALID];
int camera_sccb_prepare(void){return 0;}
int camera_sccb_port(void){return 1;}
size_t heap_caps_get_free_size(unsigned caps){(void)caps;return psram;}
size_t heap_caps_get_largest_free_block(unsigned caps){(void)caps;return psram;}
void vTaskDelay(int ticks){(void)ticks;}
int gpio_get_level(int pin){(void)pin;return 1;}
const char *esp_err_to_name(int error){(void)error;return "test";}
int esp_camera_init(const camera_config_t *cfg){
    ++init_calls;configured=*cfg;
    return fail_all || (fail_double && cfg->fb_count==2)?ESP_FAIL:ESP_OK;
}
int esp_camera_deinit(void){++deinit_calls;return ESP_OK;}
sensor_t *esp_camera_sensor_get(void){return &sensor;}
camera_fb_t *esp_camera_fb_get(void){
    static uint8_t jpeg[]={0xff,0xd8,0xff,0xd9};
    static camera_fb_t frame;frame.format=PIXFORMAT_JPEG;frame.len=4;frame.buf=jpeg;return &frame;
}
void esp_camera_fb_return(camera_fb_t *frame){assert(frame);++returned;}
int main(void){
    sensor.id.PID=OV3660_PID;sensor.set_quality=sensor.set_hmirror=sensor.set_vflip=setter;
    assert(!camera_service_init() && configured.frame_size==FRAMESIZE_HVGA);
    assert(configured.fb_count==2 && configured.grab_mode==CAMERA_GRAB_LATEST && returned==3);
    assert(!camera_service_settings(4,10));
    assert(!camera_service_photo_mode(true) && configured.frame_size==FRAMESIZE_FHD);
    assert(configured.fb_count==1 && configured.grab_mode==CAMERA_GRAB_WHEN_EMPTY && configured.jpeg_quality==10);
    assert(!camera_service_photo_mode(false) && configured.frame_size==FRAMESIZE_HVGA && configured.fb_count==2 && configured.jpeg_quality==9);
    int before=init_calls;fail_double=1;
    assert(!camera_service_init() && init_calls==before+2 && configured.fb_count==1 && s_ready);
    fail_double=0;psram=4*1024*1024;before=init_calls;
    assert(!camera_service_init() && init_calls==before+1 && configured.fb_count==1);
    fail_all=1;
    assert(camera_service_init()!=ESP_OK && !s_ready && !camera_service_get());
    fail_all=0;psram=8*1024*1024;
    assert(!camera_service_init() && s_ready && configured.fb_count==2);
    assert(deinit_calls>=5);
    puts("PASS: balanced double-buffer overlap, memory budget, one-buffer recovery, photo mode and persistent-init failure recovery");
    return 0;
}
''')
    subprocess.run([str(lcc/'bin/lcc64.exe'),'-I'+str(lcc/'include64'),'-I'+str(work),'-Fotest.obj','test.c'],cwd=work,check=True)
    subprocess.run([str(lcc/'bin/lcclnk64.exe'),'-subsystem','console','-L'+str(lcc/'lib64'),'-o','test.exe','test.obj'],cwd=work,check=True)
    subprocess.run([str(work/'test.exe')],cwd=work,check=True)
