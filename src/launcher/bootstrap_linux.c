#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "application_icon.h"
#include "launcher_locale.h"

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--print-icon")) {
        if (fwrite(nabbit_icon_png, 1, nabbit_icon_size, stdout) != nabbit_icon_size)
            return 1;
        return fflush(stdout) != 0;
    }

    bool chinese = launcher_uses_chinese();
    // Use the installed tree even when invoked through a desktop shortcut
    char executable[PATH_MAX];
    ssize_t size = readlink("/proc/self/exe", executable, sizeof executable);
    if (size <= 0 || (size_t)size >= sizeof executable) {
        fputs(chinese ? "Nabbit 启动器：无法定位软件包。\n"
                      : "Nabbit Launcher: cannot locate the package\n",
              stderr);
        return 1;
    }
    executable[size] = 0;
    char *separator = strrchr(executable, '/');
    if (!separator)
        return 1;
    separator[1] = 0;
    if (chdir(executable) != 0) {
        perror(chinese ? "Nabbit 启动器：无法打开软件包" : "Nabbit Launcher: cannot open package");
        return 1;
    }

    umask(0077);
    // Keep Tk's script search independent of the desktop installation
    char library[PATH_MAX];
    const char *paths[] = {"runtime/tcltk/tcl8.6", "runtime/tcltk/tk8.6"};
    const char *variables[] = {"TCL_LIBRARY", "TK_LIBRARY"};
    for (size_t i = 0; i < 2; ++i) {
        int n = snprintf(library, sizeof library, "%s%s", executable, paths[i]);
        if (n < 0 || (size_t)n >= sizeof library || setenv(variables[i], library, 1) != 0) {
            fputs(chinese ? "Nabbit 启动器：无法配置 Tcl/Tk。\n"
                          : "Nabbit Launcher: cannot configure Tcl/Tk\n",
                  stderr);
            return 1;
        }
    }
    const char *python = "runtime/python/bin/python3";
    execl(python, python, "-I", "-B", "source/tools/launcher.py", (char *)NULL);
    perror(chinese ? "Nabbit 启动器：无法启动随附的 Python"
                   : "Nabbit Launcher: cannot start bundled Python");
    return 1;
}
