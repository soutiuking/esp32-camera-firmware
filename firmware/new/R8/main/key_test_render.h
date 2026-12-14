#pragma once
#include "key_test_model.h"
#include "ui_render.h"
typedef struct {const key_test_model_t *model;bool compact;} key_test_view_t;
void key_test_render(const ui_painter_t *painter,void *context);
