#include <stdio.h>
#include <string.h>
#include "ui_model.h"
#include "ui_pixels.h"
#include "photo_store.h"
#include "photo_gallery.h"
#include "photo_access.h"

#ifdef _WIN32
#include <windows.h>
#define EXPORT __declspec(dllexport)
BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved)
{ (void)instance; (void)reason; (void)reserved; return TRUE; }
#else
#define EXPORT
#endif
static ui_model_t s_ui;
static ui_button_t s_buttons[4];
static photo_store_t s_store;
static photo_saved_t s_saved;
static unsigned s_presses[4];
EXPORT unsigned lab_ui_model_size(void) { return sizeof(ui_model_t); }

EXPORT void lab_reset(int profile, unsigned now)
{
    ui_init(&s_ui, profile);
    s_ui.card = s_ui.camera = 1;
    for (int i = 0; i < 4; ++i) { ui_button_init(s_buttons + i, 0, now); s_presses[i] = 0; }
}
EXPORT int lab_key(int key, unsigned now)
{
    if (key < 0 || key > 3) { return UI_ACT_NONE; }
    ++s_presses[key];
    return ui_key(&s_ui, key, now);
}
EXPORT int lab_sample(int key, int down, unsigned now)
{
    if (key < 0 || key > 3) { return UI_ACT_NONE; }
    return ui_button_sample(s_buttons + key, down, now) ? lab_key(key, now) : UI_ACT_NONE;
}
EXPORT void lab_hardware(int card, int camera, int sensor)
{
    s_ui.card = card; s_ui.camera = camera; s_ui.sensor = sensor;
    if (!camera) { s_ui.error = UI_ERR_CAMERA; }
    else if (s_ui.error == UI_ERR_CAMERA || (card && s_ui.error == UI_ERR_NO_CARD)) { s_ui.error = 0; }
}
EXPORT void lab_tick(unsigned now) { ui_tick(&s_ui, now); }
EXPORT void lab_capture_done(int error, unsigned session, unsigned number, unsigned now)
{ ui_capture_result(&s_ui, error, session, number, now); }
EXPORT void lab_gallery(int count, int index, unsigned session, unsigned number, int width, int height)
{
    s_ui.photo_count = count; s_ui.photo_index = index;
    s_ui.photo.session = session; s_ui.photo.number = number;
    s_ui.photo.width = width; s_ui.photo.height = height;
}
EXPORT void lab_error(int error) { s_ui.error = error; }
EXPORT void lab_render(unsigned now, uint16_t *pixels, uint8_t *mask)
{ ui_render_region(&s_ui, now, 0, 240, pixels, mask); }
EXPORT void lab_remote_render_small(const ui_model_t *ui,unsigned now,uint16_t *pixels,uint8_t *mask)
{
#ifdef UI_HAS_SMALL_DISPLAY
    if (!ui || !pixels || !mask) { return; }
    ui_model_t saved=s_ui;s_ui=*ui;
    ui_render_small_region(&s_ui,now,0,128,pixels,mask);
    s_ui=saved;
#else
    (void)ui;(void)now;(void)pixels;(void)mask;
#endif
}
EXPORT const char *lab_state(unsigned now)
{
    static char json[2048];
    int len=ui_status_json(&s_ui,now,json,sizeof(json));
    if (len>0 && len<sizeof(json)-100) {
        snprintf(json+len-1,sizeof(json)-len+1,",\"presses\":[%u,%u,%u,%u]}",s_presses[0],s_presses[1],s_presses[2],s_presses[3]);
    }
    return json;
}
EXPORT void lab_settings_export(uint8_t *output) { ui_settings_encode(&s_ui,output); }
EXPORT int lab_settings_import(const uint8_t *bytes,unsigned size)
{ int valid=ui_settings_decode(&s_ui,bytes,size);s_ui.settings_error=!valid;return valid; }
EXPORT void lab_wifi_active(int active) { s_ui.wifi_active=active; }
EXPORT void lab_settings_error(int failed) { s_ui.settings_error=failed; }
EXPORT void lab_render_strip(unsigned now,int y,int height,uint16_t *pixels,uint8_t *mask)
{ ui_render_region(&s_ui,now,y,height,pixels,mask); }
EXPORT int lab_has_small_display(void)
{
#ifdef UI_HAS_SMALL_DISPLAY
    return 1;
#else
    return 0;
#endif
}
EXPORT void lab_render_small(unsigned now,int y,int height,uint16_t *pixels,uint8_t *mask)
{
#ifdef UI_HAS_SMALL_DISPLAY
    ui_render_small_region(&s_ui,now,y,height,pixels,mask);
#else
    (void)now;(void)y;(void)height;(void)pixels;(void)mask;
#endif
}
EXPORT void lab_render_startup(int compact,const char *stage,int y,int height,uint16_t *pixels,uint8_t *mask)
{
#ifdef UI_HAS_SMALL_DISPLAY
    ui_render_startup_region(compact!=0,stage,y,height,pixels,mask);
#else
    (void)compact;(void)stage;(void)y;(void)height;(void)pixels;(void)mask;
#endif
}
EXPORT int lab_photo_valid(const char *id)
{ uint32_t session,number; return photo_id_parse(id,&session,&number)==0; }
EXPORT const char *lab_photo_page(const char *root,const char *before)
{
    static char json[6000];
    photo_entry_t entries[PHOTO_WEB_PAGE]; int count,more;
    uint32_t batch=0,number=0;
    if (before && before[0] && photo_id_parse(before,&batch,&number)) { return NULL; }
    if (photo_list_page(root,batch,number,entries,&count,&more)) { return NULL; }
    int len=snprintf(json,sizeof(json),"{\"photos\":[");char id[40]="";
    for (int i=0;i<count;++i) {
        photo_entry_t *p=&entries[i];
        snprintf(id,sizeof(id),"SESSION_%06lu/IMG_%06lu_%06lu.JPG",(unsigned long)p->session,(unsigned long)p->session,(unsigned long)p->number);
        len+=snprintf(json+len,sizeof(json)-len,"%s{\"id\":\"%s\",\"session\":%lu,\"number\":%lu,\"bytes\":%lu}",
            i ? "," : "",id,(unsigned long)p->session,(unsigned long)p->number,(unsigned long)p->bytes);
    }
    snprintf(json+len,sizeof(json)-len,"],\"more\":%s,\"next\":\"%s\"}",more ? "true" : "false",more ? id : "");
    return json;
}
EXPORT int lab_store_init(const char *root) { return photo_store_init(&s_store, root); }
EXPORT int lab_store_save(const uint8_t *jpeg, size_t size) {
#ifdef PHOTO_STORE_FIXED_ORIENTATION
    return photo_store_save_oriented(&s_store,jpeg,size,PHOTO_STORE_FIXED_ORIENTATION,&s_saved);
#else
    return photo_store_save(&s_store,jpeg,size,&s_saved);
#endif
}
EXPORT const char *lab_saved_path(void) { return s_saved.path; }
EXPORT unsigned lab_saved_session(void) { return s_saved.session; }
EXPORT unsigned lab_saved_number(void) { return s_saved.photo; }
EXPORT int lab_scan(const char *root) { return photo_gallery_scan(root); }
EXPORT int lab_delete_selected(const char *root,unsigned now) {
#ifdef UI_HAS_GALLERY_DELETE
    int index=s_ui.photo_index;
    int error=photo_gallery_delete(root,index,s_ui.photo.session,s_ui.photo.number);
    s_ui.busy=0;s_ui.selected=0;
    s_ui.error=error?UI_ERR_DELETE:UI_ERR_NONE;
    s_ui.notice=error?2:3;s_ui.notice_until=now+(error?2200:1300);
    return error;
#else
    (void)root;(void)now;return -1;
#endif
}
EXPORT int lab_has_gallery_delete(void) {
#ifdef UI_HAS_GALLERY_DELETE
    return 1;
#else
    return 0;
#endif
}
EXPORT int lab_photo_count(void) { return photo_gallery_count(); }
EXPORT const char *lab_photo_path(int index)
{
    const gallery_item_t *item = photo_gallery_item(index);
    return item ? item->path : NULL;
}
