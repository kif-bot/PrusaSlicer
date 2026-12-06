// Makes the file system reject names with the byte 0xFF (not valid UTF-8) with EILSEQ, as APFS
// does. Build: cc -shared -fPIC -o reject_invalid_utf8.so reject_invalid_utf8.c -ldl
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

static int invalid(const char* path) { return path && strchr(path, '\xff') != NULL; }

#define NEXT(name) ((__typeof__(&name)) dlsym(RTLD_NEXT, #name))

int mkdir(const char* path, mode_t mode)
{
    if (invalid(path)) { errno = EILSEQ; return -1; }
    return NEXT(mkdir)(path, mode);
}

int symlink(const char* target, const char* path)
{
    if (invalid(path)) { errno = EILSEQ; return -1; }
    return NEXT(symlink)(target, path);
}

#define OPEN_LIKE(name)                                                                            \
    int name(const char* path, int flags, ...)                                                     \
    {                                                                                              \
        va_list ap; va_start(ap, flags); mode_t mode = va_arg(ap, mode_t); va_end(ap);            \
        if (invalid(path) && (flags & O_CREAT)) { errno = EILSEQ; return -1; }                     \
        return NEXT(name)(path, flags, mode);                                                      \
    }
OPEN_LIKE(open)
OPEN_LIKE(open64)

#define OPENAT_LIKE(name)                                                                          \
    int name(int dir, const char* path, int flags, ...)                                            \
    {                                                                                              \
        va_list ap; va_start(ap, flags); mode_t mode = va_arg(ap, mode_t); va_end(ap);            \
        if (invalid(path) && (flags & O_CREAT)) { errno = EILSEQ; return -1; }                     \
        return NEXT(name)(dir, path, flags, mode);                                                 \
    }
OPENAT_LIKE(openat)
OPENAT_LIKE(openat64)

#define FOPEN_LIKE(name)                                                                           \
    FILE* name(const char* path, const char* mode)                                                 \
    {                                                                                              \
        if (invalid(path) && mode && (mode[0] == 'w' || mode[0] == 'a')) { errno = EILSEQ; return NULL; } \
        return NEXT(name)(path, mode);                                                             \
    }
FOPEN_LIKE(fopen)
FOPEN_LIKE(fopen64)
