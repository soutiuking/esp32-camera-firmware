#include "key_test_model.h"
#include <string.h>

void key_test_init(key_test_model_t *model,const int levels[4],uint32_t now)
{
    memset(model,0,sizeof(*model));
    for(unsigned i=0;i<4;++i) {
        key_test_key_t *key=&model->keys[i];
        key->raw=key->stable=!!levels[i];key->changed_at=now;
        // Even an initially released input must remain high for 30 ms.
        ui_button_init(&key->app_filter,!levels[i],now);
        key->status=levels[i]?KEY_TEST_WAIT:KEY_TEST_DOWN;
    }
}

bool key_test_sample(key_test_model_t *model,const int levels[4],uint32_t now)
{
    key_test_model_t previous=*model;
    for(unsigned i=0;i<4;++i) {
        key_test_key_t *key=&model->keys[i];
        if(key->raw!=!!levels[i]) {
            key->raw=!!levels[i];key->changed_at=now;++key->raw_edges;
        }
        if(ui_button_sample(&key->app_filter,!levels[i],now))++key->app_presses;
        uint32_t held=now-key->changed_at;
        if(held>=30) {
            if(key->stable!=key->raw) {
                key->stable=key->raw;
                if(!key->stable && key->armed)key->pressed_cycle=true;
                if(key->stable && key->pressed_cycle) {
                    ++key->test_cycles;key->pressed_cycle=false;
                }
            }
            if(key->stable)key->armed=true;
        }
        key->status=!key->raw && held>=5000?KEY_TEST_HOLD:
                    !key->raw?KEY_TEST_DOWN:key->test_cycles?KEY_TEST_PASS:
                    key->raw_edges?KEY_TEST_SHORT:KEY_TEST_WAIT;
    }
    return memcmp(&previous,model,sizeof(*model))!=0;
}
