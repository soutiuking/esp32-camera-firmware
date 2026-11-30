#pragma once
#include "ui_model.h"

typedef struct {
    void *ctx;
    void (*fill)(void *ctx, int x, int y, int width, int height, uint16_t color);
    void (*text)(void *ctx, int x, int y, const char *text, uint16_t color);
} ui_painter_t;

// Uses only a clipping painter; never allocates a frame buffer.
void ui_render(const ui_model_t *ui, const ui_painter_t *painter, uint32_t now);
void ui_render_small(const ui_model_t *ui, const ui_painter_t *painter, uint32_t now);
