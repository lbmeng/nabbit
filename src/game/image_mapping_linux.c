#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "image_mapping.h"
#include "rt.h"

const uint8_t *map_storage_image(const char *path, const char *name, bool optional,
                                 uint64_t *length)
{
    int file = open(path, O_RDONLY | O_CLOEXEC);
    if (file < 0) {
        if (optional && errno == ENOENT)
            return NULL;
        FATAL("cannot open RomFS %s: %s\n", name, strerror(errno));
    }
    struct stat st;
    if (fstat(file, &st) || !S_ISREG(st.st_mode) || st.st_size < (off_t)sizeof(RomFsHeader))
        FATAL("invalid RomFS image size\n");
    uint64_t image_length = (uint64_t)st.st_size;
    const uint8_t *data = mmap(NULL, image_length, PROT_READ, MAP_PRIVATE, file, 0);
    close(file);
    if (data == MAP_FAILED)
        FATAL("cannot map RomFS storage view\n");
    *length = image_length;
    return data;
}

void unmap_storage_image(const uint8_t *data, uint64_t length)
{
    munmap((void *)data, length);
}
