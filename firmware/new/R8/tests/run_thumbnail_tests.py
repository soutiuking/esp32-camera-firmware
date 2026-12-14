"""Check THM path/header rules and the fixed PSRAM cache without ESP-IDF."""
from pathlib import Path
import shutil
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
lcc = Path('E:/matlab-tools/sys/lcc64/lcc64')
with tempfile.TemporaryDirectory(prefix='s3-thumb-') as directory:
    work = Path(directory)
    for name in ('photo_orientation.h', 'photo_thumbnail_format.h', 'photo_thumb_cache.h',
                 'photo_thumb_cache.c'):
        shutil.copy2(root / 'main' / name, work / name)
    (work / 'test.c').write_text(r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "photo_orientation.h"
#include "photo_thumbnail_format.h"
#include "photo_thumb_cache.h"

int main(void) {
    char path[256], thumb[256];
    assert(photo_thumbnail_path("/sdcard/DCIM/SESSION_000001/IMG_000001_000002.JPG",
                                thumb,sizeof(thumb)));
    assert(!strcmp(thumb,"/sdcard/DCIM/SESSION_000001/IMG_000001_000002.THM"));
    assert(!photo_thumbnail_path("/sdcard/DCIM/a.JPEG",thumb,sizeof(thumb)));
    assert(!photo_thumbnail_path("/sdcard/DCIM/a.THM",thumb,sizeof(thumb)));
    assert(!photo_thumbnail_path("/sdcard/DCIM/a.JPG",thumb,8));
    uint8_t header[PHOTO_THUMB_HEADER_BYTES];
    assert(photo_thumbnail_header(header,1080,1920,3));
    uint16_t width=0,height=0;
    assert(photo_thumbnail_info(header,sizeof(header),&width,&height));
    assert(width==1080 && height==1920);
    uint8_t jpeg[200];
    memcpy(jpeg,header,sizeof(header));
    jpeg[PHOTO_ORIENTATION_PREFIX_BYTES+4]^=1;
    assert(!photo_thumbnail_info(jpeg,sizeof(jpeg),&width,&height));
    assert(!photo_thumbnail_header(header,0,1920,3));
    assert(photo_thumbnail_info(header,PHOTO_THUMB_HEADER_BYTES-1,NULL,NULL)==0);

    static uint8_t storage[PHOTO_THUMB_CACHE_BYTES];
    assert(photo_thumb_cache_init(storage,PHOTO_THUMB_CACHE_BYTES-1)==false);
    assert(photo_thumb_cache_init(storage,PHOTO_THUMB_CACHE_BYTES));
    const uint8_t *data; size_t size; uint16_t cache_width,cache_height;
    assert(!photo_thumb_cache_get(1,1,&data,&size,&cache_width,&cache_height));
    uint8_t payload[32];
    for(unsigned i=0;i<PHOTO_THUMB_CACHE_SLOTS*2;++i) {
        for(unsigned k=0;k<sizeof(payload);++k)payload[k]=(uint8_t)(i+k);
        assert(photo_thumbnail_path("/x/IMG_000001_000002.JPG",path,sizeof(path)));
        photo_thumb_cache_put(1,i+1,(uint16_t)(320+i),(uint16_t)(240+i),payload,sizeof(payload));
    }
    assert(photo_thumb_cache_get(1,1+PHOTO_THUMB_CACHE_SLOTS+1,&data,&size,&cache_width,&cache_height));
    assert(size==sizeof(payload) && data[0]==(uint8_t)(PHOTO_THUMB_CACHE_SLOTS+1));
    assert(!photo_thumb_cache_get(1,1,&data,&size,&cache_width,&cache_height));
    assert(photo_thumb_cache_get(1,2*PHOTO_THUMB_CACHE_SLOTS,&data,&size,&cache_width,&cache_height));
    assert(cache_width==320+2*PHOTO_THUMB_CACHE_SLOTS-1);
    photo_thumb_cache_remove(1,2*PHOTO_THUMB_CACHE_SLOTS);
    assert(!photo_thumb_cache_get(1,2*PHOTO_THUMB_CACHE_SLOTS,&data,&size,&cache_width,&cache_height));
    static uint8_t oversized[PHOTO_THUMB_CACHE_SLOT_BYTES+1];
    photo_thumb_cache_put(2,1,320,240,oversized,sizeof(oversized));
    assert(!photo_thumb_cache_get(2,1,&data,&size,&cache_width,&cache_height));
    puts("PASS: THM path/header, bounds and fixed 8-slot LRU PSRAM cache");
    return 0;
}
''')
    subprocess.run([str(lcc/'bin/lcc64.exe'),'-I'+str(lcc/'include64'),'-I'+str(work),
                    '-Fotest.obj','test.c'],cwd=work,check=True)
    subprocess.run([str(lcc/'bin/lcc64.exe'),'-I'+str(lcc/'include64'),'-I'+str(work),
                    '-Focache.obj','photo_thumb_cache.c'],cwd=work,check=True)
    subprocess.run([str(lcc/'bin/lcclnk64.exe'),'-subsystem','console','-L'+str(lcc/'lib64'),
                    '-o','test.exe','test.obj','cache.obj'],cwd=work,check=True)
    subprocess.run([str(work/'test.exe')],cwd=work,check=True)
