#include <errno.h>
#include <string.h>
#include <unistd.h>
#include <stdio.h>

#include "desktop.h"
#include "host_files.h"

bool desktop_device_font(unsigned index, char *path, size_t capacity, unsigned *face)
{
    static const struct {
        const char *path;
        unsigned face;
    } fonts[] = {
        {"/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", 2},
        {"/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc", 0},
    };
    if (index >= SDL_arraysize(fonts))
        return false;
    *face = fonts[index].face;
    return SDL_strlcpy(path, fonts[index].path, capacity) < capacity;
}

unsigned long desktop_process_id(void)
{
    return (unsigned long)getpid();
}

void desktop_open_user_folder(SDL_Window *window, const char *name)
{
    char path[HOST_UTF8_PATH_CAP];
    (void)window;
    if (!nabbit_user_subdirectory(name, path, sizeof path)) {
        fprintf(stderr, "[window] cannot open user folder: %s\n", strerror(errno));
        return;
    }
    const char *args[] = {"xdg-open", path, NULL};
    SDL_PropertiesID properties = SDL_CreateProperties();
    SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)args);
    SDL_SetBooleanProperty(properties, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
    SDL_Process *process = SDL_CreateProcessWithProperties(properties);
    SDL_DestroyProperties(properties);
    if (process)
        SDL_DestroyProcess(process);
    else
        fprintf(stderr, "[window] cannot open user folder: %s\n", SDL_GetError());
}
