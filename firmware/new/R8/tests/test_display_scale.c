#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "display_scale.h"

static unsigned char source[320*240*2],expected[160*128*2],actual[160*128*2];
static unsigned char tile[4096],packed[4096];
static void region(int x,int y,int w,int h)
{
    for (int row=0;row<h;++row) { memcpy(tile+row*w*2,source+((y+row)*320+x)*2,w*2); }
    display_scaled_region_t r;
    if (!display_scale_region(x,y,w,h,&r)) { return; }
    size_t bytes=display_scale_pack(tile,w,&r,packed);
    assert(bytes==(size_t)r.width*r.height*2 && bytes<=sizeof(packed));
    assert(r.x>=0 && r.y>=4 && r.x+r.width<=160 && r.y+r.height<=124);
    for (int row=0;row<r.height;++row) {
        memcpy(actual+((r.y+row)*160+r.x)*2,packed+row*r.width*2,r.width*2);
    }
}
int main(void)
{
    for (int y=0;y<240;++y) for (int x=0;x<320;++x) {
        unsigned value=(y*997+x*37)&65535;
        source[(y*320+x)*2]=value>>8;source[(y*320+x)*2+1]=value;
    }
    for (int y=0;y<120;++y) for (int x=0;x<160;++x) {
        memcpy(expected+((y+4)*160+x)*2,source+((y*2)*320+x*2)*2,2);
    }
    // Actual decoder MCU tiles, partial edge tiles and four-row UI transfers.
    const int widths[]={16,13,31,320};
    const int heights[]={16,7,5,4};
    for (int mode=0;mode<4;++mode) {
        memset(actual,0,sizeof(actual));
        int tw=widths[mode],th=heights[mode];
        for (int y=0;y<240;y+=th) for (int x=0;x<320;x+=tw) {
            region(x,y,320-x<tw?320-x:tw,240-y<th?240-y:th);
        }
        assert(!memcmp(actual,expected,sizeof(actual)));
    }
    // Isolated narrow UI updates must change only the selected even pixels.
    memset(actual,0,sizeof(actual));region(3,5,17,9);
    for (int y=0;y<128;++y) for (int x=0;x<160;++x) {
        int active=x*2>=3 && x*2<20 && (y-4)*2>=5 && (y-4)*2<14;
        unsigned pos=(y*160+x)*2;
        assert(actual[pos]==(active?expected[pos]:0));
        assert(actual[pos+1]==(active?expected[pos+1]:0));
    }
    puts("PASS: 320x240 to 160x120, 4px letterbox, MCU/UI tile parity, odd edges and sparse updates");
    return 0;
}
