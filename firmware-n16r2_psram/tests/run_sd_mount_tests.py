"""Exercise the real SD wrapper's IDF host-cleanup contract and retry paths."""
from pathlib import Path
import shutil
import subprocess
import tempfile

project = Path(__file__).resolve().parents[1]
lcc = Path('E:/matlab-tools/sys/lcc64/lcc64')
with tempfile.TemporaryDirectory(prefix='s3-sd-mount-') as directory:
    work = Path(directory)
    for name in ('sd_card.c', 'sd_card.h', 'photo_store.h', 'board.h'):
        shutil.copy2(project / 'main' / name, work / name)
    headers = {
        'esp_err.h': '''#pragma once
#include <stddef.h>
#include <stdint.h>
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_TIMEOUT 0x107
const char *esp_err_to_name(int);
''',
        'sdkconfig.h': '#define CONFIG_CAMERA_SD_CLOCK_KHZ 5000\n',
        'esp_log.h': '''#define ESP_LOGI(...) ((void)0)
#define ESP_LOGW(...) ((void)0)
#define ESP_LOGE(...) ((void)0)
''',
        'driver/sdmmc_host.h': '''#pragma once
#include <stdbool.h>
#include "esp_err.h"
#define SDMMC_HOST_FLAG_1BIT (1 << 0)
#define SDMMC_HOST_FLAG_4BIT (1 << 1)
#define SDMMC_HOST_FLAG_8BIT (1 << 2)
#define SDMMC_HOST_FLAG_DDR (1 << 4)
#define SDMMC_HOST_FLAG_DEINIT_ARG (1 << 5)
#define GPIO_NUM_NC -1
#define SDMMC_SLOT_FLAG_INTERNAL_PULLUP 1
typedef struct { unsigned flags; int slot, max_freq_khz; int (*deinit_p)(int); } sdmmc_host_t;
typedef struct { int width,clk,cmd,d0,d1,d2,d3,d4,d5,d6,d7,gpio_cd,gpio_wp,flags; } sdmmc_slot_config_t;
int fake_deinit(int);
#define SDMMC_HOST_DEFAULT() {55,1,20000,fake_deinit}
#define SDMMC_SLOT_CONFIG_DEFAULT() {0}
''',
        'sdmmc_cmd.h': '''#pragma once
#include <stdio.h>
#include "driver/sdmmc_host.h"
typedef struct { sdmmc_host_t host; } sdmmc_card_t;
void sdmmc_card_print_info(FILE *, const sdmmc_card_t *);
''',
        'esp_vfs_fat.h': '''#pragma once
#include "sdmmc_cmd.h"
typedef struct { bool format_if_mount_failed; int max_files; size_t allocation_unit_size; } esp_vfs_fat_sdmmc_mount_config_t;
int esp_vfs_fat_sdmmc_mount(const char *,const sdmmc_host_t *,const sdmmc_slot_config_t *,const esp_vfs_fat_sdmmc_mount_config_t *,sdmmc_card_t **);
int esp_vfs_fat_sdcard_unmount(const char *,sdmmc_card_t *);
''',
    }
    for name, contents in headers.items():
        path = work / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(contents)
    (work / 'test.c').write_text(r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "sd_card.c"
static int mount_calls, deinit_calls, unmount_calls, host_active, store_error;
static sdmmc_card_t fake_card;
const char *esp_err_to_name(int error) { (void)error; return "test"; }
int fake_deinit(int slot) {
    assert(slot == 1 && host_active);
    host_active = 0; ++deinit_calls; return ESP_OK;
}
int esp_vfs_fat_sdmmc_mount(const char *path,const sdmmc_host_t *host,
    const sdmmc_slot_config_t *slot,const esp_vfs_fat_sdmmc_mount_config_t *config,
    sdmmc_card_t **card) {
    assert(!strcmp(path,"/sdcard") && !host_active);
    /* IDF's deinit_p(slot) callback requires this flag on all cleanup paths. */
    assert(host->flags & SDMMC_HOST_FLAG_DEINIT_ARG);
    assert(host->flags & SDMMC_HOST_FLAG_1BIT);
    assert(!(host->flags & (SDMMC_HOST_FLAG_4BIT | SDMMC_HOST_FLAG_8BIT | SDMMC_HOST_FLAG_DDR)));
    assert(host->max_freq_khz == 5000 && slot->width == 1);
    assert(slot->cmd == 38 && slot->clk == 39 && slot->d0 == 40);
    assert(slot->d1 == -1 && slot->d2 == -1 && slot->d3 == -1);
    assert(slot->d4 == -1 && slot->d5 == -1 && slot->d6 == -1 && slot->d7 == -1);
    assert(slot->gpio_cd == -1 && slot->gpio_wp == -1);
    assert(!config->format_if_mount_failed);
    host_active = 1; ++mount_calls;
    if (mount_calls == 1) {
        /* Model VFS releasing the host after an absent-card timeout. */
        host->deinit_p(host->slot);
        return ESP_ERR_TIMEOUT;
    }
    fake_card.host = *host; *card = &fake_card; return ESP_OK;
}
int esp_vfs_fat_sdcard_unmount(const char *path,sdmmc_card_t *card) {
    assert(!strcmp(path,"/sdcard")); ++unmount_calls;
    assert(card->host.flags & SDMMC_HOST_FLAG_DEINIT_ARG);
    return card->host.deinit_p(card->host.slot);
}
void sdmmc_card_print_info(FILE *stream,const sdmmc_card_t *card) { (void)stream; (void)card; }
int photo_store_init(photo_store_t *store,const char *path) {
    (void)store; assert(!strcmp(path,"/sdcard/DCIM")); return store_error;
}
int photo_store_save(photo_store_t *store,const unsigned char *data,size_t size,photo_saved_t *saved) {
    (void)store; (void)saved; assert(data && size == 3); return 77;
}
int main(void) {
    unsigned char jpeg[3] = {1,2,3}; photo_saved_t saved;
    assert(sd_card_save(jpeg,3,&saved) == ENODEV);
    assert(sd_card_mount() == ESP_ERR_TIMEOUT);
    assert(mount_calls == 1 && deinit_calls == 1 && !host_active);
    store_error = EACCES;
    assert(sd_card_mount() == ESP_FAIL);
    assert(unmount_calls == 1 && deinit_calls == 2 && !host_active);
    store_error = 0;
    assert(sd_card_mount() == ESP_OK && host_active);
    assert(sd_card_mount() == ESP_OK && mount_calls == 3);
    assert(sd_card_save(jpeg,3,&saved) == 77);
    puts("PASS: slot-aware cleanup, retry after timeout/DCIM failure, one-bit pins, no formatting, cached mount");
    return 0;
}
''')
    subprocess.run([str(lcc / 'bin/lcc64.exe'), '-I' + str(lcc / 'include64'),
                    '-I' + str(work), '-Fotest.obj', 'test.c'], cwd=work, check=True)
    subprocess.run([str(lcc / 'bin/lcclnk64.exe'), '-subsystem', 'console',
                    '-L' + str(lcc / 'lib64'), '-o', 'test.exe', 'test.obj'], cwd=work, check=True)
    subprocess.run([str(work / 'test.exe')], cwd=work, check=True)
