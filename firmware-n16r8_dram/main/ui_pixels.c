#include "ui_pixels.h"
#include "ui_render.h"
#include "ui_font_data.h"
#include <string.h>

typedef struct { int first_y, height; uint16_t *pixels; uint8_t *mask; } region_t;

static void fill(void *context, int x, int y, int width, int height, uint16_t color)
{
    region_t *r = context;
    int x0 = x < 0 ? 0 : x, x1 = x + width > 320 ? 320 : x + width;
    int y0 = y < r->first_y ? r->first_y : y;
    int y1 = y + height > r->first_y + r->height ? r->first_y + r->height : y + height;
    for (int row = y0; row < y1; ++row) {
        for (int col = x0; col < x1; ++col) {
            int offset = (row - r->first_y) * 320 + col;
            r->pixels[offset] = color;
            r->mask[offset] = 1;
        }
    }
}

static uint32_t next_codepoint(const unsigned char **input)
{
    const unsigned char *p = *input;
    uint32_t code = *p++;
    if ((code & 0xe0) == 0xc0 && *p) { code = ((code & 31) << 6) | (*p++ & 63); }
    else if ((code & 0xf0) == 0xe0 && p[0] && p[1]) {
        code = ((code & 15) << 12) | ((p[0] & 63) << 6) | (p[1] & 63); p += 2;
    }
    *input = p;
    return code;
}

static const ui_glyph_t *glyph(uint32_t code)
{
    unsigned low = 0, high = UI_GLYPH_COUNT;
    while (low < high) {
        unsigned mid = (low + high) / 2;
        if (UI_GLYPHS[mid].code < code) { low = mid + 1; } else { high = mid; }
    }
    return low < UI_GLYPH_COUNT && UI_GLYPHS[low].code == code ? &UI_GLYPHS[low] : NULL;
}

static void draw_text(void *context, int x, int y, const char *value, uint16_t color)
{
    region_t *r = context;
    if (y + 16 <= r->first_y || y >= r->first_y + r->height) { return; }
    const unsigned char *p = (const unsigned char *)value;
    while (*p && x < 320) {
        uint32_t code = next_codepoint(&p);
        const ui_glyph_t *g = glyph(code);
        if (g) {
            for (int row = 0; row < 16; ++row) {
                if (y + row < r->first_y || y + row >= r->first_y + r->height) { continue; }
                for (int col = 0; col < g->width; ++col) {
                    if (g->rows[row] & (1U << col)) { fill(context, x + col, y + row, 1, 1, color); }
                }
            }
        }
        x += code < 128 ? 8 : 14;
    }
}

void ui_render_region(const ui_model_t *ui, uint32_t now, int first_y, int height,
                       uint16_t *pixels, uint8_t *mask)
{
    region_t region;
    region.first_y = first_y; region.height = height; region.pixels = pixels; region.mask = mask;
    memset(mask, 0, (size_t)height * 320);
    ui_painter_t painter;
    painter.ctx = &region; painter.fill = fill; painter.text = draw_text;
    ui_render(ui, &painter, now);
}
