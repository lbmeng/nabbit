#pragma once

#include <stdbool.h>
#include <stdint.h>

#define NABBIT_DEFAULT_PROFILE "4e534d42554450430100000000000001"
enum { NABBIT_PROFILE_LIMIT = 8 };
typedef struct {
    char id[33], name[32];
} NabbitProfile;
typedef struct {
    uint32_t count, active;
    NabbitProfile profiles[NABBIT_PROFILE_LIMIT];
} NabbitProfiles;

bool nabbit_profile_id(const char *id, uint8_t bytes[16]);
bool nabbit_load_profiles(NabbitProfiles *output);
bool nabbit_create_profile(const char *name);
bool nabbit_select_profile(const char *id);
bool nabbit_rename_profile(const char *id, const char *name);
