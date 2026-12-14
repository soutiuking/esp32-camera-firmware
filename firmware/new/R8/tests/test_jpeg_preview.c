/* Exercise the real decoder callbacks with deterministic ROM/display stubs. */
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "jpeg_preview.c"

static unsigned test_width, test_height, calls, fail_at;
static unsigned expected_turn=3,transforms;
static bool composing;
static unsigned begins,ends,presents;
static uint8_t staged[320*240*2];
uint8_t *display_frame_buffer(size_t *capacity) {
    *capacity=composing?sizeof(staged):0;return composing?staged:NULL;
}
esp_err_t display_frame_begin(void) { assert(!composing);composing=true;++begins;return ESP_OK; }
esp_err_t display_frame_end(bool present) { assert(composing);composing=false;++ends;presents+=present;return ESP_OK; }
esp_err_t display_frame_transform_image(unsigned turns,int x,int y,int w,int h) {
    assert(turns==expected_turn && x>=0 && y>=0 && w>0 && h>0);
    assert(x+w<=320 && y+h<=240);++transforms;return ESP_OK;
}
static unsigned char screen[320*240*2];
static unsigned color_at(unsigned x,unsigned y)
{
    unsigned r=(x*17+y*3)&255,g=(x*5+y*11)&255,b=(x*7+y*19)&255;
    return ((r&248)<<8)|((g&252)<<3)|(b>>3);
}
void *heap_caps_malloc(size_t size,unsigned caps) { (void)caps;return malloc(size); }
esp_err_t display_draw(int x,int y,int w,int h,const void *data)
{
    assert(x>=0 && y>=0 && w>0 && h>0 && x+w<=320 && y+h<=240);
    assert(w*h*2<=4096);
    if (++calls==fail_at) { return ESP_FAIL; }
    for (int row=0;row<h;++row) {
        memcpy(screen+((y+row)*320+x)*2,(const unsigned char *)data+row*w*2,w*2);
    }
    return ESP_OK;
}
esp_err_t display_draw_native(int x,int y,int w,int h,const void *data)
{
    assert(x>=0 && y>=4 && w>0 && h>0 && x+w<=160 && y+h<=124);
    assert(w*h*2<=4096);
    if (++calls==fail_at) { return ESP_FAIL; }
    const unsigned char *src=data;
    for(int row=0;row<h;++row)for(int col=0;col<w;++col){
        unsigned value=(unsigned)src[(row*w+col)*2]<<8|src[(row*w+col)*2+1];
        for(int dy=0;dy<2;++dy)for(int dx=0;dx<2;++dx){
            size_t pos=(((y-4+row)*2+dy)*320+(x+col)*2+dx)*2;
            screen[pos]=value>>8;screen[pos+1]=value;
        }
    }
    return ESP_OK;
}
JRESULT jd_prepare(JDEC *jd,UINT (*reader)(JDEC *,BYTE *,UINT),void *work,UINT size,void *ctx)
{
    (void)reader;(void)work;(void)size;
    jd->device=ctx;jd->width=test_width;jd->height=test_height;return JDR_OK;
}
JRESULT jd_decomp(JDEC *jd,UINT (*output)(JDEC *,void *,JRECT *),BYTE scale)
{
    unsigned w=jd->width>>scale,h=jd->height>>scale,step=16>>scale;
    BYTE rgb[16*16*3];
    for (unsigned y=0;y<h;y+=step) for (unsigned x=0;x<w;x+=step) {
        unsigned tw=w-x<step?w-x:step,th=h-y<step?h-y:step;
        for (unsigned row=0;row<th;++row) for (unsigned col=0;col<tw;++col) {
            unsigned pos=(row*tw+col)*3,px=x+col,py=y+row;
            rgb[pos]=(px*17+py*3)&255;rgb[pos+1]=(px*5+py*11)&255;rgb[pos+2]=(px*7+py*19)&255;
        }
        JRECT rect;
        rect.left=x;rect.right=x+tw-1;rect.top=y;rect.bottom=y+th-1;
        if (!output(jd,rgb,&rect)) { return 1; }
    }
    return JDR_OK;
}
static void check(unsigned w,unsigned h,unsigned factor,int ox,int oy)
{
    for (int y=0;y<240;++y) for (int x=0;x<320;++x) {
        unsigned expected=0;
        if (x>=ox && x<ox+(int)(w*factor) && y>=oy && y<oy+(int)(h*factor)) {
            expected=color_at((x-ox)/factor,(y-oy)/factor);
        }
        unsigned pos=(y*320+x)*2;
        assert(((unsigned)screen[pos]<<8|screen[pos+1])==expected);
    }
}
static void check_native_qvga(void)
{
    for(int y=0;y<240;++y)for(int x=0;x<320;++x){
        unsigned expected=color_at((x/2)*2,(y/2)*2);
        unsigned pos=(y*320+x)*2;
        assert(((unsigned)screen[pos]<<8|screen[pos+1])==expected);
    }
}
int main(int argc,char **argv)
{
    assert(argc==2);assert(jpeg_preview_init()==ESP_OK);
    const unsigned char jpeg[]={255,216,255,217};
    unsigned mw,mh;
#if !CONFIG_CAMERA_LCD_ST7735
    assert(jpeg_preview_memory_draw(jpeg,sizeof(jpeg),&mw,&mh)==ESP_ERR_INVALID_STATE);
#endif
    test_width=640;test_height=480;
    assert(display_frame_begin()==ESP_OK);
    unsigned before_begin=begins,before_end=ends,before_present=presents;
    assert(jpeg_preview_memory_draw(jpeg,sizeof(jpeg),&mw,&mh)==ESP_OK);
    assert(mw==480 && mh==640 && composing);
    assert(begins==before_begin && ends==before_end && presents==before_present);
    /* UI may now draw on this still-open frame before its sole presentation. */
    assert(display_frame_end(true)==ESP_OK && presents==before_present+1);
    before_present=presents;fail_at=calls+2;
    assert(jpeg_preview_memory(jpeg,sizeof(jpeg),&mw,&mh)!=ESP_OK);
    assert(!composing && presents==before_present);fail_at=0;
    for (int fallback=0;fallback<2;++fallback) {
        if (fallback) {
            free(s_band);s_band=NULL;
#if CONFIG_CAMERA_LCD_ST7735
            free(s_native_band);s_native_band=NULL;
#endif
        }
        test_width=320;test_height=240;calls=0;
        assert(jpeg_preview_draw(jpeg,sizeof(jpeg))==ESP_OK);
        if(!fallback){
            if(CONFIG_CAMERA_LCD_ST7735){check_native_qvga();assert(calls==15);}
            else {check(320,240,1,0,0);assert(calls==45);}
        }
        else{check(320,240,1,0,0);assert(calls==300);}
        test_width=160;test_height=120;calls=0;
        assert(jpeg_preview_draw(jpeg,sizeof(jpeg))==ESP_OK);check(160,120,2,0,0);
        test_width=635;test_height=477;calls=0;
        FILE *file=fopen(argv[1],"wb");assert(file);fwrite(jpeg,1,4,file);fclose(file);
        unsigned w,h;
        assert(jpeg_preview_file(argv[1],&w,&h)==ESP_OK);
        assert(w==477 && h==635);check(317,238,1,1,1);
#if !CONFIG_CAMERA_LCD_ST7735
        for(unsigned turn=0;turn<4;++turn) {
            uint8_t prefix[PHOTO_ORIENTATION_PREFIX_BYTES];photo_orientation_prefix(prefix,turn);
            file=fopen(argv[1],"wb");assert(file);
            fwrite(prefix,1,sizeof(prefix),file);fwrite(jpeg+2,1,2,file);fclose(file);
            expected_turn=turn;unsigned before=transforms;
            assert(jpeg_preview_file(argv[1],&w,&h)==ESP_OK);
            assert(transforms==before+1);
            assert(w==((turn&1)?test_height:test_width));
            assert(h==((turn&1)?test_width:test_height));
        }
        file=fopen(argv[1],"wb");assert(file);fwrite(jpeg,1,4,file);fclose(file);
        expected_turn=3;
        assert(jpeg_preview_file(argv[1],&w,&h)==ESP_OK);
        expected_turn=3;
#endif
        test_width=320;test_height=240;calls=0;fail_at=1;
        assert(jpeg_preview_draw(jpeg,sizeof(jpeg))==ESP_FAIL);fail_at=0;
    }
    free(s_workspace);free(s_tile);remove(argv[1]);
    puts("PASS: actual JPEG callbacks, RGB565 bytes, stripes/tiles, 2x preview, partial gallery edges, SPI failure");
    return 0;
}
