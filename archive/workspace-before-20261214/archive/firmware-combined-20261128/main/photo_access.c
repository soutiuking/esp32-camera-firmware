#include "photo_access.h"
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static uint32_t digits(const char *value)
{
    uint32_t n = 0;
    for (int i=0; i<6; ++i) {
        if (value[i]<'0' || value[i]>'9') { return 0; }
        n=n*10+value[i]-'0';
    }
    return n;
}
int photo_id_parse(const char *id, uint32_t *session, uint32_t *number)
{
    if (!id || strlen(id)!=36 || strncmp(id,"SESSION_",8) || id[14]!='/' ||
        strncmp(id+15,"IMG_",4) || id[25]!='_' || strcmp(id+32,".JPG")) { return EINVAL; }
    uint32_t batch=digits(id+8), file_batch=digits(id+19), n=digits(id+26);
    if (!batch || batch!=file_batch || !n) { return EINVAL; }
    *session=batch; *number=n; return 0;
}
int photo_id_path(const char *root, const char *id, char *path, size_t size)
{
    uint32_t batch, number;
    if (photo_id_parse(id,&batch,&number)) { return EINVAL; }
    int n=snprintf(path,size,"%s/%s",root,id);
    return n<0 || (size_t)n>=size ? ENAMETOOLONG : 0;
}
static int newer(const photo_entry_t *a, const photo_entry_t *b)
{ return a->session>b->session || (a->session==b->session && a->number>b->number); }

int photo_list_page(const char *root,uint32_t before_session,uint32_t before_number,
                    photo_entry_t *entries,int *count,int *more)
{
    *count=0; *more=0;
    DIR *sessions=opendir(root);
    if (!sessions) { return errno==ENOENT ? 0 : (errno ? errno : EIO); }
    struct dirent *directory;
    while ((directory=readdir(sessions))) {
        if (strlen(directory->d_name)!=14 || strncmp(directory->d_name,"SESSION_",8)) { continue; }
        uint32_t batch=digits(directory->d_name+8);
        if (!batch) { continue; }
        char folder[256];
        int len=snprintf(folder,sizeof(folder),"%s/%s",root,directory->d_name);
        if (len<0 || len>=sizeof(folder)) { continue; }
        DIR *files=opendir(folder);
        if (!files) { continue; }
        struct dirent *file;
        while ((file=readdir(files))) {
            if (strlen(file->d_name)!=21) { continue; }
            char id[64], path[256];
            snprintf(id,sizeof(id),"SESSION_%06lu/%.21s",(unsigned long)batch,file->d_name);
            uint32_t session,number;
            if (photo_id_parse(id,&session,&number)) { continue; }
            if (before_session && (session>before_session || (session==before_session && number>=before_number))) { continue; }
            if (photo_id_path(root,id,path,sizeof(path))) { continue; }
            struct stat st;
            if (stat(path,&st) || !S_ISREG(st.st_mode)) { continue; }
            photo_entry_t item;
            item.session=session; item.number=number; item.bytes=(uint32_t)st.st_size;
            int position=0;
            while (position<*count && newer(&entries[position],&item)) { ++position; }
            if (*count==PHOTO_WEB_PAGE) { *more=1; }
            if (position>=PHOTO_WEB_PAGE) { continue; }
            int end=*count<PHOTO_WEB_PAGE ? (*count)++ : PHOTO_WEB_PAGE-1;
            for (int i=end; i>position; --i) { entries[i]=entries[i-1]; }
            entries[position]=item;
        }
        closedir(files);
    }
    closedir(sessions); return 0;
}
