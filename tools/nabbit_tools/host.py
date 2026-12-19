"""Native filenames shared by the launcher, preparation worker and releases."""

import os

WINDOWS = os.name == "nt"
EXE_SUFFIX = ".exe" if WINDOWS else ""
LIB_SUFFIX = ".dll" if WINDOWS else ".so"
GAME = "nabbit-game" + EXE_SUFFIX
DECODER = "nabbit-yaz0" + LIB_SUFFIX
CONFIG_LIBRARY = "runtime/nabbit-config" + LIB_SUFFIX
MINGW_CC = "x86_64-w64-mingw32-clang"
WINDOWS_COMPILERS = (MINGW_CC + ".exe", MINGW_CC + "++.exe")
LINUX_COMPILERS = ("clang", "clang++")
COMPILERS = WINDOWS_COMPILERS if WINDOWS else LINUX_COMPILERS
LINUX_LINKER = "ld.lld"
LINUX_ARCHIVE_TOOLS = ("ar", "ranlib")
