#include "photo_thumb_cache.h"
#include "photo_thumbnail_format.h"
#include <string.h>

typedef struct {
    uint32_t session, number;
    uint32_t used;
    uint16_t width, height;
    uint16_t size;
    uint8_t *data;
    bool valid;
} thumb_slot_t;

static thumb_slot_t s_slots[PHOTO_THUMB_CACHE_SLOTS];
static uint8_t *s_storage;
static uint32_t s_clock;

bool photo_thumb_cache_init(uint8_t *storage, size_t bytes)
{
    memset(s_slots, 0, sizeof(s_slots));
    s_storage = NULL;
    if (!storage || bytes < PHOTO_THUMB_CACHE_BYTES) { return false; }
    s_storage = storage;
    for (unsigned i = 0; i < PHOTO_THUMB_CACHE_SLOTS; ++i) {
        s_slots[i].data = storage + (size_t)i * PHOTO_THUMB_CACHE_SLOT_BYTES;
    }
    return true;
}

void photo_thumb_cache_put(uint32_t session, uint32_t number,
                           uint16_t width, uint16_t height,
                           const uint8_t *jpeg, size_t size)
{
    if (!s_storage || !jpeg || !session || !number ||
        size > PHOTO_THUMB_CACHE_SLOT_BYTES || !width || !height) {
        return;
    }
    thumb_slot_t *slot = NULL;
    thumb_slot_t *oldest = &s_slots[0];
    for (unsigned i = 0; i < PHOTO_THUMB_CACHE_SLOTS; ++i) {
        thumb_slot_t *candidate = &s_slots[i];
        if (candidate->valid && candidate->session == session && candidate->number == number) {
            slot = candidate;
            break;
        }
        if (!slot && !candidate->valid) { slot = candidate; }
        if (candidate->used < oldest->used) { oldest = candidate; }
    }
    if (!slot) { slot = oldest; }
    memcpy(slot->data, jpeg, size);
    slot->session = session;
    slot->number = number;
    slot->width = width;
    slot->height = height;
    slot->size = (uint16_t)size;
    slot->valid = true;
    slot->used = ++s_clock;
}

bool photo_thumb_cache_get(uint32_t session, uint32_t number,
                           const uint8_t **jpeg, size_t *size,
                           uint16_t *width, uint16_t *height)
{
    if (!s_storage) { return false; }
    for (unsigned i = 0; i < PHOTO_THUMB_CACHE_SLOTS; ++i) {
        thumb_slot_t *slot = &s_slots[i];
        if (slot->valid && slot->session == session && slot->number == number) {
            slot->used = ++s_clock;
            if (jpeg) { *jpeg = slot->data; }
            if (size) { *size = slot->size; }
            if (width) { *width = slot->width; }
            if (height) { *height = slot->height; }
            return true;
        }
    }
    return false;
}

void photo_thumb_cache_remove(uint32_t session, uint32_t number)
{
    for (unsigned i = 0; i < PHOTO_THUMB_CACHE_SLOTS; ++i) {
        if (s_slots[i].valid && s_slots[i].session == session && s_slots[i].number == number) {
            s_slots[i].valid = false;
        }
    }
}

void photo_thumb_cache_clear(void)
{
    for (unsigned i = 0; i < PHOTO_THUMB_CACHE_SLOTS; ++i) { s_slots[i].valid = false; }
}
