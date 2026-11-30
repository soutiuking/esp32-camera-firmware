"""Test real application-owned SCCB bus setup with GPIO/I2C recorders."""
from pathlib import Path
import shutil
import subprocess
import tempfile

project = Path(__file__).resolve().parents[1]
lcc = Path('E:/matlab-tools/sys/lcc64/lcc64')
with tempfile.TemporaryDirectory(prefix='s3-sccb-') as directory:
    work = Path(directory)
    shutil.copy2(project/'main/camera_sccb.c', work/'camera_sccb.c')
    common = r'''
#ifndef STUB_H
#define STUB_H
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define CONFIG_SCCB_HARDWARE_I2C_DRIVER_NEW 1
#define CONFIG_SCCB_HARDWARE_I2C_PORT1 1
#define BOARD_CAM_SDA 4
#define BOARD_CAM_SCL 5
#define GPIO_MODE_INPUT 1
#define I2C_CLK_SRC_DEFAULT 0
typedef void *i2c_master_bus_handle_t;
typedef struct { uint64_t pin_bit_mask; int mode,pull_up_en,pull_down_en; } gpio_config_t;
typedef struct {
    int i2c_port,sda_io_num,scl_io_num,clk_source,glitch_ignore_cnt;
    struct { bool enable_internal_pullup; } flags;
} i2c_master_bus_config_t;
int gpio_config(const gpio_config_t *);
int gpio_pullup_dis(int);
void gpio_dump_io_configuration(FILE *,uint64_t);
int i2c_new_master_bus(const i2c_master_bus_config_t *,i2c_master_bus_handle_t *);
#define ESP_LOGI(...) ((void)0)
#define ESP_LOGE(...) ((void)0)
#endif
'''
    (work/'stub.h').write_text(common)
    for name in ['camera_sccb.h','board.h','sdkconfig.h','driver/gpio.h','driver/i2c_master.h','esp_log.h']:
        path = work/name
        path.parent.mkdir(parents=True,exist_ok=True)
        path.write_text('#include "stub.h"\n')
    (work/'test.c').write_text(r'''
#include <assert.h>
#include "stub.h"
static int gpio_calls,bus_calls,disable_mask,fail_gpio,fail_bus,dumps;
#include "camera_sccb.c"
int gpio_config(const gpio_config_t *pins) {
    ++gpio_calls;
    assert(pins->pin_bit_mask==((1ULL<<4)|(1ULL<<5)));
    assert(pins->mode==GPIO_MODE_INPUT && !pins->pull_up_en && !pins->pull_down_en);
    return fail_gpio ? ESP_FAIL : ESP_OK;
}
int gpio_pullup_dis(int pin) {
    assert(pin==4 || pin==5);disable_mask|=1<<pin;return ESP_OK;
}
void gpio_dump_io_configuration(FILE *out,uint64_t mask) { ++dumps; }
int i2c_new_master_bus(const i2c_master_bus_config_t *cfg,i2c_master_bus_handle_t *out) {
    ++bus_calls;
    assert(cfg->i2c_port==1 && cfg->sda_io_num==4 && cfg->scl_io_num==5);
    assert(!cfg->flags.enable_internal_pullup && cfg->glitch_ignore_cnt==7);
    if(fail_bus)return ESP_FAIL;
    *out=(void *)1;return ESP_OK;
}
int main(void) {
    fail_gpio=1;
    assert(camera_sccb_prepare()==ESP_FAIL && !bus_calls && !s_bus);
    fail_gpio=0;fail_bus=1;
    assert(camera_sccb_prepare()==ESP_FAIL && !s_bus);
    assert(disable_mask==((1<<4)|(1<<5)));
    fail_bus=0;
    assert(camera_sccb_prepare()==ESP_OK && s_bus && dumps==1);
    assert(gpio_calls==3 && bus_calls==2);
    /* Camera retries/mode switches reuse the same externally owned bus. */
    assert(camera_sccb_prepare()==ESP_OK);
    assert(gpio_calls==3 && bus_calls==2 && dumps==1);
    puts("PASS: 2.8V external pullups only, failed init cleanup, retry and shared bus lifetime");
    return 0;
}
''')
    subprocess.run([str(lcc/'bin/lcc64.exe'),'-I'+str(lcc/'include64'),'-I'+str(work),'-Fotest.obj','test.c'],cwd=work,check=True)
    subprocess.run([str(lcc/'bin/lcclnk64.exe'),'-subsystem','console','-L'+str(lcc/'lib64'),'-o','test.exe','test.obj'],cwd=work,check=True)
    subprocess.run([str(work/'test.exe')],cwd=work,check=True)
