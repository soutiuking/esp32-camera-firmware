#pragma once
#include <stdint.h>
#include <stdbool.h>

enum { FIXED_PREVIEW_DEGREES=270,FIXED_PHOTO_TURNS=3 };

// Fixed sensor mount + 180-degree panel mount. Center crop source x=70..249
// and map it clockwise to the logical LCD. Scale 4/3 using integer copies.
// Both inputs are MCU-sized, so transpose reads stay in internal decoder RAM.
static inline void fixed_preview_blit(uint8_t *target,const uint8_t *source,
                                      unsigned left,unsigned top,unsigned width,unsigned height,
                                      bool little_endian)
{
    unsigned start=left<70?70:left,end=left+width>250?250:left+width;
    unsigned bottom=top+height>240?240:top+height;
    if(start>=end || top>=bottom)return;
    for(unsigned sy=top;sy<bottom;++sy) {
        unsigned distance=239-sy;
        unsigned x0=(distance*4+2)/3,x1=((distance+1)*4+2)/3;
        for(unsigned sx=start;sx<end;++sx) {
            unsigned row=sx-70;
            unsigned y0=(row*4+2)/3,y1=((row+1)*4+2)/3;
            const uint8_t *pixel=source+((sy-top)*width+sx-left)*2;
            uint16_t packed=(uint16_t)pixel[little_endian?1:0]|((uint16_t)pixel[little_endian?0:1]<<8);
            for(unsigned y=y0;y<y1;++y) {
                uint16_t *out=(uint16_t *)target+y*320+x0;
                out[0]=packed;
                if(x1>x0+1)out[1]=packed;
            }
        }
    }
}
