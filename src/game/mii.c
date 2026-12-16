// Default appearance parameters follow Ryujinx's MIT-licensed Mii service
// See third_party/ryujinx/README.md for the pinned source and license
#include <string.h>

#include "ipc.h"

enum {
    MII_DEFAULT_COUNT = 6,
    MII_SOURCE_DATABASE = 1,
    MII_SOURCE_DEFAULT = 2,
    MII_INVALID_ARGUMENT = 126 | 1 << 9,
    MII_BUFFER_TOO_SMALL = 126 | 2 << 9,
};

typedef struct {
    uint8_t create_id[16];
    uint16_t nickname[11];
    uint8_t font_region, favorite_color, gender, height, build, type, region_move;
    uint8_t faceline_type, faceline_color, faceline_wrinkle, faceline_make;
    uint8_t hair_type, hair_color, hair_flip;
    uint8_t eye_type, eye_color, eye_scale, eye_aspect, eye_rotate, eye_x, eye_y;
    uint8_t eyebrow_type, eyebrow_color, eyebrow_scale, eyebrow_aspect, eyebrow_rotate, eyebrow_x,
        eyebrow_y;
    uint8_t nose_type, nose_scale, nose_y;
    uint8_t mouth_type, mouth_color, mouth_scale, mouth_aspect, mouth_y;
    uint8_t beard_color, beard_type, mustache_type, mustache_scale, mustache_y;
    uint8_t glass_type, glass_color, glass_scale, glass_y;
    uint8_t mole_type, mole_scale, mole_x, mole_y, reserved;
} MiiCharInfo;

_Static_assert(sizeof(MiiCharInfo) == 0x58, "Mii CharInfo wire size");

static MiiCharInfo default_mii(unsigned index)
{
    // Colors are already converted from the older Mii palette to common colors
    static const struct {
        uint8_t faceline_color, hair_type, hair_color, eye_color, favorite_color;
    } appearance[MII_DEFAULT_COUNT] = {
        {4, 68, 8, 8, 4}, {0, 55, 6, 12, 5}, {1, 33, 1, 8, 0},
        {2, 24, 8, 8, 2}, {0, 14, 7, 13, 6}, {0, 12, 1, 8, 7},
    };
    bool female = index >= 3;
    MiiCharInfo info = {
        // Stable host IDs keep a saved default character identifiable next run
        .create_id = {0x4e, 0x61, 0x62, 0x62, 0x69, 0x74, 0x40, 0, 0x80, 0, 0, 0, 0, 0, 0,
                      (uint8_t)(index + 1)},
        .nickname = {'n', 'o', ' ', 'n', 'a', 'm', 'e'},
        .favorite_color = appearance[index].favorite_color,
        .gender = female,
        .height = 64,
        .build = 64,
        .faceline_color = appearance[index].faceline_color,
        .hair_type = appearance[index].hair_type,
        .hair_color = appearance[index].hair_color,
        .eye_type = female ? 4 : 2,
        .eye_color = appearance[index].eye_color,
        .eye_scale = 4,
        .eye_aspect = 3,
        .eye_rotate = female ? 3 : 4,
        .eye_x = 2,
        .eye_y = 12,
        .eyebrow_type = female ? 0 : 6,
        .eyebrow_color = appearance[index].hair_color,
        .eyebrow_scale = 4,
        .eyebrow_aspect = 3,
        .eyebrow_rotate = 6,
        .eyebrow_x = 2,
        .eyebrow_y = 10,
        .nose_type = 1,
        .nose_scale = 4,
        .nose_y = 9,
        .mouth_type = 23,
        .mouth_color = 19,
        .mouth_scale = 4,
        .mouth_aspect = 3,
        .mouth_y = 13,
        .beard_color = 8,
        .mustache_scale = 4,
        .mustache_y = 10,
        .glass_color = 8,
        .glass_scale = 4,
        .glass_y = 10,
        .mole_scale = 4,
        .mole_x = 2,
        .mole_y = 20,
    };
    return info;
}

static bool source_flags(const IpcReq *req, IpcResp *resp, uint32_t *flags)
{
    if (req->data_size < sizeof *flags) {
        resp->result = MII_INVALID_ARGUMENT;
        return false;
    }
    memcpy(flags, req->data, sizeof *flags);
    if (*flags & ~(MII_SOURCE_DATABASE | MII_SOURCE_DEFAULT)) {
        resp->result = MII_INVALID_ARGUMENT;
        return false;
    }
    return true;
}

static void mii_database(Service *service, IpcReq *req, IpcResp *resp)
{
    uint32_t flags = 0;
    switch (req->cmd) {
    case 0:
        if (!source_flags(req, resp, &flags))
            break;
        // Neither the empty personal database nor the built-in defaults changes
        OUT(uint8_t, 0) = 0;
        resp_size(resp, 1);
        break;
    case 1:
        OUT(uint8_t, 0) = 0;
        resp_size(resp, 1);
        break;
    case 2:
        if (!source_flags(req, resp, &flags))
            break;
        OUT(uint32_t, 0) = flags & MII_SOURCE_DEFAULT ? MII_DEFAULT_COUNT : 0;
        resp_size(resp, 4);
        break;
    case 3:
    case 4: {
        if (!source_flags(req, resp, &flags))
            break;
        IpcBuf *buffer = out_buf(req, 0);
        size_t stride = sizeof(MiiCharInfo) + (req->cmd == 3 ? sizeof(uint32_t) : 0);
        unsigned total = flags & MII_SOURCE_DEFAULT ? MII_DEFAULT_COUNT : 0;
        unsigned count = 0;
        for (; count < total; ++count) {
            if (!buffer || buffer->size / stride <= count) {
                resp->result = MII_BUFFER_TOO_SMALL;
                break;
            }
            uint8_t *entry = BUFP(buffer) + count * stride;
            MiiCharInfo info = default_mii(count);
            memcpy(entry, &info, sizeof info);
            if (req->cmd == 3) {
                uint32_t source = 1;
                memcpy(entry + sizeof info, &source, sizeof source);
            }
        }
        OUT(uint32_t, 0) = count;
        resp_size(resp, 4);
        break;
    }
    case 7: {
        if (req->data_size < 4 || IN(uint32_t, 0) >= MII_DEFAULT_COUNT) {
            resp->result = MII_INVALID_ARGUMENT;
            break;
        }
        MiiCharInfo info = default_mii(IN(uint32_t, 0));
        memcpy(resp->data, &info, sizeof info);
        resp_size(resp, sizeof info);
        break;
    }
    default:
        FATAL("unimplemented IPC service %s command %u\n", service->name, req->cmd);
    }
}

SERVICE("mii:e", mii_manager)
{
    if (req->cmd != 0)
        FATAL("unimplemented IPC service %s command %u\n", s->name, req->cmd);
    ipc_return_object(resp, service_new("mii:IDatabaseService", mii_database, NULL));
}

SERVICE("mii:u", mii_user_manager)
{
    mii_manager(s, req, resp);
}
