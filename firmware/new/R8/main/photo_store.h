#pragma once
#include <stddef.h>
#include <stdint.h>

// Portable POSIX storage core. Called only by the application task. Return 0
// on success, otherwise an errno value. A new context represents a new boot.
enum { PHOTO_PATH_MAX = 256, PHOTO_COUNTER_MAX = 999999 };
typedef struct {
    char root[128];
    char session_dir[PHOTO_PATH_MAX];
    uint32_t session;
    uint32_t next_photo;
} photo_store_t;

typedef struct {
    char path[PHOTO_PATH_MAX];
    uint32_t session;
    uint32_t photo;
} photo_saved_t;

// Does not create directories or files.
int photo_store_init(photo_store_t *store, const char *root);
int photo_store_save(photo_store_t *store, const uint8_t *jpeg, size_t size,
                     photo_saved_t *saved);
#define PHOTO_STORE_ORIENTED_SUPPORTED 1
#define PHOTO_STORE_FIXED_ORIENTATION 3
int photo_store_save_oriented(photo_store_t *store,const uint8_t *jpeg,size_t size,
                              unsigned quarter_turns,photo_saved_t *saved);
// Writes/renames the deterministic sidecar for an already saved original.
// The sidecar is never created for existing photos by this API.
int photo_store_save_thumbnail(const char *photo_path,const uint8_t *jpeg,size_t size);
