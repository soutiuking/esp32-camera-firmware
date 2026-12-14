#include "web_service.h"
#include "photo_access.h"
#include "photo_store.h"
#include "photo_thumbnail_format.h"
#include "display.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_http_server.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "cJSON.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG="camera_web";
static SemaphoreHandle_t s_storage, s_status_lock, s_preview_lock, s_preview_done;
static QueueHandle_t s_keys;
static ui_model_t s_status;
static httpd_handle_t s_http, s_stream_http;
static bool s_initialized, s_active;
static volatile bool s_preview_requested;
static uint8_t *s_preview;
static size_t s_preview_size, s_preview_capacity;
enum { VGA_WEB_PREVIEW_CAPACITY=512*1024 };
extern const uint8_t html_start[] asm("_binary_index_html_start");
extern const uint8_t html_end[] asm("_binary_index_html_end");
extern const uint8_t css_start[] asm("_binary_style_css_start");
extern const uint8_t css_end[] asm("_binary_style_css_end");
extern const uint8_t js_start[] asm("_binary_app_js_start");
extern const uint8_t js_end[] asm("_binary_app_js_end");

static esp_err_t unavailable(httpd_req_t *r,const char *message)
{ httpd_resp_set_status(r,"503 Service Unavailable"); httpd_resp_set_hdr(r,"Retry-After","2"); return httpd_resp_sendstr(r,message); }
static bool storage_take(void) { return xSemaphoreTake(s_storage,pdMS_TO_TICKS(100))==pdTRUE; }
static esp_err_t asset(httpd_req_t *r)
{
    const uint8_t *start=html_start,*end=html_end;
    const char *type="text/html; charset=utf-8";
    if (!strcmp(r->uri,"/style.css")) { start=css_start;end=css_end;type="text/css; charset=utf-8"; }
    if (!strcmp(r->uri,"/app.js")) { start=js_start;end=js_end;type="text/javascript; charset=utf-8"; }
    httpd_resp_set_type(r,type);httpd_resp_set_hdr(r,"X-Content-Type-Options","nosniff");
    return httpd_resp_send(r,(const char *)start,end-start);
}
static esp_err_t state_handler(httpd_req_t *r)
{
    ui_model_t snapshot;
    xSemaphoreTake(s_status_lock,portMAX_DELAY); snapshot=s_status; xSemaphoreGive(s_status_lock);
    char json[2048];
    int len=ui_status_json(&snapshot,(uint32_t)(esp_timer_get_time()/1000),json,sizeof(json));
    if (len<0 || len>=sizeof(json)) { return ESP_FAIL; }
    httpd_resp_set_type(r,"application/json");httpd_resp_set_hdr(r,"Cache-Control","no-store");
    return httpd_resp_send(r,json,len);
}
static esp_err_t key_handler(httpd_req_t *r)
{
    if (!s_active) { return unavailable(r,"Wi-Fi disabled"); }
    if (r->content_len < 2 || r->content_len > 64) {
        return httpd_resp_send_err(r,HTTPD_400_BAD_REQUEST,"Invalid request size");
    }
    char body[65];
    size_t total=0;
    while (total<r->content_len) {
        int received=httpd_req_recv(r,body+total,r->content_len-total);
        if (received<=0) { return httpd_resp_send_err(r,HTTPD_400_BAD_REQUEST,"Incomplete request"); }
        total+=(size_t)received;
    }
    body[total]='\0';
    cJSON *json=cJSON_Parse(body);
    cJSON *item=json?cJSON_GetObjectItemCaseSensitive(json,"key"):NULL;
    if (!cJSON_IsNumber(item) || item->valuedouble != item->valueint || item->valueint < 1 || item->valueint > 4) {
        cJSON_Delete(json);
        return httpd_resp_send_err(r,HTTPD_400_BAD_REQUEST,"key must be 1..4");
    }
    uint8_t key=(uint8_t)(item->valueint-1);
    cJSON_Delete(json);
    xSemaphoreTake(s_status_lock,portMAX_DELAY);bool busy=s_status.busy;xSemaphoreGive(s_status_lock);
    if (busy || xQueueSend(s_keys,&key,0)!=pdTRUE) { return unavailable(r,busy?"Camera busy":"Key queue full"); }
    httpd_resp_set_status(r,"202 Accepted");
    httpd_resp_set_type(r,"application/json");
    return httpd_resp_sendstr(r,"{\"queued\":true}");
}
static esp_err_t photos_handler(httpd_req_t *r)
{
    xSemaphoreTake(s_status_lock,portMAX_DELAY);bool card=s_status.card;xSemaphoreGive(s_status_lock);
    if (!card) { return unavailable(r,"No card"); }
    char query[128],before[40]; uint32_t batch=0,number=0;
    if (httpd_req_get_url_query_str(r,query,sizeof(query))==ESP_OK &&
        httpd_query_key_value(query,"before",before,sizeof(before))==ESP_OK) {
        // Cursor uses the same strict ID, avoiding ambiguous integer parsing.
        if (photo_id_parse(before,&batch,&number)) { return httpd_resp_send_err(r,HTTPD_400_BAD_REQUEST,"Invalid cursor"); }
    }
    photo_entry_t *entries=calloc(PHOTO_WEB_PAGE,sizeof(*entries));
    if (!entries) { return unavailable(r,"Low memory"); }
    int count=0,more=0;
    if (!storage_take()) { free(entries);return unavailable(r,"Storage busy"); }
    int error=photo_list_page("/sdcard/DCIM",batch,number,entries,&count,&more);
    xSemaphoreGive(s_storage);
    if (error) { free(entries);return unavailable(r,"Storage unavailable"); }
    cJSON *object=cJSON_CreateObject(),*array=cJSON_CreateArray();
    if (!object || !array) { cJSON_Delete(object);cJSON_Delete(array);free(entries);return unavailable(r,"Low memory"); }
    cJSON_AddItemToObject(object,"photos",array);
    char id[40]="";
    for (int i=0;i<count;++i) {
        photo_entry_t *p=&entries[i];
        snprintf(id,sizeof(id),"SESSION_%06lu/IMG_%06lu_%06lu.JPG",(unsigned long)p->session,(unsigned long)p->session,(unsigned long)p->number);
        cJSON *item=cJSON_CreateObject();
        if (!item) { cJSON_Delete(object);free(entries);return unavailable(r,"Low memory"); }
        cJSON_AddStringToObject(item,"id",id);cJSON_AddNumberToObject(item,"session",p->session);
        cJSON_AddNumberToObject(item,"number",p->number);cJSON_AddNumberToObject(item,"bytes",p->bytes);
        cJSON_AddItemToArray(array,item);
    }
    cJSON_AddBoolToObject(object,"more",more);cJSON_AddStringToObject(object,"next",more ? id : "");
    char *json=cJSON_PrintUnformatted(object);cJSON_Delete(object);free(entries);
    if (!json) { return unavailable(r,"Low memory"); }
    httpd_resp_set_type(r,"application/json");httpd_resp_set_hdr(r,"Cache-Control","no-store");
    esp_err_t result=httpd_resp_sendstr(r,json);free(json);return result;
}
static esp_err_t photo_handler(httpd_req_t *r)
{
    // Only canonical ASCII IDs are accepted, never arbitrary paths or URLs.
    char query[160],id[64],path[PHOTO_PATH_MAX],download[8],thumb_filename[PHOTO_PATH_MAX];
    if (httpd_req_get_url_query_str(r,query,sizeof(query))!=ESP_OK ||
        httpd_query_key_value(query,"id",id,sizeof(id))!=ESP_OK ||
        photo_id_path("/sdcard/DCIM",id,path,sizeof(path))) {
        return httpd_resp_send_err(r,HTTPD_400_BAD_REQUEST,"Invalid photo ID");
    }
    bool download_flag=httpd_query_key_value(query,"download",download,sizeof(download))==ESP_OK &&
                       !strcmp(download,"1");
    char thumb_query[8];
    bool want_thumb=!download_flag &&
                    httpd_query_key_value(query,"thumb",thumb_query,sizeof(thumb_query))==ESP_OK &&
                    !strcmp(thumb_query,"1");
    bool served_thumb=false;
    if (!storage_take()) { return unavailable(r,"Storage busy"); }
    FILE *file=NULL;
    if(want_thumb && photo_thumbnail_path(path,thumb_filename,sizeof(thumb_filename))) {
        file=fopen(thumb_filename,"rb");
        if(file){served_thumb=true;}
    }
    if(!file) { file=fopen(path,"rb"); }
    xSemaphoreGive(s_storage);
    if (!file) { return httpd_resp_send_err(r,HTTPD_404_NOT_FOUND,"Photo not found"); }
    httpd_resp_set_type(r,"image/jpeg");httpd_resp_set_hdr(r,"X-Content-Type-Options","nosniff");
    httpd_resp_set_hdr(r,"X-Photo-Variant",served_thumb?"thumbnail":"original");
    if(served_thumb)httpd_resp_set_hdr(r,"Cache-Control","public, max-age=86400");
    if (download_flag) {
        char header[80];snprintf(header,sizeof(header),"attachment; filename=\"%s\"",id+15);
        httpd_resp_set_hdr(r,"Content-Disposition",header);
    }
    char *buffer=heap_caps_malloc(4096,MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    if (!buffer) {
        xSemaphoreTake(s_storage,portMAX_DELAY);fclose(file);xSemaphoreGive(s_storage);
        return unavailable(r,"Low memory");
    }
    esp_err_t result=ESP_OK;
    for (;;) {
        // Release the card before network sends; capture has priority over a
        // stalled browser. All FAT access is serialized with the application.
        if (xSemaphoreTake(s_storage,pdMS_TO_TICKS(8000))!=pdTRUE) { result=ESP_FAIL;break; }
        size_t n=fread(buffer,1,4096,file);int failed=ferror(file);
        xSemaphoreGive(s_storage);
        if (failed) { result=ESP_FAIL;break; }
        if (!n) { break; }
        result=httpd_resp_send_chunk(r,buffer,n);
        if (result!=ESP_OK) { break; }
        vTaskDelay(1);
    }
    xSemaphoreTake(s_storage,portMAX_DELAY);fclose(file);xSemaphoreGive(s_storage);free(buffer);
    if (result==ESP_OK) { return httpd_resp_send_chunk(r,NULL,0); }
    return result;
}
static esp_err_t preview_handler(httpd_req_t *r)
{
    xSemaphoreTake(s_status_lock,portMAX_DELAY);bool busy=s_status.busy || s_status.page!=UI_LIVE || !s_status.camera;xSemaphoreGive(s_status_lock);
    if (busy) { return unavailable(r,"Live view paused"); }
    size_t capacity=s_preview_capacity;
    uint8_t *copy=heap_caps_malloc(capacity,MALLOC_CAP_8BIT|MALLOC_CAP_SPIRAM);
    if (!copy) { return unavailable(r,"Low memory"); }
    xSemaphoreTake(s_preview_lock,portMAX_DELAY);
    httpd_resp_set_type(r,"image/jpeg");httpd_resp_set_hdr(r,"Cache-Control","no-store");
    size_t size=s_preview_size;
    if (size && size<=capacity) { memcpy(copy,s_preview,size); }
    else { size=0; }
    xSemaphoreGive(s_preview_lock);
    esp_err_t result=size ? httpd_resp_send(r,(const char *)copy,size) : unavailable(r,"Waiting for preview frame");
    free(copy);return result;
}
static esp_err_t screen_handler(httpd_req_t *r)
{
    const size_t capacity=320*240*2;
    uint8_t *pixels=heap_caps_malloc(capacity,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if (!pixels) { return unavailable(r,"Low memory"); }
    size_t bytes=0;int width=0,height=0;
    esp_err_t error=display_snapshot_copy(pixels,capacity,&bytes,&width,&height);
    if (error!=ESP_OK) { free(pixels);return unavailable(r,"LCD mirror unavailable"); }
    char dimension[12];
    httpd_resp_set_type(r,"application/octet-stream");
    httpd_resp_set_hdr(r,"Cache-Control","no-store");
    snprintf(dimension,sizeof(dimension),"%d",width);
    httpd_resp_set_hdr(r,"X-Screen-Width",dimension);
    snprintf(dimension,sizeof(dimension),"%d",height);
    httpd_resp_set_hdr(r,"X-Screen-Height",dimension);
#if CONFIG_CAMERA_LCD_BGR
    httpd_resp_set_hdr(r,"X-Screen-BGR","1");
#else
    httpd_resp_set_hdr(r,"X-Screen-BGR","0");
#endif
#if CONFIG_CAMERA_LCD_INVERT
    httpd_resp_set_hdr(r,"X-Screen-Invert","1");
#else
    httpd_resp_set_hdr(r,"X-Screen-Invert","0");
#endif
#if CONFIG_CAMERA_LCD_MIRROR_X != CONFIG_CAMERA_LCD_ROTATE_180
    httpd_resp_set_hdr(r,"X-Screen-Mirror-X","1");
#else
    httpd_resp_set_hdr(r,"X-Screen-Mirror-X","0");
#endif
#if CONFIG_CAMERA_LCD_MIRROR_Y != CONFIG_CAMERA_LCD_ROTATE_180
    httpd_resp_set_hdr(r,"X-Screen-Mirror-Y","1");
#else
    httpd_resp_set_hdr(r,"X-Screen-Mirror-Y","0");
#endif
    error=httpd_resp_send(r,(const char *)pixels,bytes);
    free(pixels);
    return error;
}
static esp_err_t stream_handler(httpd_req_t *r)
{
    if (!s_active) { return unavailable(r,"Wi-Fi disabled"); }
    httpd_resp_set_type(r,"multipart/x-mixed-replace;boundary=frame");
    httpd_resp_set_hdr(r,"Cache-Control","no-store, no-cache, must-revalidate");
    httpd_resp_set_hdr(r,"Access-Control-Allow-Origin","*");
    uint8_t *copy=heap_caps_malloc(s_preview_capacity,MALLOC_CAP_8BIT|MALLOC_CAP_SPIRAM);
    if (!copy) { return unavailable(r,"Low memory"); }
    esp_err_t result=ESP_OK;
    while (s_active) {
        xSemaphoreTake(s_status_lock,portMAX_DELAY);
        bool running=s_status.page==UI_LIVE && !s_status.busy && s_status.camera;
        xSemaphoreGive(s_status_lock);
        if (!running) { break; }
        xSemaphoreTake(s_preview_done,0);
        s_preview_requested=true;
        if (xSemaphoreTake(s_preview_done,pdMS_TO_TICKS(1200))!=pdTRUE) {
            s_preview_requested=false;
            continue;
        }
        if (xSemaphoreTake(s_preview_lock,pdMS_TO_TICKS(100))!=pdTRUE) { continue; }
        size_t size=s_preview_size;
        if (size) { memcpy(copy,s_preview,size); }
        xSemaphoreGive(s_preview_lock);
        if (size) {
            char part[96];
            int length=snprintf(part,sizeof(part),"--frame\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n",(unsigned)size);
            result=length>0 && length<(int)sizeof(part) ? httpd_resp_send_chunk(r,part,length) : ESP_FAIL;
            if (result==ESP_OK) { result=httpd_resp_send_chunk(r,(const char *)copy,size); }
            if (result==ESP_OK) { result=httpd_resp_send_chunk(r,"\r\n",2); }
        }
        if (result!=ESP_OK) { break; }
        vTaskDelay(1);
    }
    free(copy);
    if (result==ESP_OK) { httpd_resp_send_chunk(r,NULL,0); }
    return result;
}
esp_err_t web_service_init(SemaphoreHandle_t storage_lock, QueueHandle_t key_queue)
{
    s_storage=storage_lock;s_keys=key_queue;
    s_status_lock=xSemaphoreCreateMutex();s_preview_lock=xSemaphoreCreateMutex();s_preview_done=xSemaphoreCreateBinary();
    return s_storage && s_keys && s_status_lock && s_preview_lock && s_preview_done ? ESP_OK : ESP_ERR_NO_MEM;
}
void web_service_publish(const ui_model_t *ui)
{
    xSemaphoreTake(s_status_lock,portMAX_DELAY);s_status=*ui;xSemaphoreGive(s_status_lock);
}
void web_service_preview(const unsigned char *jpeg,size_t size)
{
    if (xSemaphoreTake(s_preview_lock,0)!=pdTRUE) { return; }
    if (!s_active || !s_preview) { xSemaphoreGive(s_preview_lock);return; }
    s_preview_size=size<=s_preview_capacity ? size : 0;
    if (s_preview_size) { memcpy(s_preview,jpeg,size); }
    bool requested=s_preview_requested;
    s_preview_requested=false;xSemaphoreGive(s_preview_lock);
    if (requested) { xSemaphoreGive(s_preview_done); }
}
esp_err_t web_service_wifi(bool enabled)
{
    if (enabled==s_active) { return ESP_OK; }
    if (!enabled) {
        s_active=false;s_preview_requested=false;
        if (s_stream_http) { httpd_stop(s_stream_http);s_stream_http=NULL; }
        if (s_http) { httpd_stop(s_http);s_http=NULL; }
        esp_err_t error=esp_wifi_stop();
        if (s_initialized) { esp_wifi_deinit();s_initialized=false; }
        xSemaphoreTake(s_preview_lock,portMAX_DELAY);
        free(s_preview);s_preview=NULL;s_preview_size=0;
        xSemaphoreGive(s_preview_lock);
        return error;
    }
    static esp_netif_t *netif;
    if (!netif) {
        esp_err_t err=esp_netif_init();if (err!=ESP_OK) { return err; }
        err=esp_event_loop_create_default();if (err!=ESP_OK && err!=ESP_ERR_INVALID_STATE) { return err; }
        netif=esp_netif_create_default_wifi_ap();if (!netif) { return ESP_ERR_NO_MEM; }
    }
    wifi_init_config_t config=WIFI_INIT_CONFIG_DEFAULT();
    esp_err_t error=esp_wifi_init(&config);if (error!=ESP_OK) { return error; }
    s_initialized=true;
    wifi_config_t ap={.ap={.ssid="S3-CAMERA",.ssid_len=9,.password="camera-s3",.channel=1,
        .max_connection=2,.authmode=WIFI_AUTH_WPA2_PSK,.pmf_cfg.required=false}};
    if ((error=esp_wifi_set_storage(WIFI_STORAGE_RAM))!=ESP_OK ||
        (error=esp_wifi_set_mode(WIFI_MODE_AP))!=ESP_OK ||
        (error=esp_wifi_set_config(WIFI_IF_AP,&ap))!=ESP_OK || (error=esp_wifi_start())!=ESP_OK) { goto fail; }
    if (!s_preview) {
        bool psram=heap_caps_get_total_size(MALLOC_CAP_SPIRAM)>0;
        // Bound network copies independently from the 1.5 MiB photo receiver.
        // Oversized preview frames are skipped, never truncated or decoded.
#if CONFIG_CAMERA_PREVIEW_VGA || CONFIG_CAMERA_PREVIEW_HVGA
        s_preview_capacity=psram ? VGA_WEB_PREVIEW_CAPACITY : 24576;
#else
        s_preview_capacity=psram ? 65536 : 24576;
#endif
        s_preview=heap_caps_malloc(s_preview_capacity,MALLOC_CAP_8BIT|(psram?MALLOC_CAP_SPIRAM:MALLOC_CAP_INTERNAL));
        if (!s_preview) { error=ESP_ERR_NO_MEM;goto fail; }
    }
    httpd_config_t http=HTTPD_DEFAULT_CONFIG();http.stack_size=8192;http.max_uri_handlers=10;
    http.max_open_sockets=3;http.lru_purge_enable=true;http.send_wait_timeout=4;http.recv_wait_timeout=4;
    error=httpd_start(&s_http,&http);if (error!=ESP_OK) { goto fail; }
    const httpd_uri_t handlers[]={
        {.uri="/",.method=HTTP_GET,.handler=asset},{.uri="/style.css",.method=HTTP_GET,.handler=asset},
        {.uri="/app.js",.method=HTTP_GET,.handler=asset},{.uri="/api/state",.method=HTTP_GET,.handler=state_handler},
        {.uri="/api/key",.method=HTTP_POST,.handler=key_handler},
        {.uri="/api/photos",.method=HTTP_GET,.handler=photos_handler},{.uri="/api/photo",.method=HTTP_GET,.handler=photo_handler},
        {.uri="/api/preview.jpg",.method=HTTP_GET,.handler=preview_handler},
        {.uri="/api/screen.raw",.method=HTTP_GET,.handler=screen_handler},
    };
    for (unsigned i=0;i<sizeof(handlers)/sizeof(handlers[0]);++i) {
        error=httpd_register_uri_handler(s_http,&handlers[i]);if (error!=ESP_OK) { goto fail; }
    }
    httpd_config_t stream=http;stream.server_port=81;stream.ctrl_port=32770;stream.max_open_sockets=2;
    error=httpd_start(&s_stream_http,&stream);if (error!=ESP_OK) { goto fail; }
    const httpd_uri_t stream_uri={.uri="/api/stream.mjpg",.method=HTTP_GET,.handler=stream_handler};
    error=httpd_register_uri_handler(s_stream_http,&stream_uri);if (error!=ESP_OK) { goto fail; }
    s_active=true;ESP_LOGI(TAG,"Wi-Fi AP S3-CAMERA, password camera-s3, http://192.168.4.1");return ESP_OK;
fail:
    if (s_stream_http) { httpd_stop(s_stream_http);s_stream_http=NULL; }
    if (s_http) { httpd_stop(s_http);s_http=NULL; }
    esp_wifi_stop();esp_wifi_deinit();s_initialized=false;return error;
}
