#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host_locale.h"
#include "language.h"

#define CHECK(test)                                            \
    do {                                                       \
        if (!(test)) {                                         \
            fprintf(stderr, "line %d: %s\n", __LINE__, #test); \
            exit(1);                                           \
        }                                                      \
    } while (0)

int main(void)
{
    static const struct {
        const char *locale, *expected;
    } cases[] = {{"ja-JP", "ja"},
                 {"en-US", "en-US"},
                 {"en-GB", "en-GB"},
                 {"en-AU", "en-GB"},
                 {"en-CA", "en-US"},
                 {"fr-FR", "fr"},
                 {"fr-CA", "fr-CA"},
                 {"de-DE", "de"},
                 {"it-IT", "it"},
                 {"es", "es"},
                 {"es-ES", "es"},
                 {"es-MX", "es-419"},
                 {"es-419", "es-419"},
                 {"es-Latn-ES", "es"},
                 {"ko-KR", "ko"},
                 {"nl-BE", "nl"},
                 {"pt-PT", "pt"},
                 {"pt-BR", "pt"},
                 {"ru-RU", "ru"},
                 {"zh-CN", "zh-Hans"},
                 {"zh-SG", "zh-Hans"},
                 {"ZH_hans_CN", "zh-Hans"},
                 {"zh-TW", "zh-Hant"},
                 {"zh-HK", "zh-Hant"},
                 {"zh_TW.UTF-8", "zh-Hant"},
                 {"fr_CA.UTF-8@euro", "fr-CA"},
                 {"zh-Hant-CN", "zh-Hant"},
                 {"zh-Hans-HK", "zh-Hans"},
                 {"ar-SA", "en-US"},
                 {"", "en-US"},
                 {NULL, "en-US"},
                 {"english", "en-US"}};
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i)
        CHECK(!strcmp(nabbit_language_codes[nabbit_language_resolve(cases[i].locale, 0x7fff)],
                      cases[i].expected));
    CHECK(nabbit_language_resolve("pt-BR", 0xffff) == 17);
    CHECK(nabbit_language_resolve("en-US", 2) == 12);
    CHECK(nabbit_language_resolve("fr-CA", 8) == 2);
    CHECK(nabbit_language_resolve("es-MX", 1u << 6) == 5);
    CHECK(nabbit_language_resolve("pt-PT", 1u << 15) == 17);
    CHECK(nabbit_language_resolve("en-US", 4) == 0);
    CHECK(nabbit_language_resolve("zh-TW", 1) == 1);
    CHECK(!nabbit_language_available(-1, 0xffff));
    for (int bit = 0; bit < NABBIT_APPLICATION_LANGUAGE_COUNT; ++bit) {
        int language = nabbit_application_languages[bit];
        CHECK(nabbit_language_available(language, 1u << bit));
        CHECK(!nabbit_language_available(language, 0xffff ^ (1u << bit)));
        CHECK(nabbit_language_find(nabbit_language_codes[language]) == language);
        CHECK(nabbit_language_resolve("unsupported", 1u << bit) == language);
    }
    CHECK(nabbit_language_available(6, 1u << 14));
    CHECK(nabbit_language_available(11, 1u << 13));
    CHECK(nabbit_language_find("invalid") == -1);

#ifdef _WIN32
    char locale[HOST_LOCALE_CAP];
    int language = nabbit_language_resolve(host_ui_locale(locale), 0x7fff);
    const char *expected = nabbit_language_codes[language];
    const char *override = !strcmp(expected, "ja") ? "en-GB" : "ja";
    nabbit_language_init(0x7fff, "auto");
    CHECK(!strcmp(nabbit_language_code(), expected));
    nabbit_language_init(0x7fff, override);
    CHECK(!strcmp(nabbit_language_code(), override));
    nabbit_language_init(0x7fff, "auto");
    CHECK(!strcmp(nabbit_language_code(), expected));
#else
    unsetenv("LC_ALL");
    unsetenv("LC_MESSAGES");
    setenv("LANG", "de_DE.UTF-8", 1);
    nabbit_language_init(0x7fff, "auto");
    CHECK(!strcmp(nabbit_language_code(), "de"));
    setenv("LC_MESSAGES", "zh_HK.UTF-8", 1);
    nabbit_language_init(0x7fff, "auto");
    CHECK(!strcmp(nabbit_language_code(), "zh-Hant"));
    setenv("LC_ALL", "ja_JP.UTF-8", 1);
    nabbit_language_init(0x7fff, "auto");
    CHECK(!strcmp(nabbit_language_code(), "ja"));
    nabbit_language_init(0x7fff, "en-GB");
    CHECK(!strcmp(nabbit_language_code(), "en-GB"));
#endif
    puts("Language tags, NACP bit order, regional fallback and supported choices passed");
    return 0;
}
