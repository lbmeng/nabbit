#include <string.h>

#include "active_profile.h"
#include "profiles.h"
#include "rt.h"

uint8_t nabbit_user_id[16] = {'N', 'S', 'M', 'B', 'U', 'D', 'P', 'C', 1, 0, 0, 0, 0, 0, 0, 1};
char nabbit_user_hex[33] = NABBIT_DEFAULT_PROFILE;
char nabbit_user_name[32] = "Player";

void nabbit_profile_init(void)
{
    NabbitProfiles profiles;
    if (!nabbit_load_profiles(&profiles))
        FATAL("cannot load local profiles\n");
    const NabbitProfile *selected = &profiles.profiles[profiles.active];
    if (!nabbit_profile_id(selected->id, nabbit_user_id))
        FATAL("invalid local profile identity\n");
    memcpy(nabbit_user_hex, selected->id, sizeof nabbit_user_hex);
    memcpy(nabbit_user_name, selected->name, sizeof nabbit_user_name);
    LOG("[profile] selected %s (%s)\n", nabbit_user_name, nabbit_user_hex);
}
