#include <stdlib.h>
#include <string.h>

#include "ipc.h"
#include "image_mapping.h"

static const uint8_t *romfs;
static uint64_t romfs_length;
static pthread_mutex_t romfs_lock = PTHREAD_MUTEX_INITIALIZER;
extern const char *nabbit_image_directory;
Service *nabbit_open_save(IpcReq *req);

static void open_romfs(void)
{
    pthread_mutex_lock(&romfs_lock);
    if (!romfs) {
        char path[4096];
        int length = snprintf(path, sizeof path, "%s/romfs.bin", nabbit_image_directory);
        if (length < 0 || (size_t)length >= sizeof path)
            FATAL("RomFS path is too long\n");
        romfs = map_storage_image(path, "romfs.bin", false, &romfs_length);
        RomFsHeader header;
        memcpy(header, romfs, sizeof header);
        if (header[0] != sizeof header || header[9] > romfs_length)
            FATAL("invalid RomFS storage header\n");
        for (size_t i = 1; i < 9; i += 2)
            if (header[i] > romfs_length || header[i + 1] > romfs_length - header[i])
                FATAL("RomFS metadata is outside its storage image\n");
        fprintf(stderr, "Loaded RomFS storage: %llu bytes\n", (unsigned long long)romfs_length);
    }
    pthread_mutex_unlock(&romfs_lock);
}

static void storage(Service *service, IpcReq *req, IpcResp *resp)
{
    switch (req->cmd) {
    case 0: {
        if (req->data_size < 16)
            FATAL("short RomFS read request\n");
        uint64_t offset = IN(uint64_t, 0), size = IN(uint64_t, 8);
        IpcBuf *buffer = out_buf(req, 0);
        if (!buffer || size > buffer->size || offset > romfs_length
            || size > romfs_length - offset) {
            resp->result = 2 | 6001 << 9;
            break;
        }
        memcpy(BUFP(buffer), romfs + offset, (size_t)size);
        break;
    }
    case 4:
        OUT(uint64_t, 0) = romfs_length;
        resp_size(resp, 8);
        break;
    default:
        FATAL("unimplemented storage %s command %u\n", service->name, req->cmd);
    }
}

SERVICE("fsp-srv", filesystem)
{
    (void)s;
    switch (req->cmd) {
    case 1:
        break;
    case 51:
        ipc_return_object(resp, nabbit_open_save(req));
        break;
    case 200:
    case 203:
        open_romfs();
        ipc_return_object(resp, service_new("IStorage(romfs)", storage, NULL));
        break;
    case 202:
        resp->result = 2 | 1001 << 9;
        break;
    case 1005:
        OUT(uint32_t, 0) = 0;
        resp_size(resp, 4);
        break;
    case 1003:
    case 1004:
    case 1006:
        break;
    default:
        FATAL("unimplemented filesystem command %u\n", req->cmd);
    }
}
