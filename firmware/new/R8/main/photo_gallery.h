#pragma once
#include "photo_store.h"
#include "ui_model.h"
enum { PHOTO_GALLERY_LIMIT = 96 };
typedef struct { char path[PHOTO_PATH_MAX]; ui_photo_t info; } gallery_item_t;
int photo_gallery_scan(const char *root);
int photo_gallery_count(void);
const gallery_item_t *photo_gallery_item(int index);
// Delete only the still-selected catalog entry under root; preserve catalog on failure.
int photo_gallery_delete(const char *root,int index,uint32_t session,uint32_t number);
