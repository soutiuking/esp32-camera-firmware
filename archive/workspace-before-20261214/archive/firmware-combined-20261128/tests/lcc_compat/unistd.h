// Host tests only. The target firmware uses ESP-IDF's POSIX implementation.
#pragma once
#include <io.h>
#include <direct.h>
#include <fcntl.h>
#include <windows.h>
#include <errno.h>
#include <sys/stat.h>

typedef long long ssize_t;
#ifndef ENAMETOOLONG
#define ENAMETOOLONG 36
#endif
#define O_WRONLY _O_WRONLY
#define O_CREAT _O_CREAT
#define O_EXCL _O_EXCL

static int host_stat(const char *path, struct stat *info)
{
    DWORD attributes = GetFileAttributesA(path);
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        DWORD error = GetLastError();
        errno = (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) ? ENOENT : EACCES;
        return -1;
    }
    memset(info, 0, sizeof(*info));
    info->st_mode = (attributes & FILE_ATTRIBUTE_DIRECTORY) ? S_IFDIR : S_IFREG;
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (GetFileAttributesExA(path,GetFileExInfoStandard,&data)) {
        info->st_size=((long long)data.nFileSizeHigh<<32)|data.nFileSizeLow;
    }
    return 0;
}
#define stat(path, info) host_stat(path, info)

static int host_mkdir(const char *path, int mode)
{
    (void)mode;
    if (CreateDirectoryA(path, NULL)) { return 0; }
    DWORD error = GetLastError();
    errno = error == ERROR_ALREADY_EXISTS ? EEXIST :
            error == ERROR_PATH_NOT_FOUND ? ENOENT : EACCES;
    return -1;
}
static int host_open(const char *path, int flags, int mode)
{
    (void)mode;
    if ((flags & O_EXCL) && GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) {
        errno = EEXIST;
        return -1;
    }
    return open((char *)path, flags | O_BINARY, S_IREAD | S_IWRITE);
}
static int host_rmdir(const char *path)
{
    if (RemoveDirectoryA(path)) { return 0; }
    errno = EACCES;
    return -1;
}
static int host_unlink(const char *path)
{
    if (DeleteFileA(path)) { return 0; }
    errno = EACCES;
    return -1;
}
static int host_fsync(int fd)
{
    // LCC has no fsync; a successful commit is stubbed only for host tests.
    // The failure path is separately injected. Real durability needs SD tests.
    (void)fd;
    return 0;
}
#define mkdir host_mkdir
#define rmdir host_rmdir
#define open host_open
#undef unlink
#define unlink host_unlink
#define fsync host_fsync
