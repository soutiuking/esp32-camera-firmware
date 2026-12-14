// Compile the actual storage implementation with injected I/O failures.
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../main/photo_store.h"

static int s_write_failure;
static int s_sync_failure;
static int s_rename_failure;
static int s_short_writes;
static int s_interrupt_once;

static ssize_t injected_write(int fd, const void *data, size_t size)
{
    if (s_interrupt_once) { s_interrupt_once = 0; errno = EINTR; return -1; }
    if (s_write_failure) { errno = ENOSPC; return -1; }
    if (s_short_writes && size > 7) { size = 7; }
    return write(fd, (void *)data, size);
}
static int injected_fsync(int fd)
{
    if (s_sync_failure) { errno = EIO; return -1; }
    return fsync(fd);
}
static int injected_rename(const char *source, const char *destination)
{
    if (s_rename_failure) { errno = EIO; return -1; }
    return rename(source, destination);
}

#undef fsync
#define write injected_write
#define fsync injected_fsync
#define rename injected_rename
#include "../main/photo_store.c"
#undef write
#undef fsync
#undef rename

static uint8_t s_jpeg[32772];
static char s_root[128];

static bool exists(const char *path)
{
    struct stat info;
    return stat(path, &info) == 0;
}

static void expect_bytes(const char *path, const uint8_t *bytes, size_t size)
{
    FILE *file = fopen(path, "rb");
    assert(file);
    for (size_t i = 0; i < size; ++i) { assert(fgetc(file) == bytes[i]); }
    assert(fgetc(file) == EOF);
    assert(fclose(file) == 0);
}

static void write_fixture(const char *path, const char *data)
{
    FILE *file = fopen(path, "wb");
    assert(file);
    assert(fwrite(data, 1, strlen(data), file) == strlen(data));
    assert(fclose(file) == 0);
}

static void join_path(char *path, size_t capacity, const char *parent, const char *name)
{
    size_t parent_len = strlen(parent), name_len = strlen(name);
    assert(parent_len + name_len + 2 <= capacity);
    memcpy(path, parent, parent_len);
    path[parent_len] = '/';
    memcpy(path + parent_len + 1, name, name_len + 1);
}

static void reset_store(photo_store_t *store, const char *test_name)
{
    char path[128];
    join_path(path, sizeof(path), s_root, test_name);
    assert(photo_store_init(store, path) == 0);
}

#include "../main/photo_thumbnail_format.h"

int main(int argc, char **argv)
{
    assert(argc == 2 && strlen(argv[1]) < sizeof(s_root) - 32);
    strcpy(s_root, argv[1]);
    for (size_t i = 0; i < sizeof(s_jpeg); ++i) { s_jpeg[i] = (uint8_t)i; }
    s_jpeg[0] = 0xff; s_jpeg[1] = 0xd8;
    s_jpeg[sizeof(s_jpeg) - 2] = 0xff; s_jpeg[sizeof(s_jpeg) - 1] = 0xd9;
    photo_store_t store;
    photo_saved_t saved;

    reset_store(&store, "boot");
    assert(!exists(store.root));
    assert(photo_store_save(&store, s_jpeg + 2, 10, &saved) == EINVAL);
    assert(!exists(store.root));
    int first_result = photo_store_save(&store, s_jpeg, sizeof(s_jpeg), &saved);
    if (first_result) { fprintf(stderr, "First save error: %d (%s)\n", first_result, strerror(first_result)); }
    assert(first_result == 0);
    assert(saved.session == 1 && saved.photo == 1);
    expect_bytes(saved.path, s_jpeg, sizeof(s_jpeg));
    assert(photo_store_save(&store, s_jpeg, sizeof(s_jpeg), &saved) == 0);
    assert(saved.session == 1 && saved.photo == 2);
    assert(photo_store_init(&store, store.root) == 0); // Reboot with same card.
    assert(photo_store_save(&store, s_jpeg, sizeof(s_jpeg), &saved) == 0);
    assert(saved.session == 2 && saved.photo == 1);
    puts("PASS: lazy creation, invalid JPEG, grouping, reboot numbering, exact bytes");

    reset_store(&store, "rollback");
    s_write_failure = 1;
    assert(photo_store_save(&store, s_jpeg, sizeof(s_jpeg), &saved) == ENOSPC);
    assert(store.session == 0);
    char session_path[256];
    join_path(session_path, sizeof(session_path), store.root, "SESSION_000001");
    assert(!exists(session_path));
    s_write_failure = 0;
    s_sync_failure = 1;
    assert(photo_store_save(&store, s_jpeg, sizeof(s_jpeg), &saved) == EIO);
    assert(store.session == 0 && !exists(session_path));
    s_sync_failure = 0;
    s_rename_failure = 1;
    assert(photo_store_save(&store, s_jpeg, sizeof(s_jpeg), &saved) == EIO);
    assert(store.session == 0 && !exists(session_path));
    s_rename_failure = 0;
    s_short_writes = 1; s_interrupt_once = 1;
    assert(photo_store_save(&store, s_jpeg, sizeof(s_jpeg), &saved) == 0);
    assert(saved.session == 1 && saved.photo == 1);
    expect_bytes(saved.path, s_jpeg, sizeof(s_jpeg));
    s_short_writes = 0;
    puts("PASS: full card, sync/rename errors, empty-directory cleanup, short write/EINTR");

    char previous[256];
    strcpy(previous, saved.path);
    s_write_failure = 1;
    assert(photo_store_save(&store, s_jpeg, sizeof(s_jpeg), &saved) == ENOSPC);
    assert(store.session == 1 && store.next_photo == 2);
    expect_bytes(previous, s_jpeg, sizeof(s_jpeg));
    s_write_failure = 0;
    char collision[256];
    join_path(collision, sizeof(collision), store.session_dir, "IMG_000001_000002.JPG");
    write_fixture(collision, "keep-existing");
    join_path(collision, sizeof(collision), store.session_dir, "IMG_000001_000003.TMP");
    write_fixture(collision, "keep-interrupted");
    assert(photo_store_save(&store, s_jpeg, sizeof(s_jpeg), &saved) == 0);
    assert(saved.photo == 4);
    expect_bytes(collision, (const uint8_t *)"keep-interrupted", 16);
    join_path(collision, sizeof(collision), store.session_dir, "IMG_000001_000002.JPG");
    expect_bytes(collision, (const uint8_t *)"keep-existing", 13);
    store.next_photo = PHOTO_COUNTER_MAX;
    assert(photo_store_save(&store, s_jpeg, sizeof(s_jpeg), &saved) == 0);
    assert(saved.photo == PHOTO_COUNTER_MAX);
    assert(photo_store_save(&store, s_jpeg, sizeof(s_jpeg), &saved) == ENOSPC);
    puts("PASS: preserve old photos, skip existing JPG/TMP, photo counter boundary");

    reset_store(&store, "session_limit");
    assert(ensure_directory(store.root) == 0);
    join_path(collision, sizeof(collision), store.root, "SESSION_999999");
    assert(ensure_directory(collision) == 0);
    assert(photo_store_save(&store, s_jpeg, sizeof(s_jpeg), &saved) == ENOSPC);
    reset_store(&store, "bad_root");
    write_fixture(store.root, "not-a-directory");
    assert(photo_store_save(&store, s_jpeg, sizeof(s_jpeg), &saved) == ENOTDIR);
    assert(photo_store_init(NULL, "x") == EINVAL);
    assert(photo_store_init(&store, "") == EINVAL);
    char long_root[140]; memset(long_root, 'a', sizeof(long_root)); long_root[139] = 0;
    assert(photo_store_init(&store, long_root) == ENAMETOOLONG);
    puts("PASS: session counter boundary, file as root, invalid parameters");
    reset_store(&store,"orientation");
    assert(photo_store_save_oriented(&store,s_jpeg,sizeof(s_jpeg),4,&saved)==EINVAL);
    assert(!exists(store.root));
    static const unsigned exif[]={1,6,3,8};
    for(unsigned turn=0;turn<4;++turn) {
        s_short_writes=1;s_interrupt_once=1;
        assert(photo_store_save_oriented(&store,s_jpeg,sizeof(s_jpeg),turn,&saved)==0);
        s_short_writes=0;
        FILE *file=fopen(saved.path,"rb");assert(file);
        uint8_t prefix[38];assert(fread(prefix,1,38,file)==38);
        assert(prefix[0]==255 && prefix[1]==216 && prefix[2]==255 && prefix[3]==225);
        assert(prefix[30]==0 && prefix[31]==exif[turn]);
        for(size_t i=2;i<sizeof(s_jpeg);++i)assert(fgetc(file)==s_jpeg[i]);
        assert(fgetc(file)==EOF);rewind(file);assert(photo_orientation_read(file)==turn);
        assert(ftell(file)==0);fclose(file);
    }
    s_write_failure=1;
    assert(photo_store_save_oriented(&store,s_jpeg,sizeof(s_jpeg),3,&saved)==ENOSPC);
    s_write_failure=0;
    assert(store.next_photo==5);
    puts("PASS: EXIF capture angles, unchanged JPEG scan bytes, short writes/EINTR and failure rollback");
    assert(photo_store_save_oriented(&store,s_jpeg,sizeof(s_jpeg),3,&saved)==0);
    uint8_t thumb[64];
    for(size_t i=0;i<sizeof(thumb);++i)thumb[i]=(uint8_t)i;
    thumb[0]=0xff;thumb[1]=0xd8;thumb[sizeof(thumb)-2]=0xff;thumb[sizeof(thumb)-1]=0xd9;
    char thumb_path[PHOTO_PATH_MAX];
    assert(photo_thumbnail_path(saved.path,thumb_path,sizeof(thumb_path)));
    assert(photo_store_save_thumbnail(saved.path,thumb,sizeof(thumb))==0);
    expect_bytes(thumb_path,thumb,sizeof(thumb));
    assert(photo_store_save_thumbnail(saved.path,thumb,sizeof(thumb))==EEXIST);
    assert(photo_store_save_thumbnail(saved.path,s_jpeg,sizeof(s_jpeg))==EINVAL);
    puts("PASS: deterministic THM sidecar, original untouched, duplicate rejection and size bound");
    return 0;
}
