"""Compile the production isolated key model and pixel renderer on the host."""
from pathlib import Path
import shutil
import subprocess
import tempfile

root=Path(__file__).resolve().parents[1]
lcc=Path('E:/matlab-tools/sys/lcc64/lcc64')
with tempfile.TemporaryDirectory(prefix='s3-isolated-keys-') as directory:
    work=Path(directory)
    for name in ['key_test_model.c','key_test_model.h','key_test_render.c','key_test_render.h',
                 'ui_model.c','ui_model.h','ui_render.c','ui_render.h','ui_render_small.c',
                 'ui_pixels.c','ui_pixels.h','ui_font_data.h']:
        shutil.copy2(root/'main'/name,work/name)
    (work/'test.c').write_text(r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "key_test_model.h"
#include "key_test_render.h"
#include "ui_pixels.h"
static void samples(key_test_model_t *m,int levels[4],uint32_t from,uint32_t to) {
    for(uint32_t t=from;t<=to;t+=5)key_test_sample(m,levels,t);
}
static bool status_seen[5];
static unsigned text_calls;
static void fill(void *ctx,int x,int y,int w,int h,uint16_t c) {
    (void)ctx;(void)c;assert(x>=0 && y>=0 && w>0 && h>0);
}
static void text(void *ctx,int x,int y,const char *s,uint16_t c) {
    (void)ctx;(void)c;assert(x>=0 && y>=0);++text_calls;
    if(strstr(s,"WAIT"))status_seen[KEY_TEST_WAIT]=true;
    if(strstr(s,"DOWN"))status_seen[KEY_TEST_DOWN]=true;
    if(strstr(s,"PASS"))status_seen[KEY_TEST_PASS]=true;
    if(strstr(s,"SHORT"))status_seen[KEY_TEST_SHORT]=true;
    if(strstr(s,"LOW>5s"))status_seen[KEY_TEST_HOLD]=true;
}
static void pixels(const key_test_model_t *m,int width,int height,const char *path) {
    key_test_view_t view;view.model=m;view.compact=width==160;
    uint16_t guarded[2+320*4+2];uint8_t mask[320*4];
    FILE *file=fopen(path,"wb");assert(file);
    for(int y=0;y<height;y+=4) {
        for(unsigned i=0;i<sizeof(guarded)/sizeof(guarded[0]);++i)guarded[i]=0xabcd;
        memset(mask,0,sizeof(mask));
        ui_paint_region(width,y,4,guarded+2,mask,key_test_render,&view);
        assert(guarded[0]==0xabcd && guarded[1]==0xabcd);
        assert(guarded[2+width*4]==0xabcd && guarded[3+width*4]==0xabcd);
        for(int i=0;i<width*4;++i)assert(mask[i]==1);
        assert(fwrite(guarded+2,2,width*4,file)==(size_t)(width*4));
    }
    fclose(file);
}
int main(int argc,char **argv) {
    assert(argc==3);
    int levels[4]={1,1,1,1};key_test_model_t m;
    key_test_init(&m,levels,0);samples(&m,levels,5,30);
    for(unsigned k=0;k<4;++k) {
        levels[k]=0;samples(&m,levels,40+k*120,80+k*120);
        assert(m.keys[k].status==KEY_TEST_DOWN && m.keys[k].app_presses==1);
        assert(m.keys[k].test_cycles==0);
        levels[k]=1;samples(&m,levels,85+k*120,120+k*120);
        assert(m.keys[k].test_cycles==1 && m.keys[k].status==KEY_TEST_PASS);
    }
    for(unsigned k=0;k<4;++k)assert(m.keys[k].raw_edges==2 && m.keys[k].test_cycles==1);
    /* A 10 ms low pulse reaches normal app debounce but fails the controlled
       30 ms test. Counts and edges survive even if LCD skips snapshots. */
    key_test_init(&m,levels,0);samples(&m,levels,5,30);
    levels[1]=0;samples(&m,levels,40,45);levels[1]=1;samples(&m,levels,50,90);
    assert(m.keys[1].raw_edges==2 && m.keys[1].app_presses==1);
    assert(!m.keys[1].test_cycles && m.keys[1].status==KEY_TEST_SHORT);
    /* A sub-debounce pulse still appears in sampled raw edges. */
    key_test_init(&m,levels,0);samples(&m,levels,5,30);
    levels[1]=0;key_test_sample(&m,levels,40);levels[1]=1;samples(&m,levels,43,88);
    assert(m.keys[1].raw_edges==2 && !m.keys[1].app_presses && !m.keys[1].test_cycles);
    /* Contact chatter does not create a second press until a stable release. */
    key_test_init(&m,levels,0);samples(&m,levels,5,30);
    levels[1]=0;samples(&m,levels,40,80);assert(m.keys[1].app_presses==1);
    levels[1]=1;key_test_sample(&m,levels,85);
    levels[1]=0;samples(&m,levels,90,5100);
    assert(m.keys[1].app_presses==1 && !m.keys[1].test_cycles && m.keys[1].status==KEY_TEST_HOLD);
    levels[1]=1;samples(&m,levels,5110,5150);assert(m.keys[1].test_cycles==1);
    /* Held on boot cannot pass merely by being released. Other keys remain usable. */
    levels[1]=0;key_test_init(&m,levels,0);samples(&m,levels,5,5010);
    assert(m.keys[1].status==KEY_TEST_HOLD && !m.keys[1].app_presses);
    levels[2]=0;samples(&m,levels,5020,5060);levels[2]=1;samples(&m,levels,5070,5110);
    assert(m.keys[2].test_cycles==1 && m.keys[1].status==KEY_TEST_HOLD);
    levels[1]=1;samples(&m,levels,5120,5160);assert(!m.keys[1].test_cycles);
    levels[1]=0;samples(&m,levels,5170,5210);levels[1]=1;samples(&m,levels,5220,5260);
    assert(m.keys[1].test_cycles==1);
    /* Timestamps wrap after ~49 days. */
    key_test_init(&m,levels,0xffffffc0U);key_test_sample(&m,levels,0xffffffe0U);
    levels[0]=0;key_test_sample(&m,levels,0xfffffff0U);key_test_sample(&m,levels,0x15);
    levels[0]=1;key_test_sample(&m,levels,0x20);key_test_sample(&m,levels,0x45);
    assert(m.keys[0].test_cycles==1);
    /* Every status has an explicit, non-destructive screen label. */
    ui_painter_t p;p.ctx=NULL;p.fill=fill;p.text=text;
    key_test_view_t view;view.model=&m;view.compact=false;
    for(int s=0;s<=KEY_TEST_HOLD;++s){m.keys[0].status=s;key_test_render(&p,&view);}
    for(int s=0;s<=KEY_TEST_HOLD;++s)assert(status_seen[s]);
    for(unsigned k=0;k<4;++k)memset(&m.keys[k],0,sizeof(m.keys[k]));
    m.keys[0].status=KEY_TEST_PASS;m.keys[0].raw=m.keys[0].stable=1;
    m.keys[0].app_presses=m.keys[0].test_cycles=1;m.keys[0].raw_edges=2;
    m.keys[1].status=KEY_TEST_WAIT;m.keys[1].raw=m.keys[1].stable=1;
    m.keys[2].status=KEY_TEST_HOLD;
    m.keys[3].status=KEY_TEST_SHORT;m.keys[3].raw=m.keys[3].stable=1;
    m.keys[3].app_presses=1;m.keys[3].raw_edges=2;
    pixels(&m,320,240,argv[1]);pixels(&m,160,128,argv[2]);
    puts("PASS: independent keys, normal/30ms cycles, sampled raw edges, short pulses, held boot, recovery, timer wrap and real pixel rendering");
    return 0;
}
''')
    sources=['test.c','key_test_model.c','key_test_render.c','ui_model.c','ui_pixels.c','ui_render.c','ui_render_small.c']
    for name in sources:
        subprocess.run([str(lcc/'bin/lcc64.exe'),'-I'+str(lcc/'include64'),'-I'+str(work),'-Fo'+Path(name).stem+'.obj',name],cwd=work,check=True)
    subprocess.run([str(lcc/'bin/lcclnk64.exe'),'-subsystem','console','-L'+str(lcc/'lib64'),'-o','test.exe',*[Path(s).stem+'.obj' for s in sources]],cwd=work,check=True)
    subprocess.run([str(work/'test.exe'),str(work/'large.rgb'),str(work/'small.rgb')],cwd=work,check=True)
    # Standalone review images from the actual C pixel renderer.
    import numpy as np
    from PIL import Image
    output=root/'build/key-test-review';output.mkdir(parents=True,exist_ok=True)
    for name,width,height in [('large',320,240),('small',160,128)]:
        values=np.fromfile(work/f'{name}.rgb',dtype='<u2').reshape(height,width).astype(np.uint32)
        rgb=np.stack([((values>>11)&31)*255//31,((values>>5)&63)*255//63,(values&31)*255//31],axis=-1).astype(np.uint8)
        Image.fromarray(rgb).save(output/f'{name}.png')
