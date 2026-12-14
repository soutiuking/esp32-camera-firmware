#include "ui_render.h"
#include <stdio.h>

#define BG 0x0863
#define PANEL 0x10c5
#define TEXT 0xef7c
#define MUTED 0x9d14
#define ACCENT 0xbe8e
#define INK 0x1082
#define ERROR 0xfaaa

static void box(const ui_painter_t *p, int x, int y, int w, int h, uint16_t c)
{ p->fill(p->ctx, x, y, w, h, c); }
static void text(const ui_painter_t *p, int x, int y, const char *s, uint16_t c)
{ p->text(p->ctx, x, y, s, c); }

static const char *error_text(int error)
{
    switch (error) {
    case UI_ERR_NO_CARD: return "未检测到存储卡";
    case UI_ERR_FULL: return "存储卡空间不足";
    case UI_ERR_CAMERA: return "摄像头未连接";
    case UI_ERR_WRITE: return "保存失败，请检查卡";
    case UI_ERR_READ: return "照片读取失败";
    case UI_ERR_DELETE: return "删除失败，请检查卡";
    case UI_ERR_PREVIEW: return "预览失败，正在重试";
    default: return "";
    }
}

static void footer(const ui_painter_t *p, const char *a, const char *b, const char *c, const char *d)
{
    box(p, 0, 218, 320, 22, BG);
    const char *labels[4];
    labels[0] = a; labels[1] = b; labels[2] = c; labels[3] = d;
    for (int i = 0; i < 4; ++i) {
        char label[40];
        snprintf(label, sizeof(label), "%d %s", i + 1, labels[i]);
        text(p, (3-i) * 80 + 7, 223, label, i == 3 ? ACCENT : MUTED);
    }
}

static void heading(const ui_painter_t *p, const char *title, const char *sub)
{
    text(p, 16, 40, title, TEXT);
    text(p, 16, 62, sub, MUTED);
}

void ui_render(const ui_model_t *ui, const ui_painter_t *p, uint32_t now)
{
    (void)now;
    bool photo_backdrop = (ui->page == UI_LIVE && ui->camera) ||
                          (ui->page == UI_GALLERY && !ui->loading && ui->card &&
                           ui->photo_count > 0 && ui->error != UI_ERR_READ);
    if (!photo_backdrop) { box(p, 0, 0, 320, 240, BG); }
    box(p, 0, 0, 320, 28, BG);
    const char *page = ui->page == UI_LIVE ? "取景" : ui->page == UI_GALLERY ? "相册" :
                       ui->page == UI_SETTINGS ? "设置" : ui->page == UI_INFO ? "设备" : "功能";
    text(p, 10, 6, page, ACCENT);
    char label[100];
    snprintf(label, sizeof(label), ui->sensor ? "OV%d" : "CAM --", ui->sensor);
    text(p, 54, 6, label, TEXT);
    text(p, 116, 6, ui->card ? "SD" : "无卡", ui->card ? MUTED : ERROR);
    text(p, 158, 6, ui->wifi_active ? "WiFi" : "离线", ui->wifi_active ? ACCENT : MUTED);
    if (ui->battery >= 0) { snprintf(label, sizeof(label), "%d%%", ui->battery); }
    else { snprintf(label, sizeof(label), "BAT --"); }
    text(p, 254, 6, label, MUTED);

    if (ui->page == UI_LIVE) {
        if (ui->camera && ui->grid) {
            box(p, 106, 43, 1, 148, MUTED); box(p, 213, 43, 1, 148, MUTED);
            box(p, 23, 91, 274, 1, MUTED); box(p, 23, 155, 274, 1, MUTED);
        }
        if (!ui->camera) { heading(p, "等待摄像头", "请检查排线与供电"); }
        if(ui->show_osd) {
            int width, height; ui_photo_size(ui, &width, &height);
            box(p, 8, 193, 304, 19, BG);
            snprintf(label, sizeof(label), "%dx%d  Q%d", width, height, ui_jpeg_quality(ui));
            text(p, 12, 194, label, TEXT);
            snprintf(label, sizeof(label), "%d.%d FPS", ui->fps10 / 10, ui->fps10 % 10);
            text(p, 224, 194, label, ACCENT);
        }
        footer(p, "菜单", "相册", "设置", "拍照");
    } else if (ui->page == UI_MENU) {
        heading(p, "选择功能", "用 K2 / K3 移动，K4 确认");
        const char *names[] = {"继续取景", "浏览照片", "拍摄设置", "设备信息"};
        for (int i = 0; i < 4; ++i) {
            int y = 84 + i * 31;
            box(p, 12, y, 296, 26, ui->selected == i ? ACCENT : PANEL);
            text(p, 24, y + 5, names[i], ui->selected == i ? INK : TEXT);
            text(p, 285, y + 5, ">", ui->selected == i ? INK : MUTED);
        }
        footer(p, "返回", "上移", "下移", "确认");
    } else if (ui->page == UI_SETTINGS) {
        snprintf(label, sizeof(label), "设置 %d/%d", ui->selected + 1, UI_SETTINGS_COUNT);
        heading(p, label, ui->settings_error ? "保存失败，设置暂未持久化" : "自动保存，断电后保留");
        const char *names[] = {"照片尺寸", "照片质量", "构图网格", "拍后回看", "WiFi 热点", "LED1 亮度", "LED2 亮度", "取景信息"};
        int first = ui->selected < 4 ? 0 : ui->selected - 3;
        for (int i = 0; i < 4; ++i) {
            int item = first + i, y = 84 + i * 31;
            box(p, 12, y, 296, 26, ui->selected == item ? ACCENT : PANEL);
            uint16_t color = ui->selected == item ? INK : TEXT;
            text(p, 22, y + 5, names[item], color);
            if (item == 0) { int w, h; ui_photo_size(ui, &w, &h); snprintf(label, sizeof(label), "%dx%d", w, h); }
            if (item == 1) { snprintf(label, sizeof(label), "Q%d", ui_jpeg_quality(ui)); }
            if (item == 2) { snprintf(label, sizeof(label), "%s", ui->grid ? "开启" : "关闭"); }
            if (item == 3) { snprintf(label, sizeof(label), "%s", ui->review ? "开启" : "关闭"); }
            if (item == 4) { snprintf(label, sizeof(label), "%s", ui->wifi_error ? "失败" : ui->wifi_active ? "已开启" : ui->wifi ? "启动中" : "关闭"); }
            if (item == 5 || item == 6) { snprintf(label, sizeof(label), "%d%%", item == 5 ? ui->led1_percent : ui->led2_percent); }
            if (item == 7) { snprintf(label, sizeof(label), "%s", ui->show_osd ? "开启" : "关闭"); }
            text(p, 210, y + 5, label, color);
        }
        footer(p, "返回", "上移", "下移", "切换");
    } else if (ui->page == UI_GALLERY) {
        if (ui->loading) {
            heading(p, "正在读取相册", "请稍候");
        } else if (ui->photo_count > 0 && ui->card) {
            box(p, 0, 180, 320, 38, BG);
            snprintf(label, sizeof(label), "S%06lu / IMG %06lu", (unsigned long)ui->photo.session, (unsigned long)ui->photo.number);
            text(p, 10, 182, label, TEXT);
            snprintf(label, sizeof(label), "%dx%d", ui->photo.width, ui->photo.height);
            text(p, 10, 200, label, MUTED);
            snprintf(label, sizeof(label), "%d / %d", ui->photo_index + 1, ui->photo_count);
            text(p, 242, 200, label, ACCENT);
        } else {
            heading(p, ui->card ? "还没有照片" : "请插入存储卡", "返回取景，按 K4 拍下第一张");
        }
        if (ui->loading) { footer(p, "返回", "", "", "取景"); }
        else { footer(p, "返回", "上一张", "下一张", ui->card && ui->photo_count>0 ? "删除" : "取景"); }
    } else {
        heading(p, "相机开发板", "ST7789 / 320 x 240 横屏");
        text(p, 16, 92, ui->profile == 1 ? "N16R2  2MB PSRAM" : "N16R8  8MB PSRAM", TEXT);
        text(p, 16, 116, ui->wifi_active ? "热点: S3-CAMERA" : "WiFi 已关闭", ACCENT);
        text(p, 16, 140, ui->wifi_active ? "密码: camera-s3" : "设置中可开启 WiFi", MUTED);
        text(p, 16, 164, ui->wifi_active ? "192.168.4.1" : "K4 拍照 / 确认", TEXT);
        text(p, 16, 188, "拍摄与预览参数独立", MUTED);
        footer(p, "返回", "", "", "取景");
    }
    if(ui->page==UI_GALLERY && ui->selected==1 && !ui->busy && !ui->loading) {
        box(p,16,78,288,86,BG);
        text(p,30,90,"删除当前照片？",ERROR);
        text(p,30,116,"K4 确认删除，K1 取消",TEXT);
        text(p,30,140,"删除后无法恢复",MUTED);
    } else if (!ui->loading && (ui->busy || ui->notice || ui->error)) {
        uint16_t color = ui->error ? ERROR : ACCENT;
        box(p, 25, 98, 270, 48, BG);
        box(p, 25, 98, 4, 48, color);
        const char *message = ui->busy ? (ui->page==UI_GALLERY?"正在删除，请稍候":"正在保存，请稍候") : ui->error ? error_text(ui->error) : ui->notice==3?"照片已删除":"照片已保存";
        text(p, 44, 115, message, color);
    }
}
