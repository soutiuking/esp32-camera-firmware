#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    int x, y, width, height;
    int source_x, source_y;
} display_scaled_region_t;

// Global even-coordinate sampling keeps independently drawn JPEG/UI tiles aligned.
static inline bool display_scale_region(int x, int y, int w, int h, display_scaled_region_t *r)
{
    int left=(x+1)/2,top=(y+1)/2;
    r->x=left;r->y=top+4;
    r->width=(x+w+1)/2-left;r->height=(y+h+1)/2-top;
    r->source_x=left*2-x;r->source_y=top*2-y;
    return r->width>0 && r->height>0;
}

static inline size_t display_scale_pack(const uint8_t *source, int stride,
                                        const display_scaled_region_t *r,uint8_t *output)
{
    for (int y=0;y<r->height;++y) {
        for (int x=0;x<r->width;++x) {
            size_t src=((r->source_y+y*2)*stride+r->source_x+x*2)*2;
            size_t dst=(y*r->width+x)*2;
            output[dst]=source[src];output[dst+1]=source[src+1];
        }
    }
    return (size_t)r->width*r->height*2;
}
