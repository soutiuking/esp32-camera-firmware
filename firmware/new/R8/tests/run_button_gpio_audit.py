"""Record actual board initialization GPIO/PWM calls in all four projects.

This checks application configuration, not PCB continuity or physical damage.
Only IDF declarations and PSRAM services are stubbed; production board code and
pin maps are compiled. LCC lowering changes initializer syntax in a temp copy.
"""
from pathlib import Path
import re
import subprocess
import tempfile

repo = Path(__file__).resolve().parents[4]
lcc = Path('E:/matlab-tools/sys/lcc64/lcc64')
common = r'''
#pragma once
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
typedef int esp_err_t;
typedef int ledc_channel_t;
enum {ESP_OK=0,ESP_ERR_INVALID_STATE=0x103};
enum {GPIO_MODE_INPUT=1,GPIO_MODE_OUTPUT=2,GPIO_PULLUP_ENABLE=1,GPIO_NUM_26=26};
enum {LEDC_LOW_SPEED_MODE=0,LEDC_TIMER_10_BIT=10,LEDC_TIMER_1=1,
      LEDC_CHANNEL_1=1,LEDC_CHANNEL_2=2,LEDC_AUTO_CLK=0};
#define MALLOC_CAP_INTERNAL 1
#define MALLOC_CAP_8BIT 2
#define MALLOC_CAP_SPIRAM 4
#define ESP_LOGI(...) ((void)0)
#define ESP_LOGW(...) ((void)0)
#define ESP_RETURN_ON_FALSE(c,e,...) do {if(!(c))return e;}while(0)
#define ESP_RETURN_ON_ERROR(c,...) do {int e=(c);if(e)return e;}while(0)
typedef struct {uint64_t pin_bit_mask;int mode,pull_up_en,pull_down_en,intr_type;} gpio_config_t;
typedef struct {int speed_mode,duty_resolution,timer_num,freq_hz,clk_cfg;} ledc_timer_config_t;
typedef struct {int gpio_num,speed_mode,channel,timer_sel,duty;struct {int output_invert;} flags;} ledc_channel_config_t;
int gpio_config(const gpio_config_t *);
int gpio_set_level(int,int);
int gpio_set_direction(int,int);
int ledc_timer_config(const ledc_timer_config_t *);
int ledc_channel_config(const ledc_channel_config_t *);
int ledc_set_duty(int,int,unsigned);
int ledc_update_duty(int,int);
bool esp_psram_is_initialized(void);
size_t esp_psram_get_size(void);
size_t heap_caps_get_total_size(unsigned);
size_t heap_caps_get_free_size(unsigned);
size_t heap_caps_get_largest_free_block(unsigned);
'''
test = r'''
#include "board.c"
static unsigned button_configs;
static uint64_t touched_outputs;
static uint64_t key_mask(void) {
 return (1ULL<<BOARD_KEY1)|(1ULL<<BOARD_KEY2)|(1ULL<<BOARD_KEY3)|(1ULL<<BOARD_KEY4);
}
static void record_output(int pin) {
 assert(pin>=0 && pin<49);assert(!(key_mask()&(1ULL<<pin)));touched_outputs|=1ULL<<pin;
}
int gpio_set_level(int pin,int value) {(void)value;record_output(pin);return 0;}
int gpio_set_direction(int pin,int mode) {assert(mode==GPIO_MODE_OUTPUT);record_output(pin);return 0;}
int gpio_config(const gpio_config_t *cfg) {
 if(cfg->pin_bit_mask&key_mask()) {
  assert(cfg->pin_bit_mask==key_mask());assert(cfg->mode==GPIO_MODE_INPUT);
  assert(cfg->pull_up_en==GPIO_PULLUP_ENABLE && !cfg->pull_down_en && !cfg->intr_type);
  ++button_configs;
 } else {assert(cfg->mode==GPIO_MODE_OUTPUT);assert(!(cfg->pin_bit_mask&key_mask()));}
 return 0;
}
int ledc_timer_config(const ledc_timer_config_t *cfg){assert(cfg->freq_hz==5000);return 0;}
int ledc_channel_config(const ledc_channel_config_t *cfg){record_output(cfg->gpio_num);return 0;}
int ledc_set_duty(int mode,int channel,unsigned duty){(void)mode;assert(channel==LEDC_CHANNEL_1 || channel==LEDC_CHANNEL_2);assert(duty<=1023);return 0;}
int ledc_update_duty(int mode,int channel){(void)mode;(void)channel;return 0;}
bool esp_psram_is_initialized(void){return true;}
size_t esp_psram_get_size(void){return TEST_PSRAM_MB*1024*1024;}
size_t heap_caps_get_total_size(unsigned caps){(void)caps;return 0;}
size_t heap_caps_get_free_size(unsigned caps){(void)caps;return 100000;}
size_t heap_caps_get_largest_free_block(unsigned caps){(void)caps;return 100000;}
int main(void) {
 assert(BOARD_KEY1==14 && BOARD_KEY2==21 && BOARD_KEY3==47 && BOARD_KEY4==48);
 const int keys[]={BOARD_KEY1,BOARD_KEY2,BOARD_KEY3,BOARD_KEY4};
 const int peripherals[]={BOARD_CAM_SDA,BOARD_CAM_SCL,BOARD_CAM_VSYNC,BOARD_CAM_HREF,
  BOARD_CAM_XCLK,BOARD_CAM_PCLK,BOARD_CAM_D0,BOARD_CAM_D1,BOARD_CAM_D2,BOARD_CAM_D3,
  BOARD_CAM_D4,BOARD_CAM_D5,BOARD_CAM_D6,BOARD_CAM_D7,BOARD_LCD_SCLK,BOARD_LCD_MOSI,
  BOARD_LCD_RESET,BOARD_LCD_DC,BOARD_LCD_CS,BOARD_LCD_BACKLIGHT,BOARD_SD_CMD,
  BOARD_SD_CLK,BOARD_SD_D0,BOARD_LED_READY,BOARD_LED_WRITE,43,44};
 for(unsigned i=0;i<4;++i) {
  for(unsigned j=i+1;j<4;++j)assert(keys[i]!=keys[j]);
  for(unsigned j=0;j<sizeof(peripherals)/sizeof(peripherals[0]);++j)assert(keys[i]!=peripherals[j]);
 }
 assert(board_init()==ESP_OK && button_configs==1);
 for(int brightness=0;brightness<=100;brightness+=10) {
  board_led_levels(brightness,100-brightness);
  board_led_ready(true);board_led_write(true);board_led_ready(false);board_led_write(false);
 }
 assert(!(touched_outputs&key_mask()));
 puts("PASS: four keys share input-only/pullup/no-pulldown/no-IRQ configuration; no output/PWM write or peripheral pin conflict");
 return 0;
}
'''

for generation, module in [('old','R2'),('old','R8'),('new','R2'),('new','R8')]:
    project = repo / 'firmware' / generation / module
    with tempfile.TemporaryDirectory(prefix=f's3-key-audit-{generation}-{module}-') as directory:
        work = Path(directory)
        code = (project / 'main/board.c').read_text(encoding='utf-8')
        def lower(match):
            kind, name, body = match.groups()
            fields = re.findall(r'\.([\w.]+)\s*=\s*([^,}]+)', body)
            return kind+' '+name+'={0};\n'+''.join(f'{name}.{k}={v.strip()};\n' for k,v in fields)
        code = re.sub(r'const (gpio_config_t|ledc_timer_config_t|ledc_channel_config_t) (\w+) = \{(.*?)\};', lower, code, flags=re.S)
        (work / 'board.c').write_text(code,encoding='utf-8')
        (work / 'board.h').write_bytes((project / 'main/board.h').read_bytes())
        (work / 'stub.h').write_text(common)
        configs = {'CONFIG_CAMERA_BOARD_N16R8_DRAM':int(generation=='old' and module=='R8'),
                   'CONFIG_CAMERA_BOARD_N16R8_PSRAM':int(generation=='new' and module=='R8'),
                   'CONFIG_CAMERA_BOARD_N16R2_PSRAM':int(module=='R2'),
                   'CONFIG_SPIRAM':int(not(generation=='old' and module=='R8')),
                   'CONFIG_SPIRAM_MODE_OCT':1,'CONFIG_SPIRAM_MODE_QUAD':1,
                   'TEST_PSRAM_MB':8 if module=='R8' else 2}
        (work / 'sdkconfig.h').write_text(''.join(f'#define {k} {v}\n' for k,v in configs.items()))
        for name in ['esp_err.h','driver/gpio.h','driver/ledc.h','esp_check.h','esp_heap_caps.h','esp_log.h','esp_psram.h']:
            p=work/name;p.parent.mkdir(parents=True,exist_ok=True);p.write_text('#include "stub.h"\n')
        (work / 'test.c').write_text(test)
        subprocess.run([str(lcc/'bin/lcc64.exe'),'-I'+str(lcc/'include64'),'-I'+str(work),'-Fotest.obj','test.c'],cwd=work,check=True)
        subprocess.run([str(lcc/'bin/lcclnk64.exe'),'-subsystem','console','-L'+str(lcc/'lib64'),'-o','test.exe','test.obj'],cwd=work,check=True)
        print(generation,module,flush=True)
        subprocess.run([str(work/'test.exe')],cwd=work,check=True)
