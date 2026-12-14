#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host_error.h"
#include "host_files.h"
#include "host_text.h"
#include "settings.h"

enum { ENTRY_CAP = 128 };

typedef struct {
    const char *key, *value;
} Entry;

typedef struct {
    char data[NABBIT_SETTINGS_FILE_CAP + 1];
    Entry entries[ENTRY_CAP];
    size_t count;
} Document;

static bool valid_key(const char *key)
{
    if (!key || *key < 'a' || *key > 'z')
        return false;
    size_t length = strlen(key);
    if (length >= NABBIT_SETTING_KEY_CAP)
        return false;
    for (const char *p = key; *p; ++p)
        if (!(*p >= 'a' && *p <= 'z') && !(*p >= '0' && *p <= '9') && *p != '.' && *p != '_'
            && *p != '-')
            return false;
    return true;
}

static bool valid_value(const char *value)
{
    if (!value)
        return false;
    size_t length = strlen(value);
    if (length >= NABBIT_SETTING_VALUE_CAP)
        return false;
    if (length && (value[0] == ' ' || value[length - 1] == ' '))
        return false;
    for (const unsigned char *p = (const unsigned char *)value; *p; ++p)
        if (*p < 32 || *p == 127)
            return false;
    return host_utf8(value);
}

static char *trim(char *text)
{
    text += strspn(text, " \t\r");
    size_t length = strlen(text);
    while (length && strchr(" \t\r", text[length - 1]))
        text[--length] = 0;
    return text;
}

static size_t find(const Document *doc, const char *key)
{
    for (size_t i = 0; i < doc->count; ++i)
        if (!strcmp(doc->entries[i].key, key))
            return i;
    return doc->count;
}

static bool read_document(const HostChar *path, Document *doc)
{
    doc->count = 0;
    uint64_t length;
    HostFile file = host_open_read(path, &length);
    if (file == HOST_INVALID_FILE) {
        if (!host_file_missing())
            return false;
        doc->entries[doc->count++] = (Entry){"schema", "1"};
        return true;
    }
    bool ok =
        length <= NABBIT_SETTINGS_FILE_CAP && host_read_exact(file, doc->data, (size_t)length);
    unsigned long error = length > NABBIT_SETTINGS_FILE_CAP ? HOST_TOO_LARGE : host_error_code();
    host_close_file(file);
    if (!ok)
        return host_failure(error);
    size_t read = (size_t)length;
    if (memchr(doc->data, 0, read))
        return host_failure(HOST_FORMAT);
    doc->data[read] = 0;
    if (!host_utf8(doc->data))
        return host_failure(HOST_BAD_DATA);
    char *next = doc->data;
    if (read >= 3 && !memcmp(next, "\xef\xbb\xbf", 3))
        next += 3;
    while (*next) {
        char *line = next;
        next = strchr(line, '\n');
        if (next)
            *next++ = 0;
        else
            next = line + strlen(line);
        line = trim(line);
        if (!*line || *line == '#' || *line == ';')
            continue;
        char *value = strchr(line, '=');
        if (!value)
            return host_failure(HOST_FORMAT);
        *value++ = 0;
        const char *key = trim(line);
        value = trim(value);
        if (!valid_key(key) || !valid_value(value) || find(doc, key) != doc->count)
            return host_failure(HOST_FORMAT);
        if (doc->count == ENTRY_CAP)
            return host_failure(HOST_TOO_LARGE);
        doc->entries[doc->count++] = (Entry){key, value};
    }
    size_t schema = find(doc, "schema");
    if (schema == doc->count)
        return host_failure(HOST_FORMAT);
    if (strcmp(doc->entries[schema].value, "1"))
        return host_failure(HOST_SCHEMA);
    return true;
}

bool nabbit_settings_get(const char *key, char *value, size_t capacity)
{
    if (!valid_key(key) || !value || !capacity)
        return host_failure(HOST_INVALID);
    HostChar root[HOST_PATH_CAP], path[HOST_PATH_CAP];
    if (!host_user_root(root, HOST_PATH_CAP - 32)
        || !host_child_path(path, HOST_PATH_CAP, root, HOST_PATH(NABBIT_SETTINGS_FILE)))
        return false;
    Document *doc = malloc(sizeof *doc);
    if (!doc)
        return host_failure(HOST_NO_MEMORY);
    bool ok = read_document(path, doc);
    if (ok) {
        size_t index = find(doc, key);
        if (index == doc->count)
            ok = host_failure(HOST_MISSING);
        else {
            size_t size = strlen(doc->entries[index].value) + 1;
            if (size > capacity)
                ok = host_failure(HOST_SMALL);
            else
                memcpy(value, doc->entries[index].value, size);
        }
    }
    unsigned long error = host_error_code();
    free(doc);
    if (!ok)
        host_failure(error);
    return ok;
}

static bool write_document(const HostChar *path, const Document *doc)
{
    char *data = malloc(NABBIT_SETTINGS_FILE_CAP + 1);
    if (!data)
        return host_failure(HOST_NO_MEMORY);
    size_t size = 0;
    for (size_t i = 0; i < doc->count; ++i) {
        const Entry *entry = &doc->entries[i];
        size_t required = strlen(entry->key) + strlen(entry->value) + 2;
        if (required > NABBIT_SETTINGS_FILE_CAP - size) {
            free(data);
            return host_failure(HOST_TOO_LARGE);
        }
        size += (size_t)snprintf(data + size, NABBIT_SETTINGS_FILE_CAP + 1 - size, "%s=%s\n",
                                 entry->key, entry->value);
    }
    bool ok = host_replace_file(path, NULL, 0, data, size);
    unsigned long error = host_error_code();
    free(data);
    if (!ok)
        host_failure(error);
    return ok;
}

static bool update(const NabbitSetting *changes, size_t count, bool only_missing, bool compare,
                   const char *expected)
{
    if (!changes || !count || count > ENTRY_CAP)
        return host_failure(HOST_INVALID);
    for (size_t i = 0; i < count; ++i) {
        if (!valid_key(changes[i].key) || !strcmp(changes[i].key, "schema")
            || !valid_value(changes[i].value))
            return host_failure(HOST_INVALID);
        for (size_t j = 0; j < i; ++j)
            if (!strcmp(changes[i].key, changes[j].key))
                return host_failure(HOST_INVALID);
    }
    HostChar root[HOST_PATH_CAP], path[HOST_PATH_CAP], lock_path[HOST_PATH_CAP];
    if (!host_user_root(root, HOST_PATH_CAP - 32) || !host_make_dirs(root)
        || !host_child_path(path, HOST_PATH_CAP, root, HOST_PATH(NABBIT_SETTINGS_FILE))
        || !host_child_path(lock_path, HOST_PATH_CAP, root, HOST_PATH("settings.lock")))
        return false;
    HostFile lock = host_lock_file(lock_path, true);
    if (lock == HOST_INVALID_FILE)
        return false;
    Document *doc = malloc(sizeof *doc);
    bool ok = doc ? read_document(path, doc) : host_failure(HOST_NO_MEMORY);
    if (ok && compare) {
        size_t index = find(doc, changes[0].key);
        bool exists = index < doc->count;
        if (expected ? !exists || strcmp(expected, doc->entries[index].value) : exists)
            ok = host_failure(HOST_RETRY);
    }
    bool changed = false;
    for (size_t i = 0; ok && i < count; ++i) {
        size_t index = find(doc, changes[i].key);
        if (index == ENTRY_CAP)
            ok = host_failure(HOST_TOO_LARGE);
        else if (!only_missing || index == doc->count) {
            if (index == doc->count)
                ++doc->count;
            doc->entries[index] = (Entry){changes[i].key, changes[i].value};
            changed = true;
        }
    }
    if (ok && changed)
        ok = write_document(path, doc);
    unsigned long error = host_error_code();
    free(doc);
    host_close_file(lock);
    if (!ok)
        host_failure(error);
    return ok;
}

bool nabbit_settings_set(const char *key, const char *value)
{
    return update(&(NabbitSetting){key, value}, 1, false, false, NULL);
}

bool nabbit_settings_set_many(const NabbitSetting *changes, size_t count)
{
    return update(changes, count, false, false, NULL);
}

bool nabbit_settings_compare_exchange(const char *key, const char *expected, const char *value)
{
    return update(&(NabbitSetting){key, value}, 1, false, true, expected);
}

bool nabbit_settings_set_default(const char *key, const char *value)
{
    return update(&(NabbitSetting){key, value}, 1, true, false, NULL);
}
