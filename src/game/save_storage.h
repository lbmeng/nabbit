#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "host_files.h"
#include "save_format.h"

#ifdef _WIN32
typedef HANDLE SaveHandle;
typedef wchar_t SavePath[HOST_PATH_CAP];
#else
typedef int SaveHandle;
typedef char SavePath[SAVE_PATH_CAP];
#endif

#define FS_ERROR(description) (2u | (description) << 9)

// Called under the save mutex. Paths are relative to the current transaction
uint64_t save_read_generation(SaveHandle file, char name[SAVE_GENERATION_CAP]);
void save_initialize(void);
uint32_t save_publish(void);
uint32_t save_error(void);
bool save_path(const char *relative, SavePath path);
bool save_create(const SavePath path, uint64_t size);
bool save_remove(const SavePath path, bool directory);
bool save_mkdir(const SavePath path);
bool save_rename(const SavePath source, const SavePath destination);
bool save_type(const SavePath path, uint32_t *type);
bool save_open(const SavePath path, uint32_t mode, SaveHandle *handle);
void save_close(SaveHandle handle);
bool save_flush(SaveHandle handle);
bool save_resize(SaveHandle handle, uint64_t size);
bool save_size(SaveHandle handle, uint64_t *size);
bool save_transfer(SaveHandle handle, bool write, uint64_t offset, void *buffer, uint32_t size,
                   uint32_t *transferred);
