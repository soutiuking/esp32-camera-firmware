// Host tests only: small directory iterator for the LCC Windows compiler.
#pragma once
#include <windows.h>
#include <errno.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

struct dirent { char d_name[MAX_PATH]; };
typedef struct {
    HANDLE handle;
    WIN32_FIND_DATAA data;
    int first;
    struct dirent entry;
} DIR;

static DIR *opendir(const char *path)
{
    DIR *dir = calloc(1, sizeof(*dir));
    if (!dir) { errno = ENOMEM; return NULL; }
    char pattern[MAX_PATH];
    snprintf(pattern, sizeof(pattern), "%s/*", path);
    dir->handle = FindFirstFileA(pattern, &dir->data);
    if (dir->handle == INVALID_HANDLE_VALUE) {
        free(dir); errno = ENOENT; return NULL;
    }
    dir->first = 1;
    return dir;
}

static struct dirent *readdir(DIR *dir)
{
    if (!dir->first && !FindNextFileA(dir->handle, &dir->data)) {
        errno = GetLastError() == ERROR_NO_MORE_FILES ? 0 : EIO;
        return NULL;
    }
    dir->first = 0;
    strcpy(dir->entry.d_name, dir->data.cFileName);
    return &dir->entry;
}

static int closedir(DIR *dir)
{
    BOOL result = FindClose(dir->handle);
    free(dir);
    if (!result) { errno = EIO; return -1; }
    return 0;
}
