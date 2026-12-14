"""Compile actual jpeg_preview.c with ROM and SPI stubs; no ESP-IDF runtime needed."""
from pathlib import Path
import shutil
import subprocess
import tempfile

root=Path(__file__).resolve().parents[1]
lcc=Path('E:/matlab-tools/sys/lcc64/lcc64')
with tempfile.TemporaryDirectory(prefix='camera-preview-') as directory:
    work=Path(directory)
    shutil.copy2(root/'main/jpeg_preview.c',work/'jpeg_preview.c')
    shutil.copy2(root/'main/photo_orientation.h',work/'photo_orientation.h')
    shutil.copy2(root/'main/fixed_preview.h',work/'fixed_preview.h')
    shutil.copy2(root/'tests/test_jpeg_preview.c',work/'test.c')
    headers={
        'jpeg_preview.h': '#include <stddef.h>\n#include <stdint.h>\ntypedef int esp_err_t;\n#define ESP_OK 0\n#define ESP_FAIL -1\n#define ESP_ERR_INVALID_SIZE 1\n#define ESP_ERR_NO_MEM 2\n#define ESP_ERR_INVALID_ARG 3\n#define ESP_ERR_INVALID_STATE 4\n',
        'board.h': '#define BOARD_LCD_WIDTH 320\n#define BOARD_LCD_HEIGHT 240\n',
        'display.h': '#include <stdbool.h>\nuint8_t *display_frame_buffer(size_t *);\nesp_err_t display_draw(int,int,int,int,const void *);\nesp_err_t display_draw_native(int,int,int,int,const void *);\nesp_err_t display_frame_begin(void);\nesp_err_t display_frame_end(bool);\nesp_err_t display_frame_transform_image(unsigned,int,int,int,int);\n',
        'sdkconfig.h': '#define CONFIG_CAMERA_LCD_ST7735 1\n',
        'esp_check.h': '#define ESP_LOGW(...) ((void)0)\n',
        'esp_heap_caps.h': '#define MALLOC_CAP_INTERNAL 1\n#define MALLOC_CAP_8BIT 2\n#define MALLOC_CAP_DMA 4\nvoid *heap_caps_malloc(size_t,unsigned);\n',
        'esp32s3/rom/tjpgd.h': 'typedef unsigned UINT;\ntypedef unsigned char BYTE;\ntypedef int JRESULT;\n#define JDR_OK 0\ntypedef struct {UINT left,right,top,bottom;} JRECT;\ntypedef struct {void *device;UINT width,height;} JDEC;\nJRESULT jd_prepare(JDEC *,UINT (*)(JDEC *,BYTE *,UINT),void *,UINT,void *);\nJRESULT jd_decomp(JDEC *,UINT (*)(JDEC *,void *,JRECT *),BYTE);\n',
    }
    for name,text in headers.items():
        path=work/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(text)
    for small in (1,0):
        (work/'sdkconfig.h').write_text(f'#define CONFIG_CAMERA_LCD_ST7735 {small}\n')
        subprocess.run([str(lcc/'bin/lcc64.exe'),'-I'+str(lcc/'include64'),'-I'+str(work),'-Fotest.obj','test.c'],cwd=work,check=True)
        subprocess.run([str(lcc/'bin/lcclnk64.exe'),'-subsystem','console','-L'+str(lcc/'lib64'),'-o','test.exe','test.obj'],cwd=work,check=True)
        subprocess.run([str(work/'test.exe'),str(work/'fixture.jpg')],cwd=work,check=True)
