"""Exercise production gallery presentation and UI suppression with LCD stubs."""
from pathlib import Path
import shutil
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
lcc = Path('E:/matlab-tools/sys/lcc64/lcc64')
app = (root / 'main/app_main.c').read_text(encoding='utf-8')
draw = app[app.index('static void draw_ui(void)'):app.index('static void cancel_gallery_background')]
show = app[app.index('static esp_err_t show_gallery_photo'):app.index('static bool request_scan')]
with tempfile.TemporaryDirectory(prefix='s3-gallery-present-') as directory:
    work = Path(directory)
    shutil.copy2(root / 'main/ui_model.h', work / 'ui_model.h')
    (work / 'test.c').write_text(r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "ui_model.h"
typedef int esp_err_t;
enum {ESP_OK,ESP_FAIL,ESP_ERR_INVALID_STATE};
typedef struct {ui_photo_t info;} gallery_item_t;
#define portMAX_DELAY 0
#define ESP_LOGW(...) ((void)0)
static int s_ui_lock=1,s_lcd_lock=2,locks[3];
static ui_model_t s_ui,s_gallery_frame_ui;
static bool s_gallery_frame_ui_valid,s_load_pending,s_display_valid;
static uint32_t s_display_session,s_display_number;
static bool composing,decoded,overlay,fail_decode,fail_present;
static unsigned begins,ends,presents;
static ui_model_t panel_ui;
static uint32_t now_ms(void){return 100;}
void ui_tick(ui_model_t *ui,uint32_t now){(void)ui;(void)now;}
static void xSemaphoreTake(int lock,unsigned ticks){(void)ticks;assert(!locks[lock]);locks[lock]=1;}
static void xSemaphoreGive(int lock){assert(locks[lock]);locks[lock]=0;}
static esp_err_t display_frame_begin(void){
    assert(locks[s_lcd_lock] && !composing);composing=true;decoded=overlay=false;++begins;return ESP_OK;
}
static esp_err_t jpeg_preview_memory_draw(const uint8_t *jpeg,size_t size,unsigned *w,unsigned *h){
    (void)jpeg;(void)size;assert(composing);decoded=true;*w=240;*h=320;return fail_decode?ESP_FAIL:ESP_OK;
}
static esp_err_t ui_display_draw(const ui_model_t *ui,uint32_t now){
    (void)now;assert(composing && decoded && !ui->loading);overlay=true;panel_ui=*ui;return ESP_OK;
}
static esp_err_t display_frame_end(bool present){
    assert(composing);composing=false;++ends;
    if(present){assert(decoded && overlay);++presents;}
    return fail_present?ESP_FAIL:ESP_OK;
}
''' + draw + show + r'''
int main(void){
    gallery_item_t item;memset(&item,0,sizeof(item));item.info.session=7;item.info.number=8;
    uint8_t jpeg[4]={255,216,255,217};
    s_ui.page=UI_GALLERY;s_ui.loading=1;s_ui.photo_count=2;s_ui.photo_index=1;
    assert(show_gallery_photo(&item,jpeg,4,1080,1920)==ESP_OK);
    assert(begins==1 && ends==1 && presents==1 && !composing);
    assert(s_ui.photo.number==8 && s_ui.photo.width==1080 && !s_ui.loading);
    assert(panel_ui.photo.number==8 && panel_ui.photo_index==1 && !panel_ui.loading);
    assert(s_display_valid && s_display_session==7 && s_display_number==8);
    draw_ui();assert(begins==1); /* No second photo/UI presentation. */
    s_load_pending=true;s_ui.photo_index=0;draw_ui();assert(begins==1);
    assert(panel_ui.photo_index==1); /* Old image keeps its old labels while loading. */
    s_load_pending=false;item.info.number=9;
    assert(show_gallery_photo(&item,jpeg,4,0,0)==ESP_OK);
    assert(panel_ui.photo_index==0 && panel_ui.photo.number==9);
    assert(s_ui.photo.width==240 && s_ui.photo.height==320);
    unsigned before=presents;
    fail_decode=true;item.info.number=10;
    assert(show_gallery_photo(&item,jpeg,4,0,0)==ESP_FAIL);
    assert(!composing && presents==before && !s_display_valid && s_ui.error==UI_ERR_READ);
    fail_decode=false;fail_present=true;
    assert(show_gallery_photo(&item,jpeg,4,0,0)==ESP_FAIL && !s_display_valid);
    fail_present=false;s_ui.page=UI_LIVE;before=begins;
    assert(show_gallery_photo(&item,jpeg,4,0,0)==ESP_ERR_INVALID_STATE && begins==before);
    assert(!locks[1] && !locks[2]);
    puts("PASS: production gallery photo+UI single commit, no duplicate flush, pending labels, decode/transfer failure and page guard");
    return 0;
}
''', encoding='utf-8')
    subprocess.run([str(lcc / 'bin/lcc64.exe'), '-I' + str(lcc / 'include64'),
                    '-I' + str(work), '-Fotest.obj', 'test.c'], cwd=work, check=True)
    subprocess.run([str(lcc / 'bin/lcclnk64.exe'), '-subsystem', 'console',
                    '-L' + str(lcc / 'lib64'), '-o', 'test.exe', 'test.obj'], cwd=work, check=True)
    subprocess.run([str(work / 'test.exe')], cwd=work, check=True)
