#include "host_locale.h"
#include <stdio.h>
#include <string.h>

#include "language.h"

// Horizon system language indices differ from NACP application language bits
const char nabbit_language_codes[NABBIT_LANGUAGE_COUNT][8] = {
    "ja", "en-US", "fr",    "de",    "it",    "es",     "zh-CN",   "ko",      "nl",
    "pt", "ru",    "zh-TW", "en-GB", "fr-CA", "es-419", "zh-Hans", "zh-Hant", "pt-BR"};
const int nabbit_application_languages[NABBIT_APPLICATION_LANGUAGE_COUNT] = {
    1, 12, 0, 2, 3, 14, 5, 4, 8, 13, 9, 10, 7, 16, 15, 17};
static int active_language = 1;
static uint32_t language_mask;

int nabbit_language_find(const char *code)
{
    if (code)
        for (int i = 0; i < NABBIT_LANGUAGE_COUNT; ++i)
            if (!strcmp(code, nabbit_language_codes[i]))
                return i;
    return -1;
}

bool nabbit_language_available(int language, uint32_t supported)
{
    if (language == 6)
        language = 15;
    if (language == 11)
        language = 16;
    for (int i = 0; i < NABBIT_APPLICATION_LANGUAGE_COUNT; ++i)
        if (nabbit_application_languages[i] == language)
            return (supported & (1u << i)) != 0;
    return false;
}

static bool tag(const char *locale, const char *part)
{
    size_t length = strlen(part);
    const char *first = strchr(locale, '-');
    for (const char *p = first ? first + 1 : ""; *p;) {
        const char *end = strchr(p, '-');
        size_t n = end ? (size_t)(end - p) : strlen(p);
        if (n == length && !memcmp(p, part, n))
            return true;
        if (!end)
            break;
        p = end + 1;
    }
    return false;
}

int nabbit_language_resolve(const char *locale, uint32_t supported)
{
    char name[HOST_LOCALE_CAP] = {0};
    int language = -1, alternate = -1;
    if (locale && strlen(locale) < sizeof name) {
        for (size_t i = 0; locale[i] && locale[i] != '.' && locale[i] != '@'; ++i) {
            unsigned char c = (unsigned char)locale[i];
            name[i] = c == '_' ? '-' : c >= 'A' && c <= 'Z' ? (char)(c + 'a' - 'A') : (char)c;
        }
    }
    size_t primary = strcspn(name, "-");
    if (primary == 2) {
        if (!memcmp(name, "en", 2)) {
            language = tag(name, "gb") || tag(name, "au") || tag(name, "nz") || tag(name, "ie")
                               || tag(name, "za")
                           ? 12
                           : 1;
            alternate = language == 1 ? 12 : 1;
        } else if (!memcmp(name, "fr", 2)) {
            language = tag(name, "ca") ? 13 : 2;
            alternate = language == 2 ? 13 : 2;
        } else if (!memcmp(name, "es", 2)) {
            language = primary == strlen(name) || tag(name, "es") ? 5 : 14;
            alternate = language == 5 ? 14 : 5;
        } else if (!memcmp(name, "pt", 2)) {
            language = tag(name, "br") ? 17 : 9;
            alternate = language == 9 ? 17 : 9;
        } else if (!memcmp(name, "zh", 2)) {
            language = tag(name, "hant")                                       ? 16
                       : tag(name, "hans")                                     ? 15
                       : tag(name, "tw") || tag(name, "hk") || tag(name, "mo") ? 16
                                                                               : 15;
        } else {
            static const int basic[] = {0, 3, 4, 7, 8, 10};
            for (unsigned i = 0; i < sizeof basic / sizeof *basic; ++i)
                if (!memcmp(name, nabbit_language_codes[basic[i]], 2))
                    language = basic[i];
        }
    }
    if (nabbit_language_available(language, supported))
        return language;
    if (nabbit_language_available(alternate, supported))
        return alternate;
    if (nabbit_language_available(1, supported))
        return 1;
    for (int i = 0; i < NABBIT_APPLICATION_LANGUAGE_COUNT; ++i)
        if (supported & (1u << i))
            return nabbit_application_languages[i];
    return 1;
}

void nabbit_language_init(uint32_t supported, const char *preference)
{
    char buffer[HOST_LOCALE_CAP];
    const char *system = host_ui_locale(buffer);
    const char *requested = preference && strcmp(preference, "auto") ? preference : system;
    language_mask = supported;
    active_language = nabbit_language_resolve(requested, supported);
    fprintf(stderr, "[language] game=%s preference=%s system=%s supported=%#x\n",
            nabbit_language_code(), preference ? preference : "auto", system, supported);
}

const char *nabbit_language_code(void)
{
    return nabbit_language_codes[active_language];
}
uint32_t nabbit_language_mask(void)
{
    return language_mask;
}
