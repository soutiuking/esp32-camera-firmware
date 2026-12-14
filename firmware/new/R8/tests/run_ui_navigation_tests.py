"""Check navigation and retry actions in the actual firmware UI model."""
from pathlib import Path
import shutil
import subprocess
import tempfile

project = Path(__file__).resolve().parents[1]
lcc = Path('E:/matlab-tools/sys/lcc64/lcc64')
with tempfile.TemporaryDirectory(prefix='s3-ui-nav-') as directory:
    work = Path(directory)
    for name in ('ui_model.c', 'ui_model.h'):
        shutil.copy2(project / 'main' / name, work / name)
    (work / 'test.c').write_text(r'''
#include <assert.h>
#include <stdio.h>
#include "ui_model.c"
int main(void) {
    ui_model_t ui;
    ui_init(&ui,1);
    int width=0,height=0;
    ui_photo_size(&ui,&width,&height);
    assert(ui.max_resolution == 4 && width == 320 && height == 240);
    ui.resolution=4;
    ui_photo_size(&ui,&width,&height);
    assert(width == 1920 && height == 1080);
    uint8_t settings[UI_SETTINGS_BYTES];
    ui_settings_encode(&ui,settings);
    ui_model_t restored;
    ui_init(&restored,1);
    assert(ui_settings_decode(&restored,settings,sizeof(settings)));
    assert(restored.resolution == 4);
    assert(UI_SETTINGS_COUNT==8 && ui.show_osd==1);
    ui.page=UI_SETTINGS;ui.selected=7;
    assert(ui_key(&ui,UI_KEY4,0)==UI_ACT_APPLY && ui.show_osd==0);
    assert(ui_key(&ui,UI_KEY3,1)==UI_ACT_NONE && ui.selected==0);
    ui_settings_encode(&ui,settings);
    assert(settings[2]==6 && settings[10]==0 && settings[11]==0);
    assert(ui_settings_decode(&restored,settings,sizeof(settings)) && !restored.show_osd);
    settings[11]=2;
    assert(!ui_settings_decode(&restored,settings,sizeof(settings)) && !restored.show_osd);
    settings[11]=0;
    /* Legacy rotation bytes are ignored, while Wi-Fi and quality survive. */
    for(unsigned turn=0;turn<4;++turn) {
        settings[2]=4;settings[7]=0;settings[4]=1;settings[10]=turn;
        uint32_t sum=2166136261U;
        for(int i=0;i<16;++i)sum=(sum^settings[i])*16777619U;
        for(int i=0;i<4;++i)settings[16+i]=sum>>(i*8);
        assert(ui_settings_decode(&restored,settings,sizeof(settings)));
        assert(restored.wifi==0 && restored.quality==1 && restored.show_osd==1);
        char state[2048];ui_status_json(&restored,0,state,sizeof(state));
        assert(strstr(state,"\"rotation\":270") && strstr(state,"\"rotationFixed\":true"));
    }
    for(unsigned version=1;version<=5;++version) {
        settings[2]=version;settings[10]=0;settings[11]=0;
        uint32_t sum=2166136261U;
        for(int i=0;i<16;++i)sum=(sum^settings[i])*16777619U;
        for(int i=0;i<4;++i)settings[16+i]=sum>>(i*8);
        assert(ui_settings_decode(&restored,settings,sizeof(settings)) && restored.show_osd==1);
    }
    ui_init(&ui,0);
    assert(ui.max_resolution == 0);
    ui_photo_size(&ui,&width,&height);
    assert(width == 160 && height == 120);
    ui_init(&ui,1);
    assert(!ui.camera && !ui.card);
    assert(ui_key(&ui,UI_KEY1,100) == UI_ACT_NONE && ui.page == UI_MENU);
    assert(ui_key(&ui,UI_KEY1,200) == UI_ACT_NONE && ui.page == UI_LIVE);
    assert(ui_key(&ui,UI_KEY2,300) == UI_ACT_GALLERY && ui.page == UI_GALLERY);
    assert(ui_key(&ui,UI_KEY2,400) == UI_ACT_GALLERY && ui.page == UI_GALLERY);
    assert(ui_key(&ui,UI_KEY3,500) == UI_ACT_NONE && ui.page == UI_GALLERY);
    assert(ui_key(&ui,UI_KEY4,600) == UI_ACT_NONE && ui.page == UI_LIVE);
    assert(ui_key(&ui,UI_KEY2,700) == UI_ACT_GALLERY && ui.page == UI_GALLERY);
    assert(ui_key(&ui,UI_KEY1,800) == UI_ACT_NONE && ui.page == UI_LIVE);
    ui.card = 1; ui.photo_count = 3; ui.photo_index = 0; ui.page = UI_GALLERY;
    assert(ui_key(&ui,UI_KEY2,900) == UI_ACT_LOAD && ui.photo_index == 2);
    assert(ui_key(&ui,UI_KEY3,1000) == UI_ACT_LOAD && ui.photo_index == 0);
    assert(ui_key(&ui,UI_KEY4,1100) == UI_ACT_NONE && ui.page == UI_GALLERY && ui.selected==1 && !ui.busy);
    assert(ui_key(&ui,UI_KEY1,1110) == UI_ACT_LOAD && ui.page == UI_GALLERY && !ui.selected);
    assert(ui_key(&ui,UI_KEY4,1120) == UI_ACT_NONE && ui.selected==1);
    assert(ui_key(&ui,UI_KEY4,1130) == UI_ACT_DELETE && ui.busy && !ui.selected);
    assert(ui_key(&ui,UI_KEY4,1140) == UI_ACT_NONE && ui.busy);
    ui.busy=0;ui.photo_count=0;
    assert(ui_key(&ui,UI_KEY4,1150) == UI_ACT_NONE && ui.page == UI_LIVE);
    ui.page=UI_GALLERY;ui.card=1;ui.photo_count=2;ui.photo_index=1;ui.loading=1;ui.camera=1;
    assert(ui_key(&ui,UI_KEY2,1160) == UI_ACT_NONE && ui.photo_index==1);
    assert(ui_key(&ui,UI_KEY4,1170) == UI_ACT_NONE && ui.page==UI_GALLERY && !ui.selected);
    assert(ui_key(&ui,UI_KEY1,1180) == UI_ACT_NONE && ui.page==UI_LIVE && !ui.loading);
    char state[2048];ui_status_json(&ui,1180,state,sizeof(state));
    assert(strstr(state,"\"loading\":"));
    ui_button_t button;ui_button_init(&button,0,0);
    assert(!ui_button_sample(&button,1,0));
    assert(ui_button_sample(&button,1,5));
    assert(!ui_button_sample(&button,1,6));
    assert(!ui_button_sample(&button,0,20));
    assert(!ui_button_sample(&button,0,49));
    assert(!ui_button_sample(&button,0,50));
    assert(!ui_button_sample(&button,1,55));
    assert(ui_button_sample(&button,1,60));
    ui.busy = 1;
    assert(ui_key(&ui,UI_KEY1,1200) == UI_ACT_NONE && ui.page == UI_LIVE);
    puts("PASS: R8 1920x1080 resolution persistence, R2 stays capped, no-card gallery retry/exit, loading key gate, short-press debounce");
    return 0;
}
''')
    subprocess.run([str(lcc / 'bin/lcc64.exe'), '-I' + str(lcc / 'include64'),
                    '-I' + str(work), '-Fotest.obj', 'test.c'], cwd=work, check=True)
    subprocess.run([str(lcc / 'bin/lcclnk64.exe'), '-subsystem', 'console',
                    '-L' + str(lcc / 'lib64'), '-o', 'test.exe', 'test.obj'], cwd=work, check=True)
    subprocess.run([str(work / 'test.exe')], cwd=work, check=True)
