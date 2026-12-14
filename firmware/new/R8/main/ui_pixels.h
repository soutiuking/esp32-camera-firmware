#pragma once
#include "ui_model.h"
#include "ui_render.h"

typedef void (*ui_region_paint_fn)(const ui_painter_t *painter, void *context);
// Reuse the font/clipping painter for independent diagnostic screens.
void ui_paint_region(int width,int first_y,int height,uint16_t *pixels,uint8_t *mask,
                     ui_region_paint_fn paint,void *context);

// RGB565 in host byte order. Mask=0 preserves the camera/photo underneath.
// Calling on 4 rows at a time needs 3840 bytes instead of a full framebuffer.
void ui_render_region(const ui_model_t *ui, uint32_t now, int first_y, int height,
                       uint16_t *pixels, uint8_t *mask);
// Native 160x128 LCD layout, same 14x16 CJK / 8x16 ASCII glyphs without scaling.
void ui_render_small_region(const ui_model_t *ui, uint32_t now, int first_y, int height,
                             uint16_t *pixels, uint8_t *mask);
void ui_render_startup_region(bool compact,const char *stage,int first_y,int height,
                               uint16_t *pixels,uint8_t *mask);
