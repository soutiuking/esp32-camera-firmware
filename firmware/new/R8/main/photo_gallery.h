#pragma once
#include <stdbool.h>
#include "photo_store.h"
#include "ui_model.h"
enum { PHOTO_GALLERY_LIMIT = 96 };
typedef struct { char path[PHOTO_PATH_MAX]; ui_photo_t info; } gallery_item_t;
int photo_gallery_scan(const char *root);
typedef bool (*photo_gallery_cancel_fn)(void *context);
// Returns ECANCELED with an empty catalog when the callback asks to stop.
int photo_gallery_scan_cancelable(const char *root,photo_gallery_cancel_fn cancel,void *context);
int photo_gallery_count(void);
const gallery_item_t *photo_gallery_item(int index);
// Delete only the still-selected catalog entry under root; preserve catalog on failure.
int photo_gallery_delete(const char *root,int index,uint32_t session,uint32_t number);
