#include "photo_gallery.h"
#include "photo_access.h"
#include "photo_thumbnail_format.h"
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifndef ECANCELED
#define ECANCELED EINTR
#endif

// Bounded catalog: retain the most recent 96 images, never all file contents.
static gallery_item_t s_items[PHOTO_GALLERY_LIMIT];
static int s_count;
static int compare(const void *left, const void *right)
{
    const gallery_item_t *a = left, *b = right;
    if (a->info.session != b->info.session) { return a->info.session < b->info.session ? -1 : 1; }
    return a->info.number < b->info.number ? -1 : a->info.number > b->info.number;
}
static unsigned parse_digits(const char *p, int n)
{
    unsigned value = 0;
    for (int i = 0; i < n; ++i) {
        if (p[i] < '0' || p[i] > '9') { return 0; }
        value = value * 10 + p[i] - '0';
    }
    return value;
}
int photo_gallery_scan_cancelable(const char *root,photo_gallery_cancel_fn cancel,void *context)
{
    s_count = 0;
    DIR *sessions = opendir(root);
    if (!sessions) { return errno == ENOENT ? 0 : (errno ? errno : EIO); }
    struct dirent *session;
    while ((session = readdir(sessions))) {
        if (cancel && cancel(context)) { closedir(sessions); s_count = 0; return ECANCELED; }
        if (strlen(session->d_name) != 14 || strncmp(session->d_name, "SESSION_", 8)) { continue; }
        unsigned batch = parse_digits(session->d_name + 8, 6);
        if (!batch) { continue; }
        char directory[PHOTO_PATH_MAX];
        int n = snprintf(directory, sizeof(directory), "%s/%s", root, session->d_name);
        if (n < 0 || n >= sizeof(directory)) { continue; }
        DIR *photos = opendir(directory);
        if (!photos) { continue; }
        struct dirent *photo;
        while ((photo = readdir(photos))) {
            if (cancel && cancel(context)) { closedir(photos); closedir(sessions); s_count = 0; return ECANCELED; }
            const char *name = photo->d_name;
            if (strlen(name) != 21 || strncmp(name, "IMG_", 4) || name[10] != '_' || strcmp(name + 17, ".JPG")) { continue; }
            unsigned file_batch = parse_digits(name + 4, 6), number = parse_digits(name + 11, 6);
            if (file_batch != batch || !number) { continue; }
            gallery_item_t item;
            memset(&item, 0, sizeof(item));
            item.info.session = batch; item.info.number = number;
            n = snprintf(item.path, sizeof(item.path), "%s/%s", directory, name);
            if (n < 0 || n >= sizeof(item.path)) { continue; }
            struct stat st;
            if (stat(item.path, &st) || !S_ISREG(st.st_mode)) { continue; }
            if (s_count < PHOTO_GALLERY_LIMIT) { s_items[s_count++] = item; }
            else if (compare(&item, &s_items[0]) > 0) { s_items[0] = item; }
            qsort(s_items, s_count, sizeof(s_items[0]), compare);
        }
        closedir(photos);
    }
    closedir(sessions);
    return 0;
}
int photo_gallery_scan(const char *root)
{ return photo_gallery_scan_cancelable(root,NULL,NULL); }
int photo_gallery_count(void) { return s_count; }
const gallery_item_t *photo_gallery_item(int index)
{ return index >= 0 && index < s_count ? &s_items[index] : NULL; }

int photo_gallery_delete(const char *root,int index,uint32_t session,uint32_t number)
{
    const gallery_item_t *item=photo_gallery_item(index);
    if(!item || item->info.session!=session || item->info.number!=number)return EINVAL;
    char id[64],path[PHOTO_PATH_MAX];
    snprintf(id,sizeof(id),"SESSION_%06lu/IMG_%06lu_%06lu.JPG",
             (unsigned long)session,(unsigned long)session,(unsigned long)number);
    int error=photo_id_path(root,id,path,sizeof(path));
    if(error)return error;
    if(strcmp(path,item->path))return EINVAL;
    struct stat st;
    if(stat(path,&st))return errno?errno:EIO;
    if(!S_ISREG(st.st_mode))return EINVAL;
    if(remove(path))return errno?errno:EIO;
    // The original is the source of truth. Remove its private preview sidecar
    // best-effort; a missing THM is normal for photos from older firmware.
    char thumbnail[PHOTO_PATH_MAX];
    if(photo_thumbnail_path(path,thumbnail,sizeof(thumbnail))) {
        (void)remove(thumbnail);
    }
    memmove(s_items+index,s_items+index+1,(s_count-index-1)*sizeof(s_items[0]));
    --s_count;
    return 0;
}
