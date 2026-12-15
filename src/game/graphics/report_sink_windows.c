#include <windows.h>
#include <io.h>
#include <stdlib.h>
#include <wchar.h>

#include "report_sink.h"

struct ReportSink {
    wchar_t *temporary;
    wchar_t path[];
};

ReportSink *report_sink_create(const char *path)
{
    int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
    if (length <= 0 || length > 32700)
        return NULL;
    ReportSink *sink = calloc(1, sizeof *sink + (2 * (size_t)length + 32) * sizeof(wchar_t));
    if (!sink)
        return NULL;
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, sink->path, length)) {
        free(sink);
        return NULL;
    }
    sink->temporary = sink->path + length;
    swprintf(sink->temporary, length + 32, L"%ls.%lu.tmp", sink->path, GetCurrentProcessId());
    return sink;
}

FILE *report_sink_begin(ReportSink *sink)
{
    return _wfopen(sink->temporary, L"wb");
}

bool report_sink_publish(ReportSink *sink, FILE *file)
{
    const wchar_t *path = sink->path;
    const wchar_t *temporary = sink->temporary;
    bool ok = !ferror(file) && !fflush(file) && !_commit(_fileno(file));
    if (fclose(file))
        ok = false;
    if (ok) {
        for (unsigned attempt = 0; attempt <= 20; ++attempt) {
            if (MoveFileExW(temporary, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
                break;
            DWORD error = GetLastError();
            if ((error != ERROR_ACCESS_DENIED && error != ERROR_SHARING_VIOLATION)
                || attempt == 20) {
                ok = false;
                break;
            }
            Sleep(10);
        }
    }
    if (!ok)
        DeleteFileW(temporary);
    return ok;
}
