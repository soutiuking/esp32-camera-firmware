"""Exercise confirmed deletion against real catalogs and injected filesystem errors."""
from pathlib import Path
import shutil
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
lcc = Path('E:/matlab-tools/sys/lcc64/lcc64')
with tempfile.TemporaryDirectory(prefix='s3-gallery-delete-') as directory:
    work = Path(directory)
    for name in ('photo_gallery.c', 'photo_gallery.h', 'photo_access.c', 'photo_access.h',
                 'photo_store.h', 'ui_model.h', 'photo_orientation.h', 'photo_thumbnail_format.h'):
        shutil.copy2(root/'main'/name, work/name)
    shutil.copytree(root/'tests/lcc_compat', work/'compat')
    (work/'test.c').write_text(r'''
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
static int fail_remove;
static int cancel_checks;
static bool cancel_third(void *context) {
    (void)context;return ++cancel_checks>=3;
}
static int injected_remove(const char *path) {
    if(fail_remove){errno=EACCES;return -1;}
    return remove(path);
}
#define remove injected_remove
#include "photo_gallery.c"
#undef remove
#include "photo_access.c"
static void fixture(const char *root,unsigned number) {
    char path[512];snprintf(path,sizeof(path),"%s/SESSION_000001/IMG_000001_%06u.JPG",root,number);
    FILE *f=fopen(path,"wb");assert(f);fputs("fixture",f);assert(!fclose(f));
}
int main(int argc,char **argv) {
    assert(argc==2);const char *root=argv[1];
    char folder[512];snprintf(folder,sizeof(folder),"%s/SESSION_000001",root);assert(!mkdir(folder,0777));
    for(unsigned i=1;i<=100;++i)fixture(root,i);
    char thumb[512];snprintf(thumb,sizeof(thumb),"%s/SESSION_000001/IMG_000001_000100.THM",root);
    FILE *thumb_file=fopen(thumb,"wb");assert(thumb_file);fputs("thumb",thumb_file);assert(!fclose(thumb_file));
    assert(!photo_gallery_scan(root) && photo_gallery_count()==96);
    assert(photo_gallery_item(0)->info.number==5);
    assert(photo_gallery_delete(root,95,1,99)==EINVAL); /* stale selection */
    assert(photo_gallery_delete("../other",95,1,100)==EINVAL);
    fail_remove=1;assert(photo_gallery_delete(root,95,1,100)==EACCES);
    assert(photo_gallery_count()==96 && photo_gallery_item(95)->info.number==100);
    struct stat thumb_info;assert(!stat(thumb,&thumb_info));
    fail_remove=0;assert(!photo_gallery_delete(root,95,1,100));
    assert(stat(thumb,&thumb_info)!=0);
    assert(photo_gallery_count()==95 && photo_gallery_item(94)->info.number==99);
    assert(!photo_gallery_scan(root) && photo_gallery_count()==96); /* refill older */
    assert(photo_gallery_item(0)->info.number==4);
    assert(photo_gallery_delete(root,-1,1,4)==EINVAL);
    while(photo_gallery_count()) {
        const gallery_item_t *p=photo_gallery_item(0);
        assert(!photo_gallery_delete(root,0,p->info.session,p->info.number));
    }
    assert(!photo_gallery_scan(root) && photo_gallery_count()==3);
    while(photo_gallery_count()) {
        const gallery_item_t *p=photo_gallery_item(0);
        assert(!photo_gallery_delete(root,0,p->info.session,p->info.number));
    }
    assert(!photo_gallery_scan(root) && !photo_gallery_count());
    assert(photo_gallery_delete(root,0,1,1)==EINVAL);
    fixture(root,101);assert(!photo_gallery_scan(root));
    char path[512];snprintf(path,sizeof(path),"%s/SESSION_000001/IMG_000001_000101.JPG",root);
    assert(!remove(path));assert(photo_gallery_delete(root,0,1,101)==ENOENT);
    assert(photo_gallery_count()==1); /* preserve catalog until explicit rescan */
    fixture(root,102);fixture(root,103);
    cancel_checks=0;
    assert(photo_gallery_scan_cancelable(root,cancel_third,NULL)==ECANCELED);
    assert(cancel_checks==3 && photo_gallery_count()==0);
    assert(!photo_gallery_scan(root) && photo_gallery_count()==2);
    puts("PASS: stale selection/root rejection, remove failure, latest/last deletion, bounded catalog refill, missing file");
    return 0;
}
''')
    subprocess.run([str(lcc/'bin/lcc64.exe'), '-I'+str(lcc/'include64'), '-I'+str(work/'compat'), '-I'+str(work), '-Fotest.obj', 'test.c'], cwd=work, check=True)
    subprocess.run([str(lcc/'bin/lcclnk64.exe'), '-subsystem', 'console', '-L'+str(lcc/'lib64'), '-o', 'test.exe', 'test.obj'], cwd=work, check=True)
    card=work/'card';card.mkdir()
    subprocess.run([str(work/'test.exe'), str(card).replace('\\','/')], cwd=work, check=True)
