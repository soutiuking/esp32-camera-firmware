#pragma once
#include "ui_model.h"

enum { KEY_TEST_WAIT,KEY_TEST_DOWN,KEY_TEST_PASS,KEY_TEST_SHORT,KEY_TEST_HOLD };
typedef struct {
    ui_button_t app_filter;
    uint32_t raw_edges,app_presses,test_cycles;
    uint32_t changed_at;
    uint8_t raw,stable;
    bool armed,pressed_cycle;
    int status;
} key_test_key_t;
typedef struct {key_test_key_t keys[4];} key_test_model_t;
void key_test_init(key_test_model_t *model,const int levels[4],uint32_t now);
bool key_test_sample(key_test_model_t *model,const int levels[4],uint32_t now);
