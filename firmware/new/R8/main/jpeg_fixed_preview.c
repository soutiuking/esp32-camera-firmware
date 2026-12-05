#include "jpeg_fixed_preview.h"
#include "sdkconfig.h"
#if CONFIG_CAMERA_FAST_JPEG_PREVIEW
#include "tjpgd.h"
#include "fixed_preview.h"
#include <string.h>
#include "esp_heap_caps.h"
#include <assert.h>

#if JD_FORMAT != 1 || JD_FASTDECODE != 2
#error "Fixed preview requires RGB565 and table Huffman decoding"
#endif

typedef struct {
    uint16_t rows[17*640]; // VGA MCU row + halo; QVGA uses a 320-pixel stride.
    uint16_t source_x[240],source_y[320];
    uint8_t fraction_x[240],fraction_y[320];
    uint8_t blend5[4][32*32],blend6[4][64*64];
} filter_t;
static filter_t *s_filter;

static esp_err_t prepare_filter(void)
{
    if(s_filter)return ESP_OK;
    s_filter=heap_caps_malloc(sizeof(*s_filter),MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    if(!s_filter)return ESP_ERR_NO_MEM;
    for(unsigned f=0;f<4;++f) {
        for(unsigned a=0;a<64;++a)for(unsigned b=0;b<64;++b) {
            s_filter->blend6[f][a*64+b]=(a*(4-f)+b*f+2)/4;
            if(a<32 && b<32)s_filter->blend5[f][a*32+b]=(a*(4-f)+b*f+2)/4;
        }
    }
    for(unsigned y=0;y<240;++y){unsigned q=280+y*3;s_filter->source_x[y]=q/4;s_filter->fraction_x[y]=q%4;}
    for(unsigned x=0;x<320;++x){int q=956-(int)x*3;if(q<0)q=0;s_filter->source_y[x]=q/4;s_filter->fraction_y[x]=q%4;}
    return ESP_OK;
}

esp_err_t jpeg_fixed_preview_init(void)
{
#if CONFIG_CAMERA_PREVIEW_HVGA
    // Native crop/rotation does not need 43 KiB of scaling tables/rows.
    return ESP_OK;
#else
    return prepare_filter();
#endif
}

static inline uint16_t blend_pixel(uint16_t a,uint16_t b,unsigned f)
{
    if(!f)return a;
    unsigned red=s_filter->blend5[f][(a>>11)*32+(b>>11)];
    unsigned green=s_filter->blend6[f][((a>>5)&63)*64+((b>>5)&63)];
    unsigned blue=s_filter->blend5[f][(a&31)*32+(b&31)];
    return (red<<11)|(green<<5)|blue;
}

typedef struct {const uint8_t *jpeg;size_t size,offset;uint8_t *target;} fixed_context_t;
static size_t read_fixed(JDEC *decoder,uint8_t *buffer,size_t requested)
{
    fixed_context_t *ctx=decoder->device;
    size_t available=ctx->size-ctx->offset;
    size_t take=requested<available?requested:available;
    if(buffer)memcpy(buffer,ctx->jpeg+ctx->offset,take);
    ctx->offset+=take;return take;
}
static int draw_hvga(JDEC *decoder,void *bitmap,JRECT *rect)
{
    fixed_context_t *ctx=decoder->device;
    const uint16_t *pixels=bitmap;
    unsigned width=rect->right-rect->left+1,height=rect->bottom-rect->top+1;
    if(width>16 || height>16)return 0;
    unsigned first=rect->left<120?120:rect->left;
    unsigned last=rect->right<359?rect->right:359;
    if(first>last)return 1;
    // A 240x320 center crop maps 1:1 to the 320x240 LCD. Process one
    // output row at a time; transpose reads stay in the decoder's internal MCU.
    for(unsigned sx=first;sx<=last;++sx) {
        uint8_t *out=ctx->target+((sx-120)*320+319-rect->bottom)*2;
        const uint16_t *in=pixels+(height-1)*width+sx-rect->left;
        for(unsigned i=0;i<height;++i) {
            uint16_t color=*in;
            *out++=color>>8;*out++=color;
            if(i+1<height)in-=width;
        }
    }
    return 1;
}
// Exact 3:2 area reduction in RGB565. A destination pixel covers 1.5 x 1.5
// source pixels: integer overlap weights are 2:1 or 1:2 on each axis.
static inline uint16_t area_pixel(const uint16_t *upper,unsigned horizontal,unsigned vertical)
{
    const uint16_t *lower=upper-640;
    unsigned a=horizontal*vertical,b=(3-horizontal)*vertical;
    unsigned c=horizontal*(3-vertical),d=(3-horizontal)*(3-vertical);
    unsigned red=((upper[0]>>11)*a+(upper[1]>>11)*b+(lower[0]>>11)*c+(lower[1]>>11)*d+4)/9;
    unsigned green=(((upper[0]>>5)&63)*a+((upper[1]>>5)&63)*b+((lower[0]>>5)&63)*c+((lower[1]>>5)&63)*d+4)/9;
    unsigned blue=((upper[0]&31)*a+(upper[1]&31)*b+(lower[0]&31)*c+(lower[1]&31)*d+4)/9;
    return (red<<11)|(green<<5)|blue;
}
static int draw_vga(JDEC *decoder,void *bitmap,JRECT *rect)
{
    fixed_context_t *ctx=decoder->device;
    unsigned width=rect->right-rect->left+1,height=rect->bottom-rect->top+1;
    if(width>16 || height>16)return 0;
    const uint16_t *pixels=bitmap;
    for(unsigned y=0;y<height;++y)
        memcpy(s_filter->rows+(y+1)*640+rect->left,pixels+y*width,width*2);
    if(rect->right!=639)return 1;
    unsigned x0=0,x1=320;
    while(x0<320 && 479-x0*3/2>rect->bottom)++x0;
    while(x1>x0 && 479-(x1-1)*3/2<rect->top)--x1;
    // Keep the existing clockwise mapping and centered field of view.
    // Source crop [140,500) x [0,480) becomes the full 320 x 240 LCD.
    for(unsigned y=0;y<240;++y) {
        unsigned sx=140+y*3/2,horizontal=(y&1)?1:2;
        for(unsigned x=x0;x<x1;++x) {
            unsigned row=480-x*3/2-rect->top;
            assert(row>=1 && row<=height);
            uint16_t color=area_pixel(s_filter->rows+row*640+sx,horizontal,(x&1)?1:2);
            size_t target=(y*320+x)*2;
            ctx->target[target]=color>>8;ctx->target[target+1]=color;
        }
    }
    memcpy(s_filter->rows,s_filter->rows+height*640,640*2);
    return 1;
}
static int draw_fixed(JDEC *decoder,void *bitmap,JRECT *rect)
{
    fixed_context_t *ctx=decoder->device;
    unsigned width=rect->right-rect->left+1,height=rect->bottom-rect->top+1;
    if(width>16 || height>16)return 0;
    const uint16_t *pixels=bitmap;
    // Each MCU row is emitted left to right; retain its final line as the
    // interpolation halo for the next row. Filter reads stay in internal RAM.
    for(unsigned y=0;y<height;++y)memcpy(s_filter->rows+(y+1)*320+rect->left,pixels+y*width,width*2);
    if(rect->right!=319)return 1;
    unsigned first=rect->top?rect->top-1:0;
    unsigned last=rect->bottom==239?239:rect->bottom-1;
    unsigned x0=0,x1=320;
    while(x0<320 && s_filter->source_y[x0]>last)++x0;
    while(x1>x0 && s_filter->source_y[x1-1]<first)--x1;
    for(unsigned x=x0;x<x1;++x) {
        unsigned row=s_filter->source_y[x]+1-rect->top;
        assert(row<=16 && (!s_filter->fraction_y[x] || row<16));
    }
    for(unsigned by=0;by<240;by+=16) {
        for(unsigned bx=x0;bx<x1;bx+=16) {
            unsigned end=bx+16<x1?bx+16:x1;
            for(unsigned y=by;y<by+16;++y) {
                unsigned sx=s_filter->source_x[y],fx=s_filter->fraction_x[y];
                for(unsigned x=bx;x<end;++x) {
                    unsigned row=s_filter->source_y[x]+1-rect->top,fy=s_filter->fraction_y[x];
                    const uint16_t *a=s_filter->rows+row*320+sx;
                    uint16_t color=blend_pixel(a[0],a[1],fx);
                    if(fy){const uint16_t *b=a+320;color=blend_pixel(color,blend_pixel(b[0],b[1],fx),fy);}
                    size_t target=(y*320+x)*2;ctx->target[target]=color>>8;ctx->target[target+1]=color;
                }
            }
        }
    }
    memcpy(s_filter->rows,s_filter->rows+height*320,320*2);
    return 1;
}
esp_err_t jpeg_fixed_preview_decode(const uint8_t *jpeg,size_t size,uint8_t *target,
                                     size_t capacity,void *workspace,size_t workspace_size)
{
    if(!jpeg || size<4 || !target || capacity<320*240*2 || !workspace)return ESP_ERR_INVALID_ARG;
    fixed_context_t ctx;
    ctx.jpeg=jpeg;ctx.size=size;ctx.offset=0;ctx.target=target;
    JDEC decoder;
    if(jd_prepare(&decoder,read_fixed,workspace,workspace_size,&ctx)!=JDR_OK)return ESP_FAIL;
    if(decoder.width==480 && decoder.height==320)
        return jd_decomp(&decoder,draw_hvga,0)==JDR_OK?ESP_OK:ESP_FAIL;
    esp_err_t error=prepare_filter();
    if(error!=ESP_OK)return error;
    if(decoder.width==640 && decoder.height==480)
        return jd_decomp(&decoder,draw_vga,0)==JDR_OK?ESP_OK:ESP_FAIL;
    if(decoder.width!=320 || decoder.height!=240)return ESP_ERR_INVALID_SIZE;
    return jd_decomp(&decoder,draw_fixed,0)==JDR_OK?ESP_OK:ESP_FAIL;
}
#endif
