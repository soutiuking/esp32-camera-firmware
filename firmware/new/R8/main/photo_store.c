#include "photo_store.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "photo_thumbnail_format.h"

static int io_error(void) { return errno ? errno : EIO; }

int photo_store_init(photo_store_t *store, const char *root)
{
    if (!store || !root || !root[0]) {
        return EINVAL;
    }
    size_t len = strlen(root);
    if (len >= sizeof(store->root)) {
        return ENAMETOOLONG;
    }
    // Accept reinitialization with store->root as the input string.
    char root_copy[sizeof(store->root)];
    memcpy(root_copy, root, len + 1);
    memset(store, 0, sizeof(*store));
    memcpy(store->root, root_copy, len + 1);
    while (len > 1 && store->root[len - 1] == '/') {
        store->root[--len] = '\0';
    }
    store->next_photo = 1;
    return 0;
}

static int ensure_directory(const char *path)
{
    if (mkdir(path, 0775) == 0) {
        return 0;
    }
    if (errno != EEXIST) {
        return io_error();
    }
    struct stat info;
    if (stat(path, &info) != 0) {
        return io_error();
    }
    return S_ISDIR(info.st_mode) ? 0 : ENOTDIR;
}

static uint32_t parse_session(const char *name)
{
    if (strlen(name) != 14 || strncmp(name, "SESSION_", 8) != 0) {
        return 0;
    }
    uint32_t value = 0;
    for (int i = 8; i < 14; ++i) {
        if (name[i] < '0' || name[i] > '9') {
            return 0;
        }
        value = value * 10 + (name[i] - '0');
    }
    return value;
}

static int begin_session(photo_store_t *store)
{
    int err = ensure_directory(store->root);
    if (err) {
        return err;
    }
    DIR *dir = opendir(store->root);
    if (!dir) {
        return io_error();
    }
    uint32_t maximum = 0;
    struct dirent *entry;
    errno = 0;
    while ((entry = readdir(dir)) != NULL) {
        uint32_t value = parse_session(entry->d_name);
        if (value > maximum) {
            maximum = value;
        }
    }
    err = errno;
    if (closedir(dir) != 0 && !err) {
        err = io_error();
    }
    if (err) {
        return err;
    }
    for (uint32_t next = maximum + 1; next <= PHOTO_COUNTER_MAX; ++next) {
        int len = snprintf(store->session_dir, sizeof(store->session_dir),
                           "%s/SESSION_%06lu", store->root, (unsigned long)next);
        if (len < 0 || (size_t)len >= sizeof(store->session_dir)) {
            return ENAMETOOLONG;
        }
        if (mkdir(store->session_dir, 0775) == 0) {
            store->session = next;
            store->next_photo = 1;
            return 0;
        }
        if (errno != EEXIST) {
            return io_error();
        }
    }
    return ENOSPC;
}

static void rollback_empty_session(photo_store_t *store, bool created)
{
    if (created && rmdir(store->session_dir) == 0) {
        store->session = 0;
        store->session_dir[0] = '\0';
        store->next_photo = 1;
    }
}

static int path_exists(const char *path, bool *exists)
{
    struct stat info;
    if (stat(path, &info) == 0) {
        *exists = true;
        return 0;
    }
    if (errno == ENOENT) {
        *exists = false;
        return 0;
    }
    return io_error();
}

#include "photo_orientation.h"

static int write_all(int fd,const uint8_t *bytes,size_t size)
{
    size_t offset=0;
    while(offset<size) {
        size_t chunk=size-offset;if(chunk>16384)chunk=16384;
        ssize_t wrote=write(fd,bytes+offset,chunk);
        if(wrote<0 && errno==EINTR)continue;
        if(wrote<=0)return wrote<0?io_error():EIO;
        offset+=(size_t)wrote;
    }
    return 0;
}

static int save_impl(photo_store_t *store,const uint8_t *jpeg,size_t size,
                     bool oriented,unsigned turns,photo_saved_t *saved)
{
    if (!store || !store->root[0] || !jpeg || !saved || size < 4 ||
        jpeg[0] != 0xff || jpeg[1] != 0xd8 ||
        jpeg[size - 2] != 0xff || jpeg[size - 1] != 0xd9 || turns>3) {
        return EINVAL;
    }
    memset(saved, 0, sizeof(*saved));
    bool created = store->session == 0;
    int err = 0;
    if (created && (err = begin_session(store)) != 0) {
        return err;
    }

    char final_path[PHOTO_PATH_MAX], temp_path[PHOTO_PATH_MAX];
    uint32_t number;
    int fd = -1;
    bool owns_temp = false;
    for (number = store->next_photo; number <= PHOTO_COUNTER_MAX; ++number) {
        int n = snprintf(final_path, sizeof(final_path), "%s/IMG_%06lu_%06lu.JPG",
                         store->session_dir, (unsigned long)store->session,
                         (unsigned long)number);
        if (n < 0 || (size_t)n >= sizeof(final_path)) {
            err = ENAMETOOLONG;
            goto fail;
        }
        memcpy(temp_path, final_path, (size_t)n + 1);
        memcpy(temp_path + n - 3, "TMP", 3);
        bool exists=false;
        err = path_exists(final_path, &exists);
        if (err) {
            goto fail;
        }
        if (exists) {
            continue;
        }
        fd = open(temp_path, O_WRONLY | O_CREAT | O_EXCL, 0644);
        if (fd >= 0) {
            owns_temp = true;
            break;
        }
        if (errno != EEXIST) {
            err = io_error();
            goto fail;
        }
    }
    if (fd < 0) {
        err = ENOSPC;
        goto fail;
    }

    if(oriented) {
        uint8_t prefix[PHOTO_ORIENTATION_PREFIX_BYTES];
        photo_orientation_prefix(prefix,turns);
        err=write_all(fd,prefix,sizeof(prefix));
        if(err)goto fail;
    }
    err=write_all(fd,jpeg+(oriented?2:0),size-(oriented?2:0));
    if(err)goto fail;
    if (fsync(fd) != 0) {
        err = io_error();
        goto fail;
    }
    if (close(fd) != 0) {
        fd = -1;
        err = io_error();
        goto fail;
    }
    fd = -1;

    // The application is the sole filesystem writer. Check again to avoid
    // replacing a file that appeared while the temporary file was written.
    bool exists=false;
    err = path_exists(final_path, &exists);
    if (err || exists) {
        if (!err) {
            err = EEXIST;
        }
        goto fail;
    }
    if (rename(temp_path, final_path) != 0) {
        err = io_error();
        goto fail;
    }
    memcpy(saved->path, final_path, strlen(final_path) + 1);
    saved->session = store->session;
    saved->photo = number;
    store->next_photo = number + 1;
    return 0;

fail:
    if (fd >= 0) {
        close(fd);
    }
    if (owns_temp) {
        unlink(temp_path);
    }
    rollback_empty_session(store, created);
    return err ? err : EIO;
}

int photo_store_save(photo_store_t *store,const uint8_t *jpeg,size_t size,photo_saved_t *saved)
{ return save_impl(store,jpeg,size,false,0,saved); }

int photo_store_save_oriented(photo_store_t *store,const uint8_t *jpeg,size_t size,
                              unsigned turns,photo_saved_t *saved)
{ return save_impl(store,jpeg,size,true,turns,saved); }

int photo_store_save_thumbnail(const char *photo_path,const uint8_t *jpeg,size_t size)
{
    if (!photo_path || !jpeg || size < 4 || size > PHOTO_THUMB_MAX_BYTES ||
        jpeg[0] != 0xff || jpeg[1] != 0xd8 ||
        jpeg[size - 2] != 0xff || jpeg[size - 1] != 0xd9) {
        return EINVAL;
    }
    char final_path[PHOTO_PATH_MAX], temp_path[PHOTO_PATH_MAX];
    if (!photo_thumbnail_path(photo_path, final_path, sizeof(final_path))) {
        return EINVAL;
    }
    size_t length = strlen(final_path);
    memcpy(temp_path, final_path, length + 1);
    // Never reuse the original's IMG_*.TMP name, which can still be present
    // after an interrupted save. The sidecar temp uses its own suffix.
    temp_path[length - 1] = 'T';
    int fd = open(temp_path, O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (fd < 0) { return io_error(); }
    int err = write_all(fd, jpeg, size);
    if (!err && fsync(fd) != 0) { err = io_error(); }
    if (close(fd) != 0 && !err) { err = io_error(); }
    if (!err) {
        bool exists = false;
        err = path_exists(final_path, &exists);
        if (err || exists) { if (!err) { err = EEXIST; } }
    }
    if (!err && rename(temp_path, final_path) != 0) { err = io_error(); }
    if (err) { unlink(temp_path); }
    return err;
}
