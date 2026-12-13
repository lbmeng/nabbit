#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "ipc.h"
#include "save_storage.h"

extern const uint8_t nabbit_user_id[16];

static unsigned open_files, open_writers;
static bool dirty;
static pthread_mutex_t save_lock = PTHREAD_MUTEX_INITIALIZER;

typedef struct {
    SaveHandle handle;
    uint32_t mode;
} SaveFile;

bool nabbit_save_busy(void)
{
    pthread_mutex_lock(&save_lock);
    bool busy = dirty || open_writers;
    pthread_mutex_unlock(&save_lock);
    return busy;
}

uint64_t save_read_generation(SaveHandle file, char name[SAVE_GENERATION_CAP])
{
    uint32_t count;
    if (!save_transfer(file, false, 0, name, SAVE_GENERATION_CAP, &count)
        || count != SAVE_GENERATION_LENGTH
        || memcmp(name, SAVE_GENERATION_PREFIX, SAVE_PREFIX_LENGTH))
        FATAL("invalid committed save pointer\n");
    name[count] = 0;
    for (unsigned i = SAVE_PREFIX_LENGTH; i < count; ++i)
        if (!isxdigit((unsigned char)name[i]))
            FATAL("invalid save generation\n");
    return strtoull(name + SAVE_PREFIX_LENGTH, NULL, 16);
}

static bool guest_path(IpcReq *req, int index, SavePath out)
{
    IpcBuf *buffer = in_buf(req, index);
    if (!buffer || !buffer->size || buffer->size > SAVE_PATH_CAP)
        return false;
    const char *name = (const char *)BUFP(buffer);
    const char *end = memchr(name, 0, buffer->size);
    if (!end)
        return false;
    if (*name == '/')
        ++name;
    for (const char *part = name; part < end;) {
        const char *slash = memchr(part, '/', end - part);
        const char *last = slash ? slash : end;
        size_t length = (size_t)(last - part);
        if (!length || (length == 1 && *part == '.') || (length == 2 && !memcmp(part, "..", 2)))
            return false;
        if (last[-1] == '.' || last[-1] == ' ')
            return false;
        for (const char *p = part; p < last; ++p)
            if ((unsigned char)*p < 32 || strchr("\\:*?\"<>|", *p))
                return false;
        char device[9] = {0};
        size_t n = 0;
        while (n < length && n < 8 && part[n] != '.') {
            device[n] = (char)toupper((unsigned char)part[n]);
            ++n;
        }
        if (!strcmp(device, "CON") || !strcmp(device, "PRN") || !strcmp(device, "AUX")
            || !strcmp(device, "NUL")
            || (n == 4 && (!memcmp(device, "COM", 3) || !memcmp(device, "LPT", 3))
                && device[3] >= '1' && device[3] <= '9'))
            return false;
        part = slash ? slash + 1 : end;
    }
    return save_path(name, out);
}

static void file_close(Service *service)
{
    SaveFile *file = service->state;
    pthread_mutex_lock(&save_lock);
    if ((file->mode & 2) && !save_flush(file->handle))
        FATAL("cannot flush save file\n");
    save_close(file->handle);
    --open_files;
    if (file->mode & 2)
        --open_writers;
    pthread_mutex_unlock(&save_lock);
    free(file);
}

static void file_request(Service *service, IpcReq *req, IpcResp *resp)
{
    SaveFile *file = service->state;
    pthread_mutex_lock(&save_lock);
    if (req->cmd == 0 || req->cmd == 1) {
        bool write = req->cmd == 1;
        IpcBuf *buffer = write ? in_buf(req, 0) : out_buf(req, 0);
        if (req->data_size < 24 || !buffer)
            FATAL("invalid save I/O request\n");
        uint64_t offset = IN(uint64_t, 8), size = IN(uint64_t, 16);
        if (offset > SAVE_LIMIT || size > SAVE_LIMIT - offset || size > buffer->size
            || !(file->mode & (write ? 2 : 1)))
            resp->result = FS_ERROR(6001);
        else {
            uint32_t transferred = 0;
            if (!save_transfer(file->handle, write, offset, BUFP(buffer), (uint32_t)size,
                               &transferred)
                || (write && transferred != size))
                resp->result = save_error();
            else if (write) {
                dirty = true;
                if ((IN(uint32_t, 0) & 1) && !save_flush(file->handle))
                    resp->result = save_error();
            } else {
                OUT(uint64_t, 0) = transferred;
                resp_size(resp, 8);
            }
        }
    } else if (req->cmd == 2) {
        if ((file->mode & 2) && !save_flush(file->handle))
            resp->result = save_error();
    } else if (req->cmd == 3) {
        if (req->data_size < 8 || IN(uint64_t, 0) > SAVE_LIMIT || !(file->mode & 2))
            resp->result = FS_ERROR(6001);
        else {
            if (!save_resize(file->handle, IN(uint64_t, 0)))
                resp->result = save_error();
            else
                dirty = true;
        }
    } else if (req->cmd == 4) {
        uint64_t size;
        if (!save_size(file->handle, &size))
            resp->result = save_error();
        else {
            OUT(uint64_t, 0) = size;
            resp_size(resp, 8);
        }
    } else
        FATAL("unimplemented save file command %u\n", req->cmd);
    pthread_mutex_unlock(&save_lock);
}

static void filesystem_request(Service *service, IpcReq *req, IpcResp *resp)
{
    (void)service;
    pthread_mutex_lock(&save_lock);
    SavePath path, destination;
    if (req->cmd != 10 && !guest_path(req, 0, path)) {
        resp->result = FS_ERROR(6001);
        pthread_mutex_unlock(&save_lock);
        return;
    }
    if (ENV("NABBIT_TRACE_FS"))
        LOG("[save] filesystem command %u\n", req->cmd);
    switch (req->cmd) {
    case 0: {
        if (req->data_size < 16 || IN(uint64_t, 8) > SAVE_LIMIT) {
            resp->result = FS_ERROR(6001);
            break;
        }
        if (!save_create(path, IN(uint64_t, 8)))
            resp->result = save_error();
        else
            dirty = true;
        break;
    }
    case 1:
    case 3:
        if (!save_remove(path, req->cmd == 3))
            resp->result = save_error();
        else
            dirty = true;
        break;
    case 2:
        if (!save_mkdir(path))
            resp->result = save_error();
        else
            dirty = true;
        break;
    case 5:
    case 6:
        if (!guest_path(req, 1, destination))
            resp->result = FS_ERROR(6001);
        else if (!save_rename(path, destination))
            resp->result = save_error();
        else
            dirty = true;
        break;
    case 7: {
        uint32_t type;
        if (!save_type(path, &type))
            resp->result = save_error();
        else {
            OUT(uint32_t, 0) = type;
            resp_size(resp, 4);
        }
        break;
    }
    case 8: {
        if (req->data_size < 4 || !(IN(uint32_t, 0) & 3) || IN(uint32_t, 0) & ~7u) {
            resp->result = FS_ERROR(6001);
            break;
        }
        uint32_t mode = IN(uint32_t, 0);
        SaveHandle handle;
        if (!save_open(path, mode, &handle)) {
            resp->result = save_error();
            break;
        }
        SaveFile *file = calloc(1, sizeof *file);
        if (!file)
            FATAL("cannot allocate save file state\n");
        *file = (SaveFile){handle, mode};
        ++open_files;
        if (mode & 2)
            ++open_writers;
        Service *object = service_new("IFile(save)", file_request, file);
        object->on_close = file_close;
        ipc_return_object(resp, object);
        break;
    }
    case 10:
        if (open_files)
            resp->result = FS_ERROR(6457);
        else if (dirty) {
            resp->result = save_publish();
            if (!resp->result)
                dirty = false;
        }
        break;
    case 11:
    case 12:
        OUT(uint64_t, 0) = SAVE_LIMIT;
        resp_size(resp, 8);
        break;
    default:
        FATAL("unimplemented save filesystem command %u\n", req->cmd);
    }
    pthread_mutex_unlock(&save_lock);
}

Service *nabbit_open_save(IpcReq *req)
{
    if (req->data_size < 0x48 || req->data[0] != 1 || req->data[0x28] != 1
        || (IN(uint64_t, 8) && IN(uint64_t, 8) != strtoull(SAVE_TITLE, NULL, 16))
        || IN(uint64_t, 0x20) || req->data[0x29] || IN(uint16_t, 0x2a)
        || memcmp(req->data + 16, nabbit_user_id, 16))
        FATAL("unsupported save identity\n");
    pthread_mutex_lock(&save_lock);
    save_initialize();
    pthread_mutex_unlock(&save_lock);
    return service_new("IFileSystem(save)", filesystem_request, NULL);
}
