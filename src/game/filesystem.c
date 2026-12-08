#include <stdlib.h>
#include <string.h>

#include "ipc.h"
#include "image_mapping.h"
#include "mii_fallback.h"

typedef struct {
    const uint8_t *data;
    uint64_t length;
    bool mapped;
} RomStorage;

extern const char *nabbit_image_directory;
Service *nabbit_open_save(IpcReq *req);

static void close_storage(Service *service)
{
    RomStorage *image = service->state;
    if (image->mapped)
        unmap_storage_image(image->data, image->length);
    free(image);
}

static void storage(Service *service, IpcReq *req, IpcResp *resp)
{
    const RomStorage *image = service->state;
    switch (req->cmd) {
    case 0: {
        if (req->data_size < 16)
            FATAL("short RomFS read request\n");
        uint64_t offset = IN(uint64_t, 0), size = IN(uint64_t, 8);
        IpcBuf *buffer = out_buf(req, 0);
        if (!buffer || size > buffer->size || offset > image->length
            || size > image->length - offset) {
            resp->result = 2 | 6001 << 9;
            break;
        }
        memcpy(BUFP(buffer), image->data + offset, (size_t)size);
        break;
    }
    case 4:
        OUT(uint64_t, 0) = image->length;
        resp_size(resp, 8);
        break;
    default:
        FATAL("unimplemented storage %s command %u\n", service->name, req->cmd);
    }
}

static Service *open_romfs(const char *relative, bool optional)
{
    char path[4096];
    int length = snprintf(path, sizeof path, "%s/%s", nabbit_image_directory, relative);
    if (length < 0 || (size_t)length >= sizeof path)
        FATAL("RomFS path is too long\n");
    uint64_t image_length;
    RomFsHeader header;
    const uint8_t *data = map_storage_image(path, relative, optional, &image_length);
    if (!data)
        return NULL;
    memcpy(header, data, sizeof header);
    if (header[0] != sizeof header || header[9] > image_length)
        FATAL("invalid RomFS storage header\n");
    for (size_t i = 1; i < 9; i += 2)
        if (header[i] > image_length || header[i + 1] > image_length - header[i])
            FATAL("RomFS metadata is outside its storage image\n");
    RomStorage *image = malloc(sizeof *image);
    if (!image)
        FATAL("cannot allocate RomFS storage\n");
    *image = (RomStorage){data, image_length, true};
    Service *service = service_new("IStorage(romfs)", storage, image);
    service->on_close = close_storage;
    LOG("Loaded RomFS %s: %llu bytes\n", relative, (unsigned long long)image_length);
    return service;
}

static Service *open_mii_fallback(void)
{
    RomStorage *image = malloc(sizeof *image);
    if (!image)
        FATAL("cannot allocate Mii fallback storage\n");
    *image = (RomStorage){nabbit_mii_fallback, sizeof nabbit_mii_fallback, false};
    Service *service = service_new("IStorage(mii-fallback)", storage, image);
    service->on_close = close_storage;
    LOG("[fs] using built-in MiiModel fallback (no firmware; Mii heads are invisible)\n");
    return service;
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
        ipc_return_object(resp, open_romfs("romfs.bin", false));
        break;
    case 202: {
        if (req->data_size < 16)
            FATAL("missing system data storage ID\n");
        char relative[64];
        uint64_t identifier = IN(uint64_t, 8);
        snprintf(relative, sizeof relative, "system/%016llx.bin", (unsigned long long)identifier);
        Service *archive = IN(uint8_t, 0) == 3 ? open_romfs(relative, true) : NULL;
        if (!archive && IN(uint8_t, 0) == 3 && identifier == UINT64_C(0x0100000000000802))
            archive = open_mii_fallback();
        if (archive)
            ipc_return_object(resp, archive);
        else {
            LOG("[fs] system storage %u data ID %016llx is unavailable\n", IN(uint8_t, 0),
                (unsigned long long)identifier);
            resp->result = 2 | 1001 << 9;
        }
        break;
    }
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
