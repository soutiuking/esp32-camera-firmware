"""Exercise real sd_card.c with host/FAT failures; no claim about physical timing."""
from pathlib import Path
import shutil
import subprocess
import tempfile

project = Path(__file__).resolve().parents[1]
lcc = Path('E:/matlab-tools/sys/lcc64/lcc64')
with tempfile.TemporaryDirectory(prefix='s3-sd-') as directory:
    work = Path(directory)
    shutil.copy2(project/'main/sd_card.c', work/'sd_card.c')
    common = r'''
#ifndef STUB_H
#define STUB_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_TIMEOUT 0x107
#define ESP_ERR_INVALID_CRC 0x109
#define ESP_ERR_INVALID_RESPONSE 0x108
#define GPIO_NUM_NC -1
#define GPIO_MODE_INPUT 1
#define GPIO_MODE_OUTPUT 2
#define GPIO_PULLUP_ENABLE 1
#define BOARD_SD_CMD 38
#define BOARD_SD_CLK 39
#define BOARD_SD_D0 40
#define CONFIG_CAMERA_SD_CLOCK_KHZ 20000
#define CONFIG_CAMERA_SD_TEST_ONLY 1
#define SDMMC_HOST_FLAG_8BIT 4
#define SDMMC_HOST_FLAG_4BIT 2
#define SDMMC_HOST_FLAG_DDR 16
#define SDMMC_HOST_FLAG_DEINIT_ARG 32
#define SDMMC_SLOT_FLAG_INTERNAL_PULLUP 1
#define SDMMC_FREQ_PROBING 400
#define pdMS_TO_TICKS(ms) (ms)
#define FF_DRV_NOT_USED 255
typedef unsigned char BYTE;
typedef int FATFS;
typedef int FRESULT;
typedef int DIR;
struct dirent { char name[8]; };
DIR *opendir(const char *);
struct dirent *readdir(DIR *);
int closedir(DIR *);
#define FR_OK 0
#define FR_DISK_ERR 1
#define FR_NOT_READY 3
#define FR_NO_FILESYSTEM 13
#define SCF_RSP_PRESENT 1
typedef struct { int opcode; uint32_t arg, response[4]; int error,flags; } sdmmc_command_t;
typedef struct {
    int flags, slot, max_freq_khz;
    esp_err_t (*set_card_clk)(int, uint32_t);
    esp_err_t (*set_cclk_always_on)(int, bool);
    esp_err_t (*do_transaction)(int, sdmmc_command_t *);
} sdmmc_host_t;
#define SDMMC_HOST_DEFAULT() {55,1,0,NULL,NULL,NULL}
typedef struct { sdmmc_host_t host; } sdmmc_card_t;
typedef struct { int width,clk,cmd,d0,d1,d2,d3,d4,d5,d6,d7,gpio_cd,gpio_wp,flags; } sdmmc_slot_config_t;
#define SDMMC_SLOT_CONFIG_DEFAULT() {0}
typedef struct { uint64_t pin_bit_mask; int mode,pull_up_en; } gpio_config_t;
typedef struct { const char *base_path,*fat_drive; int max_files; } esp_vfs_fat_conf_t;
typedef struct { int dummy; } photo_store_t;
typedef struct { int dummy; } photo_saved_t;
const char *esp_err_to_name(int);
void sd_test_log(const char *,const char *,...);
#define ESP_LOGI(...) sd_test_log(__VA_ARGS__)
#define ESP_LOGW(...) ((void)0)
#define ESP_LOGE(...) ((void)0)
int64_t esp_timer_get_time(void);
void vTaskDelay(unsigned);
int gpio_config(const gpio_config_t *);
int gpio_set_level(int,int);
int gpio_get_level(int);
void gpio_dump_io_configuration(FILE *,uint64_t);
int sdmmc_host_set_cclk_always_on(int,bool);
int sdmmc_host_set_card_clk(int,uint32_t);
int sdmmc_host_do_transaction(int,sdmmc_command_t *);
int sdmmc_host_init(void);
int sdmmc_host_init_slot(int,const sdmmc_slot_config_t *);
int sdmmc_card_init(const sdmmc_host_t *,sdmmc_card_t *);
void sdmmc_card_print_info(FILE *,const sdmmc_card_t *);
int sdmmc_host_deinit(void);
int ff_diskio_get_drive(BYTE *);
void ff_diskio_register_sdmmc(BYTE,sdmmc_card_t *);
void ff_sdmmc_set_disk_status_check(BYTE,bool);
void ff_diskio_unregister(BYTE);
int esp_vfs_fat_register_cfg(const esp_vfs_fat_conf_t *,FATFS **);
int esp_vfs_fat_unregister_path(const char *);
FRESULT f_mount(FATFS *,const char *,int);
int photo_store_init(photo_store_t *,const char *);
int photo_store_save(photo_store_t *,const unsigned char *,size_t,photo_saved_t *);
int photo_store_save_oriented(photo_store_t *,const unsigned char *,size_t,unsigned,photo_saved_t *);
int photo_store_save_thumbnail(const char *,const unsigned char *,size_t);
#endif
'''
    headers = ['dirent.h','sd_card.h','board.h','sdkconfig.h','driver/gpio.h','driver/sdmmc_host.h',
               'diskio_impl.h','diskio_sdmmc.h','esp_log.h','esp_timer.h','esp_vfs_fat.h',
               'freertos/FreeRTOS.h','freertos/task.h','sdmmc_cmd.h']
    (work/'stub.h').write_text(common)
    for name in headers:
        path=work/name
        path.parent.mkdir(parents=True,exist_ok=True)
        path.write_text('#include "stub.h"\n')
    (work/'test.c').write_text(r'''
#include <assert.h>
#include <errno.h>
#include <stdarg.h>
#include "stub.h"
static unsigned elapsed,host_calls,card_calls,deinit_calls,vfs,disk,fat;
static int failure,save_calls;
static int rates[4];
static int response_logs;
static char last_log[512];
static unsigned clock_updates;
#include "sd_card.c"
const char *esp_err_to_name(int err) { return err==ESP_OK ? "ESP_OK" : "ESP_ERR_TIMEOUT"; }
void sd_test_log(const char *tag,const char *format,...) {
    va_list args;
    va_start(args,format);vsnprintf(last_log,sizeof(last_log),format,args);va_end(args);
    if(strstr(last_log," response="))++response_logs;
}
int64_t esp_timer_get_time(void) { return elapsed*1000; }
void vTaskDelay(unsigned ms) { elapsed+=ms; }
int gpio_config(const gpio_config_t *cfg) { assert(cfg); return 0; }
int gpio_set_level(int pin,int value) { assert(pin==39 && (value==0 || value==1));return 0; }
int gpio_get_level(int pin) { assert(pin==38 || pin==40);return 1; }
void gpio_dump_io_configuration(FILE *out,uint64_t mask) {
    assert(mask==((1ULL<<38)|(1ULL<<39)|(1ULL<<40)));
}
int sdmmc_host_set_cclk_always_on(int slot,bool on) { assert(slot==1);++clock_updates;return 0; }
int sdmmc_host_set_card_clk(int slot,uint32_t hz) { assert(slot==1);return 0; }
int sdmmc_host_do_transaction(int slot,sdmmc_command_t *cmd) {
    if(failure==9)cmd->error=ESP_ERR_TIMEOUT;
    return 0;
}
int sdmmc_host_init(void) { assert(!vfs && !disk && !fat);++host_calls;return 0; }
int sdmmc_host_init_slot(int slot,const sdmmc_slot_config_t *cfg) {
    assert(slot==1 && cfg->width==1 && cfg->clk==39 && cfg->cmd==38 && cfg->d0==40);
    assert(cfg->d1==-1 && cfg->d2==-1 && cfg->d3==-1 && cfg->d4==-1 && cfg->d7==-1);
    return failure==5 ? ESP_ERR_TIMEOUT : 0;
}
int sdmmc_card_init(const sdmmc_host_t *host,sdmmc_card_t *card) {
    assert(s_probing && elapsed>=110);
    assert(host->flags==33); /* 1BIT + DEINIT_ARG */
    rates[card_calls++]=host->max_freq_khz;
    if(failure==1 || (failure==2 && card_calls==1))return ESP_ERR_TIMEOUT;
    card->host=*host;return 0;
}
void sdmmc_card_print_info(FILE *file,const sdmmc_card_t *card) {}
int sdmmc_host_deinit(void) { assert(!vfs && !disk && !fat);++deinit_calls;return 0; }
int ff_diskio_get_drive(BYTE *out) { *out=0;return 0; }
void ff_diskio_register_sdmmc(BYTE d,sdmmc_card_t *card) { assert(!disk);disk=1; }
void ff_sdmmc_set_disk_status_check(BYTE d,bool enabled) { assert(!enabled); }
void ff_diskio_unregister(BYTE d) { assert(disk);disk=0; }
int esp_vfs_fat_register_cfg(const esp_vfs_fat_conf_t *cfg,FATFS **out) {
    static FATFS fs;
    assert(disk && !vfs && !strcmp(cfg->base_path,"/sdcard") && !strcmp(cfg->fat_drive,"0:"));
    if(failure==4)return ESP_FAIL;
    vfs=1;*out=&fs;return 0;
}
int esp_vfs_fat_unregister_path(const char *path) { assert(vfs && !fat);vfs=0;return 0; }
FRESULT f_mount(FATFS *fs,const char *drv,int immediate) {
    assert(vfs && disk);
    if(!fs) { fat=0;return 0; }
    if(failure==3)return FR_NO_FILESYSTEM;
    if(failure==6 && card_calls==1)return FR_DISK_ERR;
    fat=1;return 0;
}
DIR *opendir(const char *path) {
    static DIR root;
    assert(fat && !strcmp(path,"/sdcard"));
    if(failure==7) { errno=EIO;return NULL; }
    return &root;
}
int closedir(DIR *root) { assert(root);return 0; }
struct dirent *readdir(DIR *root) {
    assert(root);
    if(failure==8)errno=EIO;
    return NULL;
}
int photo_store_init(photo_store_t *store,const char *root) { assert(fat);return 0; }
int photo_store_save(photo_store_t *s,const unsigned char *p,size_t n,photo_saved_t *out) { ++save_calls;return 0; }
int photo_store_save_oriented(photo_store_t *s,const unsigned char *p,size_t n,unsigned turns,photo_saved_t *out) { return photo_store_save(s,p,n,out); }
int photo_store_save_thumbnail(const char *path,const unsigned char *p,size_t n) { assert(path && p && n); return 0; }
static void reset(int mode) {
    s_mounted=false;s_probing=false;
    elapsed=host_calls=card_calls=deinit_calls=vfs=disk=fat=save_calls=0;
    failure=mode;
}
int main(void) {
    s_clock_known=false;s_probing=true;
    assert(probe_clock(1,true)==ESP_OK && clock_updates==1);
    assert(probe_clock(1,true)==ESP_OK && clock_updates==1);
    assert(probe_clock(1,false)==ESP_OK && clock_updates==1);
    s_probing=false;
    assert(probe_clock(1,false)==ESP_OK && clock_updates==2);
    assert(probe_clock(1,false)==ESP_OK && clock_updates==2);
    s_probing=true;
    assert(set_clock(1,400)==ESP_OK && clock_updates==3);
    sdmmc_command_t cmd={0};
    reset(9);s_probing=true;cmd.opcode=5;cmd.flags=SCF_RSP_PRESENT;cmd.response[0]=0x1aa;
    assert(transaction(1,&cmd)==ESP_OK && cmd.error==ESP_ERR_TIMEOUT);
    assert(strstr(last_log,"ESP_ERR_TIMEOUT (transport=ESP_OK, command=ESP_ERR_TIMEOUT)"));
    assert(response_logs==0); /* stale 0x1aa must not be shown as valid */
    failure=0;cmd.error=ESP_OK;
    assert(transaction(1,&cmd)==ESP_OK && response_logs==1);
    reset(0);assert(sd_card_mount()==0 && s_mounted);
    assert(sd_card_mount()==0 && host_calls==1);
    assert(sd_card_save(NULL,0,NULL)==0 && save_calls==1);
    reset(2);assert(sd_card_mount()==0 && s_mounted && host_calls==2 && deinit_calls==1);
    reset(6);assert(sd_card_mount()==0 && s_mounted && host_calls==2 && deinit_calls==1);
    reset(7);assert(sd_card_mount()==ESP_FAIL && !s_mounted && deinit_calls==1 && !vfs && !disk);
    reset(8);assert(sd_card_mount()==ESP_FAIL && !s_mounted && deinit_calls==1 && !vfs && !disk);
    reset(1);assert(sd_card_save(NULL,0,NULL)==ENODEV);
    assert(sd_card_mount()==ESP_ERR_TIMEOUT);
    assert(host_calls==3 && card_calls==3 && deinit_calls==3 && !s_mounted);
    assert(rates[0]==20000 && rates[1]==4000 && rates[2]==400 && elapsed>=700);
    reset(3);assert(sd_card_mount()==ESP_FAIL);
    assert(host_calls==1 && deinit_calls==1 && !vfs && !disk && !fat);
    reset(4);assert(sd_card_mount()==ESP_FAIL);
    assert(host_calls==1 && deinit_calls==1 && !disk);
    reset(5);assert(sd_card_mount()==ESP_ERR_TIMEOUT);
    assert(host_calls==3 && card_calls==0 && deinit_calls==3);
    assert(!save_calls && !s_mounted && !s_probing);
    puts("PASS: card/slot timeout falls back 20 MHz -> 4 MHz -> 400 kHz with host reset; FAT/VFS failures clean up; no formatting or writes");
    return 0;
}
''')
    subprocess.run([str(lcc/'bin/lcc64.exe'),'-I'+str(lcc/'include64'),'-I'+str(work),'-Fotest.obj','test.c'],cwd=work,check=True)
    subprocess.run([str(lcc/'bin/lcclnk64.exe'),'-subsystem','console','-L'+str(lcc/'lib64'),'-o','test.exe','test.obj'],cwd=work,check=True)
    subprocess.run([str(work/'test.exe')],cwd=work,check=True)
