#include <windows.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "log.h"

int WINAPI WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR command, int show)
{
    (void)instance;
    (void)previous;
    (void)command;
    (void)show;
    if (__argc != 2 && __argc != 3)
        return 1;
    int old_out = _fileno(stdout), old_err = _fileno(stderr);
    wchar_t error[NABBIT_LOG_ERROR_CAP];
    if (!nabbit_log_init(error)) {
        fwprintf(stderr, L"%ls\n", error);
        return 2;
    }
    fprintf(stderr, "initial descriptors: %d %d; console: %d\n", old_out, old_err,
            GetConsoleWindow() != NULL);
    fprintf(stderr, "stderr:%s\n", __argv[1]);
    printf("stdout:%s\n", __argv[1]);
    const char *native = "native stderr\n";
    DWORD written;
    if (!WriteFile(GetStdHandle(STD_ERROR_HANDLE), native, (DWORD)strlen(native), &written, NULL)
        || written != strlen(native))
        return 3;
    if (__argc == 3 && !strcmp(__argv[2], "hold")) {
        fputs("ready\n", stderr);
        FILE *ready = fopen("writer.ready", "wb");
        if (!ready || fclose(ready))
            return 4;
        Sleep(INFINITE);
    }
    return 0;
}
