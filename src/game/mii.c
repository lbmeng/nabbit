// Default appearance parameters follow Ryujinx's MIT-licensed Mii service
// See third_party/ryujinx/README.md for the pinned source and license
#include <string.h>

#include "ipc.h"
#include "mii_tables.h"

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

static unsigned random_below(unsigned limit)
{
    return nabbit_random() % limit;
}

static uint8_t choose(const MiiChoices *choices)
{
    return choices->values[random_below(choices->count)];
}

static MiiCharInfo random_mii(unsigned age, unsigned gender, unsigned race)
{
    static const uint8_t hair_colors[] = {8, 1, 2, 3, 4, 5, 6, 7};
    if (gender == 2)
        gender = random_below(2);
    if (age == 3) {
        unsigned decade = random_below(10);
        age = decade >= 8 ? 2 : decade >= 4 ? 1 : 0;
    }
    if (race == 3) {
        unsigned choice = random_below(10);
        race = choice >= 8 ? 0 : choice >= 4 ? 1 : 2;
    }
    unsigned axis_y = gender == 1 && age == 0 ? random_below(3) : 0;
    unsigned index = 3 * age + 9 * gender + race;
    MiiCharInfo info = {
        .nickname = {'n', 'o', ' ', 'n', 'a', 'm', 'e'},
        .gender = gender,
        .height = 64,
        .build = 64,
        .eye_scale = 4,
        .eye_aspect = 3,
        .eye_x = 2,
        .eye_y = axis_y + 12,
        .eyebrow_scale = 4,
        .eyebrow_aspect = 3,
        .eyebrow_x = 2,
        .eyebrow_y = axis_y + (race == 2 ? 9 : 10),
        .nose_scale = gender == 1 ? 3 : 4,
        .nose_y = axis_y + 9,
        .mouth_scale = 4,
        .mouth_aspect = 3,
        .mouth_y = axis_y + 13,
        .mustache_scale = 4,
        .mustache_y = axis_y + 10,
        .glass_color = 8,
        .glass_scale = 4,
        .glass_y = axis_y + 10,
        .mole_scale = 4,
        .mole_x = 2,
        .mole_y = 20,
    };
    info.faceline_type = choose(&mii_faceline[index]);
    info.faceline_color = choose(&mii_faceline_color[3 * gender + race]);
    info.faceline_wrinkle = choose(&mii_faceline_wrinkle[index]);
    info.faceline_make = choose(&mii_faceline_make[index]);
    info.hair_type = choose(&mii_hair_type[index]);
    info.hair_color = hair_colors[choose(&mii_hair_color[3 * race + age])];
    info.hair_flip = random_below(2);
    info.eye_type = choose(&mii_eye_type[index]);
    info.eye_color = 8 + choose(&mii_eye_color[race]);
    info.eye_rotate = mii_eye_rotate_table[info.eye_type] - mii_eye_rotate_table[gender ? 4 : 2]
                      + (gender ? 3 : 4);
    info.eyebrow_type = choose(&mii_eyebrow_type[index]);
    info.eyebrow_color = info.hair_color;
    info.eyebrow_rotate = mii_eyebrow_rotate_table[info.eyebrow_type]
                          - mii_eyebrow_rotate_table[race == 2 ? 6 : 0] + 6;
    info.nose_type = choose(&mii_nose_type[index]);
    info.mouth_color = 19 + (gender == 1 ? random_below(5) : 0);
    info.mouth_type = choose(&mii_mouth_type[index]);
    info.beard_color = info.hair_color;
    if (gender == 0 && age != 0 && random_below(10) < 2) {
        unsigned facial_hair = random_below(3);
        if (facial_hair & 1)
            info.beard_type = 1 + random_below(5);
        if (facial_hair & 2)
            info.mustache_type = 1 + random_below(5);
        info.mustache_y = 10;
    }
    unsigned glass_choice = random_below(100);
    const MiiChoices *glasses = &mii_glass_type[age];
    while (info.glass_type + 1 < glasses->count && glass_choice < glasses->values[info.glass_type])
        ++info.glass_type;
    info.favorite_color = random_below(12);
    for (unsigned offset = 0; offset < sizeof info.create_id; offset += 4) {
        uint32_t value = nabbit_random();
        memcpy(info.create_id + offset, &value, sizeof value);
    }
    info.create_id[6] = (info.create_id[6] & 0x0f) | 0x40;
    info.create_id[8] = (info.create_id[8] & 0x3f) | 0x80;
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
    case 6: {
        if (req->data_size < 12 || IN(uint32_t, 0) > 3 || IN(uint32_t, 4) > 2
            || IN(uint32_t, 8) > 3) {
            resp->result = MII_INVALID_ARGUMENT;
            break;
        }
        MiiCharInfo info = random_mii(IN(uint32_t, 0), IN(uint32_t, 4), IN(uint32_t, 8));
        memcpy(resp->data, &info, sizeof info);
        resp_size(resp, sizeof info);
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
