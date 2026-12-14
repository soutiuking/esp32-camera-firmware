#pragma once
#include <stdint.h>
#include <stddef.h>
enum { PHOTO_WEB_PAGE = 24 };
typedef struct { uint32_t session, number, bytes; } photo_entry_t;
// Exact ID is SESSION_000001/IMG_000001_000001.JPG. Reject all other paths.
int photo_id_parse(const char *id, uint32_t *session, uint32_t *number);
int photo_id_path(const char *root, const char *id, char *path, size_t size);
int photo_list_page(const char *root, uint32_t before_session, uint32_t before_number,
                    photo_entry_t *entries, int *count, int *more);
