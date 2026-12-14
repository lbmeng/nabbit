#include "host_error.h"
#include "host_text.h"
#include "host_random.h"
#include <stdio.h>
#include <string.h>

#include "profiles.h"
#include "settings.h"

static int nibble(char value)
{
    if (value >= '0' && value <= '9')
        return value - '0';
    if (value >= 'a' && value <= 'f')
        return value - 'a' + 10;
    return -1;
}

bool nabbit_profile_id(const char *id, uint8_t bytes[16])
{
    if (!id || strlen(id) != 32)
        return false;
    uint8_t parsed[16], combined = 0;
    for (unsigned i = 0; i < 16; ++i) {
        int high = nibble(id[i * 2]), low = nibble(id[i * 2 + 1]);
        if (high < 0 || low < 0)
            return false;
        parsed[i] = (uint8_t)(high * 16 + low);
        combined |= parsed[i];
    }
    if (!combined)
        return false;
    if (bytes)
        memcpy(bytes, parsed, sizeof parsed);
    return true;
}

static bool valid_name(const char *name)
{
    if (!name)
        return false;
    size_t length = strlen(name);
    if (!length || length >= 32 || name[0] == ' ' || name[length - 1] == ' ')
        return false;
    for (const unsigned char *p = (const unsigned char *)name; *p; ++p)
        if (*p < 32 || *p == 127)
            return false;
    return host_utf8(name);
}

static bool read_profiles(NabbitProfiles *out, char raw[NABBIT_SETTING_VALUE_CAP], bool *exists)
{
    memset(out, 0, sizeof *out);
    *exists = nabbit_settings_get("profiles.catalog", raw, NABBIT_SETTING_VALUE_CAP);
    if (!*exists) {
        if (host_error_code() != HOST_MISSING)
            return false;
        out->count = 1;
        strcpy(out->profiles[0].id, NABBIT_DEFAULT_PROFILE);
        strcpy(out->profiles[0].name, "Player");
        return true;
    }
    // Schema, active slot and hex-encoded UTF-8 names fit in one atomic setting
    size_t length = strlen(raw);
    if (length < 4 || raw[0] != '1' || raw[1] != ':' || raw[2] < '0' || raw[2] > '7'
        || raw[3] != ':')
        return host_failure(HOST_BAD_DATA);
    out->active = (uint32_t)(raw[2] - '0');
    const char *p = raw + 4, *end = raw + length;
    while (p < end) {
        if (out->count == NABBIT_PROFILE_LIMIT || end - p < 35 || p[32] != '/')
            return host_failure(HOST_BAD_DATA);
        NabbitProfile *profile = &out->profiles[out->count++];
        memcpy(profile->id, p, 32);
        if (!nabbit_profile_id(profile->id, NULL))
            return host_failure(HOST_BAD_DATA);
        for (unsigned i = 0; i + 1 < out->count; ++i)
            if (!strcmp(out->profiles[i].id, profile->id))
                return host_failure(HOST_BAD_DATA);
        p += 33;
        size_t size = 0;
        while (p < end && *p != ',') {
            if (end - p < 2 || size == 31 || nibble(p[0]) < 0 || nibble(p[1]) < 0)
                return host_failure(HOST_BAD_DATA);
            unsigned byte = (unsigned)(nibble(p[0]) * 16 + nibble(p[1]));
            if (!byte)
                return host_failure(HOST_BAD_DATA);
            profile->name[size++] = (char)byte;
            p += 2;
        }
        if (!valid_name(profile->name))
            return host_failure(HOST_BAD_DATA);
        if (p < end && ++p == end)
            return host_failure(HOST_BAD_DATA);
    }
    if (!out->count || out->active >= out->count
        || strcmp(out->profiles[0].id, NABBIT_DEFAULT_PROFILE))
        return host_failure(HOST_BAD_DATA);
    return true;
}

bool nabbit_load_profiles(NabbitProfiles *output)
{
    if (!output)
        return host_failure(HOST_INVALID);
    NabbitProfiles parsed;
    char raw[NABBIT_SETTING_VALUE_CAP];
    bool exists;
    if (!read_profiles(&parsed, raw, &exists))
        return false;
    *output = parsed;
    return true;
}

static void encode(const NabbitProfiles *profiles, char output[NABBIT_SETTING_VALUE_CAP])
{
    static const char hex[] = "0123456789abcdef";
    char *p = output;
    *p++ = '1';
    *p++ = ':';
    *p++ = (char)('0' + profiles->active);
    *p++ = ':';
    for (unsigned i = 0; i < profiles->count; ++i) {
        if (i)
            *p++ = ',';
        memcpy(p, profiles->profiles[i].id, 32);
        p += 32;
        *p++ = '/';
        for (const unsigned char *name = (const unsigned char *)profiles->profiles[i].name; *name;
             ++name) {
            *p++ = hex[*name >> 4];
            *p++ = hex[*name & 15];
        }
    }
    *p = 0;
}

static bool edit(const char *id, const char *name, bool create)
{
    if ((id && !nabbit_profile_id(id, NULL)) || (name && !valid_name(name)) || (create && !name))
        return host_failure(HOST_INVALID);
    for (unsigned attempt = 0; attempt < 32; ++attempt) {
        NabbitProfiles profiles;
        char original[NABBIT_SETTING_VALUE_CAP], next[NABBIT_SETTING_VALUE_CAP];
        bool exists;
        if (!read_profiles(&profiles, original, &exists))
            return false;
        unsigned index = profiles.count;
        if (create) {
            if (index == NABBIT_PROFILE_LIMIT)
                return host_failure(HOST_FULL);
            uint8_t random[16];
            if (!host_random_bytes(random, sizeof random))
                return host_failure(HOST_IO);
            for (unsigned i = 0; i < 16; ++i)
                snprintf(profiles.profiles[index].id + i * 2, 3, "%02x", random[i]);
            if (!nabbit_profile_id(profiles.profiles[index].id, NULL))
                continue;
            bool duplicate = false;
            for (unsigned i = 0; i < index; ++i)
                duplicate |= !strcmp(profiles.profiles[i].id, profiles.profiles[index].id);
            if (duplicate)
                continue;
            ++profiles.count;
            profiles.active = index;
        } else {
            for (unsigned i = 0; i < profiles.count; ++i)
                if (!strcmp(profiles.profiles[i].id, id))
                    index = i;
            if (index == profiles.count)
                return host_failure(HOST_MISSING);
            if (!name)
                profiles.active = index;
        }
        if (name)
            strcpy(profiles.profiles[index].name, name);
        encode(&profiles, next);
        if (nabbit_settings_compare_exchange("profiles.catalog", exists ? original : NULL, next))
            return true;
        if (host_error_code() != HOST_RETRY)
            return false;
    }
    return host_failure(HOST_RETRY);
}

bool nabbit_create_profile(const char *name)
{
    return edit(NULL, name, true);
}
bool nabbit_select_profile(const char *id)
{
    return id ? edit(id, NULL, false) : host_failure(HOST_INVALID);
}
bool nabbit_rename_profile(const char *id, const char *name)
{
    return id && name ? edit(id, name, false) : host_failure(HOST_INVALID);
}
