#include "key_test_render.h"
#include <stdio.h>

void key_test_render(const ui_painter_t *p,void *context)
{
    const key_test_view_t *view=context;
    const int pins[]={14,21,47,48};
    bool small=view->compact;
    p->fill(p->ctx,0,0,small?160:320,small?128:240,0x0000);
    p->text(p->ctx,4,2,small?"KEY TEST LCD ONLY":"KEY TEST - LCD + INPUT ONLY",0xffe0);
    if(!small)p->text(p->ctx,4,22,"Hold 0.1s, release each key",0xffff);
    for(unsigned i=0;i<4;++i) {
        const key_test_key_t *key=&view->model->keys[i];
        char text[80];int y=(small?20:46)+i*(small?19:33);
        const char *status=key->status==KEY_TEST_PASS?"PASS":key->status==KEY_TEST_DOWN?"DOWN":
                           key->status==KEY_TEST_HOLD?(small?"LOW":"LOW>5s"):
                           key->status==KEY_TEST_SHORT?(small?"RAW":"SHORT/RAW"):"WAIT";
        uint16_t color=key->status==KEY_TEST_PASS?0x07e0:key->status==KEY_TEST_HOLD?0xf800:0xffff;
        if(small) {
            snprintf(text,sizeof(text),"K%u R%u A%lu T%lu %s",i+1,key->raw,
                     (unsigned long)(key->app_presses%100),(unsigned long)(key->test_cycles%100),status);
            p->text(p->ctx,2,y,text,color);
        } else {
            snprintf(text,sizeof(text),"K%u IO%d RAW:%u ST:%u A:%lu T:%lu",i+1,pins[i],key->raw,key->stable,
                     (unsigned long)(key->app_presses%1000),(unsigned long)(key->test_cycles%1000));
            p->text(p->ctx,4,y,text,color);
            snprintf(text,sizeof(text),"%s  edges:%lu",status,(unsigned long)(key->raw_edges%100000));
            p->text(p->ctx,20,y+16,text,color);
        }
    }
    p->text(p->ctx,small?2:4,small?98:184,small?"0=DOWN 1=UP":"RAW: 0=DOWN 1=UP; ST: 30ms",0x9d14);
    p->text(p->ctx,small?2:4,small?114:202,small?"A:APP T:FULL CYCLE":"A:APP 5ms; T:FULL 30ms CYCLE",0x9d14);
    if(!small)p->text(p->ctx,4,220,"PASS=input OK; stuck needs meter",0x9d14);
}
