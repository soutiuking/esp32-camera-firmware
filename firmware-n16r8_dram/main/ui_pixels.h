#pragma once
#include "ui_model.h"

// RGB565 in host byte order. Mask=0 preserves the camera/photo underneath.
// Calling on 4 rows at a time needs 3840 bytes instead of a full framebuffer.
void ui_render_region(const ui_model_t *ui, uint32_t now, int first_y, int height,
                       uint16_t *pixels, uint8_t *mask);
