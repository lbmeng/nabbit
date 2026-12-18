#ifdef _WIN32
#include <windows.h>
#include <io.h>
#else
#include <unistd.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "log.h"

#ifdef _WIN32
int WINAPI WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR command, int show)
{
    (void)instance;
    (void)previous;
    (void)command;
    (void)show;
    if (__argc != 2 && __argc != 3)
        return 1;
    int old_out = _fileno(stdout), old_err = _fileno(stderr);
    int argc = __argc;
    char **argv = __argv;
    int console = GetConsoleWindow() != NULL;
#else
int main(int argc, char **argv)
{
    if (argc != 2 && argc != 3)
        return 1;
    int old_out = fileno(stdout), old_err = fileno(stderr);
    int console = isatty(STDOUT_FILENO);
#endif
    wchar_t error[NABBIT_LOG_ERROR_CAP];
    if (!nabbit_log_init(error)) {
        fwprintf(stderr, L"%ls\n", error);
        return 2;
    }
    fprintf(stderr, "initial descriptors: %d %d; console: %d\n", old_out, old_err, console);
    fprintf(stderr, "stderr:%s\n", argv[1]);
    printf("stdout:%s\n", argv[1]);
    const char *native = "native stderr\n";
#ifdef _WIN32
    DWORD written;
    if (!WriteFile(GetStdHandle(STD_ERROR_HANDLE), native, (DWORD)strlen(native), &written, NULL)
        || written != strlen(native))
        return 3;
#else
    if (write(STDERR_FILENO, native, strlen(native)) != (ssize_t)strlen(native))
        return 3;
#endif
    if (argc == 3 && !strcmp(argv[2], "hold")) {
        fputs("ready\n", stderr);
        FILE *ready = fopen("writer.ready", "wb");
        if (!ready || fclose(ready))
            return 4;
#ifdef _WIN32
        Sleep(INFINITE);
#else
        pause();
#endif
    }
    return 0;
}
