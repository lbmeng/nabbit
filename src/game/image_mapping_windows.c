#include <windows.h>

#include "image_mapping.h"
#include "rt.h"

const uint8_t *map_storage_image(const char *path, const char *name, bool optional,
                                 uint64_t *length)
{
    wchar_t wide[4096];
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide, 4096))
        FATAL("invalid UTF-8 RomFS path\n");
    HANDLE file = CreateFileW(wide, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        DWORD error = GetLastError();
        if (optional && (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND))
            return NULL;
        FATAL("cannot open RomFS %s (Windows error %lu)\n", name, error);
    }
    LARGE_INTEGER size;
    if (!GetFileSizeEx(file, &size) || size.QuadPart < (LONGLONG)sizeof(RomFsHeader))
        FATAL("invalid RomFS image size\n");
    HANDLE mapping = CreateFileMappingW(file, NULL, PAGE_READONLY, 0, 0, NULL);
    if (!mapping)
        FATAL("cannot map RomFS storage\n");
    const uint8_t *data = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
    CloseHandle(mapping);
    CloseHandle(file);
    if (!data)
        FATAL("cannot map RomFS storage view\n");
    *length = (uint64_t)size.QuadPart;
    return data;
}

void unmap_storage_image(const uint8_t *data, uint64_t length)
{
    (void)length;
    UnmapViewOfFile(data);
}
