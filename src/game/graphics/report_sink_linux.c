#include <stdlib.h>
#include <string.h>

#include "host_files.h"
#include "report_sink.h"

struct ReportSink {
    char *data;
    size_t length;
    char path[];
};

ReportSink *report_sink_create(const char *path)
{
    size_t size = strlen(path) + 1;
    ReportSink *sink = calloc(1, sizeof *sink + size);
    if (sink)
        memcpy(sink->path, path, size);
    return sink;
}

FILE *report_sink_begin(ReportSink *sink)
{
    return open_memstream(&sink->data, &sink->length);
}

bool report_sink_publish(ReportSink *sink, FILE *file)
{
    bool ok = !ferror(file);
    if (fclose(file))
        ok = false;
    if (ok)
        ok = host_replace_file(sink->path, NULL, 0, sink->data, sink->length);
    free(sink->data);
    sink->data = NULL;
    sink->length = 0;
    return ok;
}
