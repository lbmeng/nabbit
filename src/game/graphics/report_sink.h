#pragma once

#include <stdbool.h>
#include <stdio.h>

typedef struct ReportSink ReportSink;

// The caller owns the sink and frees it after the last publication
ReportSink *report_sink_create(const char *path);
FILE *report_sink_begin(ReportSink *sink);
bool report_sink_publish(ReportSink *sink, FILE *stream);
