#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "photo_orientation.h"

// One original JPEG and at most one small preview JPEG (THM) live side by side.
// The original remains the download source; the THM is only for display.
enum {
    PHOTO_THUMB_MAX_WIDTH = 320,
    PHOTO_THUMB_MAX_HEIGHT = 240,
    PHOTO_THUMB_MAX_BYTES = 32768,
    PHOTO_THUMB_CACHE_SLOTS = 8,
    PHOTO_THUMB_CACHE_SLOT_BYTES = PHOTO_THUMB_MAX_BYTES,
    PHOTO_THUMB_CACHE_BYTES = PHOTO_THUMB_CACHE_SLOTS * PHOTO_THUMB_CACHE_SLOT_BYTES,
    // SOI/APP1 orientation prefix + one JPEG COM segment with display dimensions.
    PHOTO_THUMB_HEADER_BYTES = PHOTO_ORIENTATION_PREFIX_BYTES + 14,
};

// IMG_000001_000001.JPG -> IMG_000001_000001.THM. Keeps the exact path length.
static inline bool photo_thumbnail_path(const char *photo_path, char *thumb_path, size_t capacity)
{
    if (!photo_path || !thumb_path || !capacity) { return false; }
    size_t length = strlen(photo_path);
    if (length < 4 || length >= capacity || strcmp(photo_path + length - 4, ".JPG")) { return false; }
    memcpy(thumb_path, photo_path, length + 1);
    memcpy(thumb_path + length - 4, ".THM", 4);
    return true;
}

// The COM payload is fixed-size: "S3THM1" + big-endian display width/height.
// A THM keeps the original orientation prefix and stores the final UI dimensions
// here so the original resolution label survives the preview.
static inline bool photo_thumbnail_header(uint8_t output[PHOTO_THUMB_HEADER_BYTES],
                                           uint16_t width, uint16_t height, unsigned turns)
{
    static const uint8_t magic[6] = {'S', '3', 'T', 'H', 'M', '1'};
    if (!width || !height || turns > 3 || !photo_orientation_prefix(output, turns)) { return false; }
    uint8_t *segment = output + PHOTO_ORIENTATION_PREFIX_BYTES;
    segment[0] = 0xff; segment[1] = 0xfe; // COM marker
    segment[2] = 0x00; segment[3] = 0x0c; // segment length including itself
    memcpy(segment + 4, magic, sizeof(magic));
    segment[10] = width >> 8; segment[11] = width & 0xff;
    segment[12] = height >> 8; segment[13] = height & 0xff;
    return true;
}

static inline bool photo_thumbnail_info(const uint8_t *jpeg, size_t size,
                                        uint16_t *width, uint16_t *height)
{
    if (!jpeg || size < PHOTO_THUMB_HEADER_BYTES) { return false; }
    const uint8_t *segment = jpeg + PHOTO_ORIENTATION_PREFIX_BYTES;
    if (segment[0] != 0xff || segment[1] != 0xfe || segment[2] != 0x00 || segment[3] != 0x0c ||
        memcmp(segment + 4, "S3THM1", 6)) { return false; }
    uint16_t w = (uint16_t)((segment[10] << 8) | segment[11]);
    uint16_t h = (uint16_t)((segment[12] << 8) | segment[13]);
    if (!w || !h) { return false; }
    if (width) { *width = w; }
    if (height) { *height = h; }
    return true;
}
