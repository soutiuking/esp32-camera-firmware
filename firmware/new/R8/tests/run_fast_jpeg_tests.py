"""Decode real JPEGs through production preview + the installed fast decoder.

Only IDF services and the unused ROM fallback are stubbed. Decoder source,
RGB565 byte order, framebuffer bounds and error propagation are exercised.
"""
from pathlib import Path
import shutil
import subprocess
import tempfile
import numpy as np
from PIL import Image

root=Path(__file__).resolve().parents[1]
component=root/'managed_components/espressif__esp_jpeg'
lcc=Path('E:/matlab-tools/sys/lcc64/lcc64')
with tempfile.TemporaryDirectory(prefix='s3-fast-jpeg-') as directory:
    work=Path(directory)
    for name in ('jpeg_preview.c','photo_orientation.h','fixed_preview.h','jpeg_fixed_preview.c','jpeg_fixed_preview.h'):
        shutil.copy2(root/'main'/name,work/name)
    for name in ('tjpgd.c','tjpgd.h','tjpgdcnf.h'):
        shutil.copy2(component/'tjpgd'/name,work/name)
    # The upstream Windows typedefs assume an old compiler without stdint.h.
    # Use the host's exact-width integers; decoder code remains unchanged.
    p=work/'tjpgd.h';s=p.read_text();a=s.index('#if defined(_WIN32)');b=s.index('#if JD_FASTDECODE >= 1',a)
    p.write_text(s[:a]+'#include <stdint.h>\n\n'+s[b:])
    common='''#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdlib.h>
#include <assert.h>
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_NO_MEM 2
#define ESP_ERR_INVALID_ARG 3
#define ESP_ERR_INVALID_SIZE 4
#define ESP_ERR_INVALID_STATE 5
'''
    headers={
        'esp_err.h':common,
        'jpeg_preview.h':'#include "esp_err.h"\n',
        'esp_system.h':'#include "esp_err.h"\n',
        'esp_rom_caps.h':'',
        'freertos/FreeRTOS.h':'#include "esp_err.h"\n',
        'esp_log.h':'#define ESP_LOGE(...) ((void)0)\n',
        'esp_check.h':'''#include "esp_heap_caps.h"
#define ESP_LOGW(...) ((void)0)
#define ESP_LOGI(...) ((void)0)
#define ESP_RETURN_ON_FALSE(cond,error,tag,...) do {if(!(cond))return error;}while(0)
#define ESP_GOTO_ON_FALSE(cond,error,label,tag,...) do {if(!(cond)){ret=error;goto label;}}while(0)
''',
        'esp_heap_caps.h':'''#pragma once
#include "esp_err.h"
#define MALLOC_CAP_INTERNAL 1
#define MALLOC_CAP_DMA 2
#define MALLOC_CAP_8BIT 4
#define MALLOC_CAP_DEFAULT 0
void *heap_caps_malloc(size_t,unsigned);
''',
        'board.h':'#define BOARD_LCD_WIDTH 320\n#define BOARD_LCD_HEIGHT 240\n',
        'sdkconfig.h':'''#define CONFIG_CAMERA_FAST_JPEG_PREVIEW 1
#define CONFIG_CAMERA_PREVIEW_HVGA 1
#define CONFIG_CAMERA_LCD_ST7735 0
#define CONFIG_JD_SZBUF 1024
#define CONFIG_JD_FORMAT 1
#define CONFIG_JD_USE_SCALE 1
#define CONFIG_JD_TBLCLIP 1
#define CONFIG_JD_FASTDECODE 2
''',
        'display.h':'''#include "esp_err.h"
uint8_t *display_frame_buffer(size_t *);
esp_err_t display_draw(int,int,int,int,const void *);
esp_err_t display_frame_begin(void);
esp_err_t display_frame_end(bool);
esp_err_t display_frame_transform_image(unsigned,int,int,int,int);
''',
        'esp32s3/rom/tjpgd.h':'''typedef unsigned UINT;
typedef unsigned char BYTE;
typedef int JRESULT;
#define JDR_OK 0
typedef struct {UINT left,right,top,bottom;} JRECT;
typedef struct {void *device;UINT width,height;} JDEC;
JRESULT jd_prepare(JDEC *,UINT (*)(JDEC *,BYTE *,UINT),void *,UINT,void *);
JRESULT jd_decomp(JDEC *,UINT (*)(JDEC *,void *,JRECT *),BYTE);
''',
    }
    for name,value in headers.items():
        p=work/name;p.parent.mkdir(parents=True,exist_ok=True);p.write_text(value)
    (work/'test.c').write_text(r'''
#include <stdio.h>
#include <string.h>
#include "jpeg_preview.c"
static uint8_t guarded[32+320*240*2+32];
static uint8_t *pixels=guarded+32;
static bool composing;
static unsigned presented,aborted;
static size_t internal_allocated;
void *heap_caps_malloc(size_t n,unsigned caps) {(void)caps;internal_allocated+=n;return malloc(n);}
uint8_t *display_frame_buffer(size_t *capacity) {*capacity=composing?320*240*2:0;return composing?pixels:NULL;}
esp_err_t display_draw(int x,int y,int w,int h,const void *p) {(void)x;(void)y;(void)w;(void)h;(void)p;assert(0);return -1;}
esp_err_t display_frame_begin(void) {assert(!composing);composing=true;return 0;}
esp_err_t display_frame_end(bool p) {assert(composing);composing=false;if(p)++presented;else ++aborted;return 0;}
esp_err_t display_frame_transform_image(unsigned t,int x,int y,int w,int h) {(void)t;(void)x;(void)y;(void)w;(void)h;return 0;}
JRESULT jd_prepare(JDEC *d,UINT (*r)(JDEC *,BYTE *,UINT),void *w,UINT n,void *c) {(void)d;(void)r;(void)w;(void)n;(void)c;assert(0);return -1;}
JRESULT jd_decomp(JDEC *d,UINT (*f)(JDEC *,void *,JRECT *),BYTE s) {(void)d;(void)f;(void)s;assert(0);return -1;}
int main(int argc,char **argv) {
    assert(argc==3 && jpeg_preview_init()==ESP_OK);
    assert(internal_allocated==65536+4096+2048); /* No scaling workspace in balanced mode. */
    FILE *file=fopen(argv[1],"rb");assert(file);fseek(file,0,SEEK_END);long size=ftell(file);rewind(file);
    uint8_t *jpeg=malloc(size);assert(fread(jpeg,1,size,file)==(size_t)size);fclose(file);
    memset(guarded,0xa5,sizeof(guarded));
    assert(jpeg_preview_present(jpeg,size)==ESP_OK && !composing && presented==1);
    if(jpeg[0]==0xff) { /* Test that only HVGA needs no lazy scaling allocation. */
        unsigned char *p=jpeg;size_t n=(size_t)size;
        while(n>9) {
            if(p[0]==0xff && p[1]==0xc0) {
                unsigned w=(unsigned)p[7]*256+p[8],h=(unsigned)p[5]*256+p[6];
                if(w==480 && h==320)assert(internal_allocated==65536+4096+2048);
                break;
            }
            ++p;--n;
        }
    }
    for(size_t i=0;i<32;++i)assert(guarded[i]==0xa5 && pixels[320*240*2+i]==0xa5);
    file=fopen(argv[2],"wb");assert(file);fwrite(pixels,1,320*240*2,file);fclose(file);
    uint8_t *reference=malloc(320*240*2);assert(reference);memcpy(reference,pixels,320*240*2);
    assert(jpeg_fixed_preview_decode(jpeg,size,pixels,320*240*2-1,s_fast_workspace,65536)==ESP_ERR_INVALID_ARG);
    assert(jpeg_preview_draw(NULL,size)==ESP_ERR_INVALID_ARG);
    jpeg[0]=0;assert(jpeg_preview_present(jpeg,size)!=ESP_OK && !composing && aborted==1);
    jpeg[0]=0xff;assert(jpeg_preview_present(jpeg,size)==ESP_OK && !composing && presented==2);
    assert(memcmp(reference,pixels,320*240*2)==0);
    free(reference);free(jpeg);puts("PASS: real decoder, guard bytes, capacity, corrupt-frame recovery and repeated decode");return 0;
}
''')
    for source in ('test.c','jpeg_fixed_preview.c','tjpgd.c'):
        subprocess.run([str(lcc/'bin/lcc64.exe'),'-I'+str(lcc/'include64'),'-I'+str(work),'-Fo'+Path(source).stem+'.obj',source],cwd=work,check=True)
    subprocess.run([str(lcc/'bin/lcclnk64.exe'),'-subsystem','console','-L'+str(lcc/'lib64'),'-o','test.exe','test.obj','jpeg_fixed_preview.obj','tjpgd.obj'],cwd=work,check=True)
    cases=[]
    for width,height in ((480,320),(320,240),(640,480)):
        y,x=np.indices((height,width))
        rgb=np.stack((x*255//(width-1),y*255//(height-1),(x+y)*255//(width+height-2)),axis=-1).astype(np.uint8)
        diagonal=np.repeat(np.where(((x+y)%16)<8,240,16)[:,:,None],3,axis=2).astype(np.uint8)
        cases.extend((f'gradient-{width}',rgb,sampling) for sampling in (0,1,2))
        cases.append((f'diagonal-{width}',diagonal,2))
        if width==640:
            # One-pixel texture exposes aliasing; horizontal lines at every
            # possible MCU boundary expose missing or stale halo rows.
            checker=np.repeat(np.where((x+y)%2,240,16)[:,:,None],3,axis=2).astype(np.uint8)
            seams=rgb.copy();seams[(y%8==0)|(y%8==7)]=255
            cases.extend([('checker-640',checker,2),('seams-640',seams,0)])
    def area_weights(source,destination):
        edges=np.arange(destination+1)*source/destination
        pixels=np.arange(source)
        return np.maximum(0,np.minimum(edges[1:,None],pixels+1)-np.maximum(edges[:-1,None],pixels))/(source/destination)
    for name,fixture_rgb,sampling in cases:
        fixture=work/'fixture.jpg';Image.fromarray(fixture_rgb).save(fixture,'JPEG',quality=91,subsampling=sampling)
        output=work/'frame.raw'
        subprocess.run([str(work/'test.exe'),str(fixture),str(output)],cwd=work,check=True)
        packed=np.frombuffer(output.read_bytes(),dtype='>u2').astype(np.uint32).reshape(240,320)
        decoded=np.stack((((packed>>11)&31)*255//31,((packed>>5)&63)*255//63,(packed&31)*255//31),axis=-1)
        raw=np.asarray(Image.open(fixture).convert('RGB')).astype(np.int32)
        vga=fixture_rgb.shape[1]==640
        hvga=fixture_rgb.shape[1]==480
        if hvga:
            reference=np.rot90(raw[:,120:360],k=3)
        elif vga:
            # Independent rotation + geometric pixel-overlap integration.
            rotated=np.rot90(raw[:,140:500],k=3)
            wy=area_weights(360,240);wx=area_weights(480,320)
            reference=np.stack([wy@rotated[:,:,c]@wx.T for c in range(3)],axis=-1)
        else:
            # QVGA retains its existing quarter-pixel interpolation.
            sx=70+np.arange(240)*.75;sy=np.maximum(239-np.arange(320)*.75,0)
            ix=sx.astype(int);iy=sy.astype(int);fx=(sx-ix)[:,None,None];fy=(sy-iy)[None,:,None]
            reference=(raw[iy[None,:],ix[:,None]]*(1-fx)*(1-fy)
                       +raw[iy[None,:],(ix+1)[:,None]]*fx*(1-fy)
                       +raw[np.minimum(iy+1,239)[None,:],ix[:,None]]*(1-fx)*fy
                       +raw[np.minimum(iy+1,239)[None,:],(ix+1)[:,None]]*fx*fy)
        error=np.abs(decoded.astype(np.int32)-reference)
        assert error.mean()<6 and np.quantile(error,.99)<16,(error.mean(),error.max())
        if name.startswith(('diagonal','checker')) and not hvga:
            nearest=rotated[(np.arange(240)*1.5).astype(int)[:,None],(np.arange(320)*1.5).astype(int)[None,:]] if vga else raw[iy[None,:],ix[:,None]]
            nearest_error=np.abs(nearest-reference).mean()
            assert error.mean()<nearest_error*.4,(error.mean(),nearest_error)
            print(f'PASS: texture matches filtered reference; error {error.mean():.2f} vs nearest {nearest_error:.2f}')
        print(f'PASS: {name}, RGB565 bytes, JPEG subsampling {sampling}; mean channel error {error.mean():.2f}/255')
