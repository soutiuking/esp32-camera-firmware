#include "ui_render.h"
#include <stdio.h>

#define BG 0x0000
#define PANEL 0x1082
#define TEXT 0xffff
#define MUTED 0xbdf7
#define ACCENT 0xffe0
#define ERROR 0xfbc0

static void box(const ui_painter_t *p,int x,int y,int w,int h,uint16_t c)
{ p->fill(p->ctx,x,y,w,h,c); }
static void text(const ui_painter_t *p,int x,int y,const char *s,uint16_t c)
{ p->text(p->ctx,x,y,s,c); }
static int text_width(const char *s)
{
    int width=0;
    while (*s) {
        unsigned char c=(unsigned char)*s++;
        if (c<128) { width+=8; }
        else if ((c&0xc0)!=0x80) { width+=14; }
    }
    return width;
}
static void footer(const ui_painter_t *p,const char *a,const char *b,const char *c,const char *d)
{
    const char *labels[4];labels[0]=a;labels[1]=b;labels[2]=c;labels[3]=d;
    box(p,0,112,160,16,BG);
    for (int i=0;i<4;++i) {
        if (!labels[i][0]) { continue; }
        char value[24];snprintf(value,sizeof(value),"%d%s",i+1,labels[i]);
        text(p,i*40+2,112,value,i==3?ACCENT:MUTED);
    }
}
static const char *error_text(int error)
{
    switch (error) {
    case UI_ERR_NO_CARD:return "请插入存储卡";
    case UI_ERR_FULL:return "存储卡已满";
    case UI_ERR_CAMERA:return "摄像头未连接";
    case UI_ERR_WRITE:return "照片保存失败";
    case UI_ERR_READ:return "照片读取失败";
    case UI_ERR_DELETE:return "照片删除失败";
    case UI_ERR_PREVIEW:return "预览失败重试";
    default:return "";
    }
}

void ui_render_small(const ui_model_t *ui,const ui_painter_t *p,uint32_t now)
{
    (void)now;
    bool backdrop=(ui->page==UI_LIVE && ui->camera) ||
        (ui->page==UI_GALLERY && !ui->loading && ui->card && ui->photo_count>0 && ui->error!=UI_ERR_READ);
    if (!backdrop) { box(p,0,0,160,128,BG); }
    box(p,0,0,160,20,BG);
    const char *page=ui->page==UI_LIVE?"取景":ui->page==UI_GALLERY?"相册":
        ui->page==UI_SETTINGS?"设置":ui->page==UI_INFO?"设备":"功能";
    text(p,2,2,page,ACCENT);
    char value[96];
    if (ui->page==UI_SETTINGS) { snprintf(value,sizeof(value),"%d/%d",ui->selected+1,UI_SETTINGS_COUNT); }
    else if(ui->sensor) { snprintf(value,sizeof(value),"OV%d",ui->sensor); }
    else { snprintf(value,sizeof(value),"CAM --"); }
    text(p,34,2,value,TEXT);
    text(p,88,2,ui->card?"SD":"无卡",ui->card?MUTED:ERROR);
    text(p,120,2,ui->wifi_active?"WiFi":"OFF",ui->wifi_active?ACCENT:MUTED);

    if (ui->page==UI_LIVE) {
        if (ui->camera && ui->grid) {
            box(p,53,20,1,71,MUTED);box(p,106,20,1,71,MUTED);
            box(p,0,44,160,1,MUTED);box(p,0,68,160,1,MUTED);
        }
        if (!ui->camera) {
            text(p,10,36,"等待摄像头",TEXT);text(p,10,58,"检查排线供电",MUTED);
        }
        if(ui->show_osd) {
            int w,h;ui_photo_size(ui,&w,&h);
            box(p,0,92,160,20,BG);
            snprintf(value,sizeof(value),"%dx%d",w,h);text(p,2,94,value,TEXT);
            snprintf(value,sizeof(value),"Q%d",ui_jpeg_quality(ui));text(p,76,94,value,MUTED);
            snprintf(value,sizeof(value),"%d.%d",ui->fps10/10,ui->fps10%10);text(p,112,94,value,ACCENT);
        }
        footer(p,"菜单","相册","设置","拍照");
    } else if (ui->page==UI_MENU) {
        const char *names[]={"继续取景","浏览照片","拍摄设置","设备信息"};
        for (int i=0;i<4;++i) {
            int y=24+i*22;box(p,2,y,156,20,ui->selected==i?ACCENT:PANEL);
            text(p,8,y+2,names[i],ui->selected==i?BG:TEXT);
            text(p,146,y+2,">",ui->selected==i?BG:MUTED);
        }
        footer(p,"返回","上移","下移","确认");
    } else if (ui->page==UI_SETTINGS) {
        const char *names[]={"照片尺寸","照片质量","构图网格","拍后回看","WiFi热点","LED1亮度","LED2亮度","取景信息"};
        int first=ui->selected<4?0:ui->selected-3;
        for (int i=0;i<4;++i) {
            int item=first+i,y=24+i*22;
            bool selected=item==ui->selected;
            box(p,2,y,156,20,selected?ACCENT:PANEL);
            uint16_t color=selected?BG:TEXT;
            text(p,6,y+2,names[item],color);
            if (item==0) { int w,h;ui_photo_size(ui,&w,&h);snprintf(value,sizeof(value),"%dx%d",w,h); }
            if (item==1) { snprintf(value,sizeof(value),"Q%d",ui_jpeg_quality(ui)); }
            if (item==2) { snprintf(value,sizeof(value),"%s",ui->grid?"开启":"关闭"); }
            if (item==3) { snprintf(value,sizeof(value),"%s",ui->review?"开启":"关闭"); }
            if (item==4) { snprintf(value,sizeof(value),"%s",ui->wifi_error?"失败":ui->wifi_active?"开启":"关闭"); }
            if (item==5 || item==6) { snprintf(value,sizeof(value),"%d%%",item==5?ui->led1_percent:ui->led2_percent); }
            if (item==7) { snprintf(value,sizeof(value),"%s",ui->show_osd?"开启":"关闭"); }
            text(p,154-text_width(value),y+2,value,color);
        }
        footer(p,"返回","上移","下移","切换");
        if (ui->settings_error) { box(p,2,90,156,20,ERROR);text(p,8,92,"设置保存失败",BG); }
    } else if (ui->page==UI_GALLERY) {
        if (ui->loading) {
            text(p,10,44,"正在读取相册",TEXT);
        } else if (ui->card && ui->photo_count>0) {
            box(p,0,76,160,36,BG);
            snprintf(value,sizeof(value),"S%06lu/%06lu",(unsigned long)ui->photo.session,(unsigned long)ui->photo.number);
            text(p,2,77,value,TEXT);
            snprintf(value,sizeof(value),"%dx%d",ui->photo.width,ui->photo.height);text(p,2,95,value,MUTED);
            snprintf(value,sizeof(value),"%d/%d",ui->photo_index+1,ui->photo_count);text(p,158-text_width(value),95,value,ACCENT);
        } else { text(p,10,44,ui->card?"还没有照片":"请插入存储卡",TEXT); }
        if (ui->loading) { footer(p,"返回","","","取景"); }
        else { footer(p,"返回","上张","下张",ui->card && ui->photo_count>0?"删除":"取景"); }
    } else {
        text(p,4,24,"ST7735 160x128",TEXT);
        text(p,4,44,ui->wifi_active?"S3-CAMERA":"WiFi已关闭",ACCENT);
        text(p,4,64,ui->wifi_active?"PW:camera-s3":"设置中开启热点",TEXT);
        text(p,4,84,ui->wifi_active?"192.168.4.1":"K4返回取景",MUTED);
        footer(p,"返回","","","取景");
    }
    if(ui->page==UI_GALLERY && ui->selected==1 && !ui->busy && !ui->loading) {
        box(p,2,32,156,70,BG);
        text(p,8,36,"删除当前照片？",ERROR);
        text(p,8,58,"K4确认 K1取消",TEXT);
        text(p,8,80,"删除无法恢复",MUTED);
    } else if (!ui->loading && (ui->busy || ui->notice || ui->error)) {
        uint16_t c=ui->error?ERROR:ACCENT;
        box(p,2,48,156,30,BG);box(p,2,48,3,30,c);
        const char *message=ui->busy?(ui->page==UI_GALLERY?"正在删除":"正在保存"):ui->error?error_text(ui->error):ui->notice==3?"照片已删除":"照片已保存";
        text(p,10,55,message,c);
    }
}
