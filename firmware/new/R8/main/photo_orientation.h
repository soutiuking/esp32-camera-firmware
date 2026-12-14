#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

enum { PHOTO_ORIENTATION_PREFIX_BYTES=38 };

// Standard EXIF APP1, big-endian TIFF with one Orientation entry. Inserted
// after SOI; the sensor's JPEG scan data is preserved without recompression.
static inline bool photo_orientation_prefix(uint8_t output[PHOTO_ORIENTATION_PREFIX_BYTES],unsigned turns)
{
    static const uint8_t prefix[PHOTO_ORIENTATION_PREFIX_BYTES]={
        0xff,0xd8,0xff,0xe1,0,0x22,'E','x','i','f',0,0,
        'M','M',0,0x2a,0,0,0,8,0,1,
        1,0x12,0,3,0,0,0,1,0,1,0,0,0,0,0,0
    };
    static const uint8_t orientation[]={1,6,3,8};
    if(turns>3)return false;
    memcpy(output,prefix,sizeof(prefix));output[31]=orientation[turns];return true;
}

// Parses the orientation prefix from memory. Returns 4 for untagged data.
static inline unsigned photo_orientation_parse(const uint8_t *bytes,size_t size)
{
    if(!bytes || size<PHOTO_ORIENTATION_PREFIX_BYTES)return 4;
    uint8_t expected[PHOTO_ORIENTATION_PREFIX_BYTES];
    for(unsigned i=0;i<4;++i) {
        photo_orientation_prefix(expected,i);
        if(!memcmp(bytes,expected,PHOTO_ORIENTATION_PREFIX_BYTES))return i;
    }
    return 4;
}

// Reads the orientation prefix emitted by this camera. Older untagged JPEGs
// keep their original orientation; their historical capture angle is unknown.
static inline unsigned photo_orientation_read(FILE *file)
{
    uint8_t bytes[PHOTO_ORIENTATION_PREFIX_BYTES];
    unsigned turns=4; // Untagged / unknown; caller may supply a legacy fallback.
    if(fread(bytes,1,sizeof(bytes),file)==sizeof(bytes)) {
        turns=photo_orientation_parse(bytes,sizeof(bytes));
    }
    rewind(file);return turns;
}
