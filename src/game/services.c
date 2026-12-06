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

static void mii_database(Service *service, IpcReq *req, IpcResp *resp)
{
    switch (req->cmd) {
    case 0:
    case 1:
        OUT(uint8_t, 0) = 0;
        resp_size(resp, 1);
        break;
    case 2:
    case 3:
    case 4:
        // The local profile has no Mii records
        OUT(uint32_t, 0) = 0;
        resp_size(resp, 4);
        break;
    default:
        unsupported(service, req);
    }
}

SERVICE("mii:e", mii_manager)
{
    if (req->cmd != 0)
        unsupported(s, req);
    ipc_return_object(resp, service_new("mii:IDatabaseService", mii_database, NULL));
}

SERVICE("mii:u", mii_user_manager)
{
    mii_manager(s, req, resp);
}

SERVICE("prepo:u", play_reports)
{
    (void)resp;
    switch (req->cmd) {
    case 10101:
        if (req->data_size < 16 || req->nx != 1 || req->na != 1)
            FATAL("invalid play report request\n");
        // The standalone host has no telemetry transport or report persistence
        LOG("[prepo] discarded local play report\n");
        break;
    default:
        unsupported(s, req);
    }
}

static void parental_service(Service *service, IpcReq *req, IpcResp *resp)
{
    switch (req->cmd) {
    case 1:
    case 1001:
        break;
    case 1018:
    case 1031:
    case 1035:
        OUT(uint8_t, 0) = 0;
        resp_size(resp, 1);
        break;
    case 1032:
        OUT(uint32_t, 0) = 0;
        resp_size(resp, 4);
        break;
    default:
        unsupported(service, req);
    }
}

SERVICE("pctl", parental_control)
{
    if (req->cmd == 0 || req->cmd == 1)
        ipc_return_object(resp, service_new("IParentalControlService", parental_service, NULL));
    else
        unsupported(s, req);
}

SERVICE("pctl:s", parental_system)
{
    parental_control(s, req, resp);
}
SERVICE("pctl:a", parental_application)
{
    parental_control(s, req, resp);
}
SERVICE("pctl:r", parental_restricted)
{
    parental_control(s, req, resp);
}

SERVICE("aoc:u", add_on_content)
{
    switch (req->cmd) {
    case 2:
    case 3:
        OUT(uint32_t, 0) = 0;
        resp_size(resp, 4);
        break;
    case 5:
        OUT(uint64_t, 0) = UINT64_C(0x0100ea80032eb000);
        resp_size(resp, 8);
        break;
    case 8: {
        uint32_t write, read;
        kernel_create_event_pair(&write, &read);
        resp->copy_handles[resp->ncopy++] = read;
        break;
    }
    default:
        unsupported(s, req);
    }
}

SERVICE("set", settings)
{
    static const char languages[][8] = {"ja",    "en-US", "fr",     "de",      "it",      "es",
                                        "zh-CN", "ko",    "nl",     "pt",      "ru",      "zh-TW",
                                        "en-GB", "fr-CA", "es-419", "zh-Hans", "zh-Hant", "pt-BR"};
    switch (req->cmd) {
    case 0:
        memcpy(resp->data, languages[1], 8);
        resp_size(resp, 8);
        break;
    case 1:
    case 5: {
        IpcBuf *buffer = out_buf(req, 0);
        if (!buffer)
            FATAL("missing language list buffer\n");
        uint64_t count = buffer->size / 8;
        if (count > sizeof languages / 8)
            count = sizeof languages / 8;
        memcpy(BUFP(buffer), languages, count * 8);
        OUT(uint32_t, 0) = (uint32_t)count;
        resp_size(resp, 4);
        break;
    }
    case 2:
        if (req->data_size < 4 || IN(uint32_t, 0) >= sizeof languages / 8)
            FATAL("invalid language index\n");
        memcpy(resp->data, languages[IN(uint32_t, 0)], 8);
        resp_size(resp, 8);
        break;
    case 3:
    case 6:
        OUT(uint32_t, 0) = sizeof languages / 8;
        resp_size(resp, 4);
        break;
    case 4:
        OUT(uint32_t, 0) = 1;
        resp_size(resp, 4);
        break;
    case 8:
        OUT(uint8_t, 0) = 0;
        resp_size(resp, 1);
        break;
    default:
        unsupported(s, req);
    }
}

extern const uint8_t nabbit_user_id[16];

static void user_profile(Service *service, IpcReq *req, IpcResp *resp)
{
    switch (req->cmd) {
    case 0:
    case 1:
        memset(resp->data, 0, 0x38);
        memcpy(resp->data, nabbit_user_id, 16);
        memcpy(resp->data + 24, "Player", 7);
        resp_size(resp, 0x38);
        if (req->cmd == 0) {
            IpcBuf *buffer = out_buf(req, 0);
            if (buffer)
                memset(BUFP(buffer), 0, buffer->size);
        }
        break;
    case 10:
    case 11:
        OUT(uint32_t, 0) = 0;
        resp_size(resp, 4);
        break;
    default:
        unsupported(service, req);
    }
}

static void local_account_manager(Service *service, IpcReq *req, IpcResp *resp)
{
    if (req->cmd == 0) {
        OUT(uint8_t, 0) = 0;
        resp_size(resp, 1);
    } else if (req->cmd == 1) {
        OUT(uint64_t, 0) = 0;
        resp_size(resp, 8);
    } else
        unsupported(service, req);
}

SERVICE("acc:u0", account)
{
    switch (req->cmd) {
    case 100:
    case 140:
        // A standalone process owns the one local profile
        break;
    case 0:
        OUT(uint32_t, 0) = 1;
        resp_size(resp, 4);
        break;
    case 1:
        if (req->data_size < 16)
            FATAL("missing account UID\n");
        OUT(uint8_t, 0) = memcmp(req->data, nabbit_user_id, 16) == 0;
        resp_size(resp, 1);
        break;
    case 2:
    case 3:
    case 141: {
        IpcBuf *buffer = out_buf(req, 0);
        if (!buffer || buffer->size < 16)
            FATAL("short account list buffer\n");
        memset(BUFP(buffer), 0, buffer->size);
        memcpy(BUFP(buffer), nabbit_user_id, 16);
        break;
    }
    case 4:
    case 51:
        memcpy(resp->data, nabbit_user_id, 16);
        resp_size(resp, 16);
        break;
    case 5:
        if (req->data_size < 16 || memcmp(req->data, nabbit_user_id, 16))
            FATAL("unknown local account profile\n");
        ipc_return_object(resp, service_new("acc:IProfile", user_profile, NULL));
        break;
    case 101:
        if (req->data_size < 16 || memcmp(req->data, nabbit_user_id, 16))
            FATAL("unknown account manager UID\n");
        ipc_return_object(resp,
                          service_new("acc:IManagerForApplication", local_account_manager, NULL));
        break;
    case 50:
    case 150:
        OUT(uint8_t, 0) = 0;
        resp_size(resp, 1);
        break;
    default:
        unsupported(s, req);
    }
}
