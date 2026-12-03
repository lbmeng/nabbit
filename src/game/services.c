#include <stdlib.h>
#include <string.h>

#include "ipc.h"

static void unsupported(Service *service, const IpcReq *request)
{
    FATAL("unimplemented IPC service %s command %u\n", service->name, request->cmd);
}

static bool read_varint(const uint8_t **cursor, const uint8_t *end, uint32_t *value)
{
    *value = 0;
    for (unsigned shift = 0; shift < 32 && *cursor < end; shift += 7) {
        uint8_t byte = *(*cursor)++;
        if (shift == 28 && (byte & 0xf0))
            return false;
        *value |= (uint32_t)(byte & 0x7f) << shift;
        if (!(byte & 0x80))
            return true;
    }
    return false;
}

static void logger(Service *service, IpcReq *request, IpcResp *response)
{
    (void)response;
    switch (request->cmd) {
    case 0: {
        IpcBuf *buffer = in_buf(request, 0);
        if (!buffer || buffer->size < 0x18)
            FATAL("short guest log packet\n");
        const uint8_t *cursor = BUFP(buffer) + 0x18;
        const uint8_t *end = BUFP(buffer) + buffer->size;
        while (cursor < end) {
            uint32_t key, size;
            if (!read_varint(&cursor, end, &key) || !read_varint(&cursor, end, &size)
                || size > (uint64_t)(end - cursor))
                FATAL("invalid guest log chunk\n");
            if (key == 2) {
                fputs("[guest] ", stderr);
                fwrite(cursor, 1, size, stderr);
                if (!size || cursor[size - 1] != '\n')
                    fputc('\n', stderr);
            }
            cursor += size;
        }
        break;
    }
    case 1:
        // Route the requested log destination to the host diagnostic stream
        break;
    default:
        unsupported(service, request);
    }
}

SERVICE("lm", log_manager)
{
    if (req->cmd == 0)
        ipc_return_object(resp, service_new("lm:ILogger", logger, NULL));
    else
        unsupported(s, req);
}
