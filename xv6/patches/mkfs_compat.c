#include <stddef.h>
#include <stdarg.h>
#include <fcntl.h>
#include <io.h>
#include <string.h>

void bzero(void *destination, size_t length)
{
    if (destination != NULL) {
        memset(destination, 0, length);
    }
}

void bcopy(const void *source, void *destination, size_t length)
{
    if (source != NULL && destination != NULL && length != 0u) {
        memmove(destination, source, length);
    }
}

char *index(const char *text, int character)
{
    return strchr(text, character);
}

int mkfs_open_readonly(const char *path)
{
    return _open(path, _O_RDONLY | _O_BINARY);
}

int mkfs_open_truncate(const char *path, int mode)
{
    return _open(path, _O_RDWR | _O_CREAT | _O_TRUNC | _O_BINARY, mode);
}
