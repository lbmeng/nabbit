#include "game_host.h"
#include <stdlib.h>
#include <string.h>

#include "ipc.h"
#include "active_profile.h"

#define CHECK(value)                                            \
    do {                                                        \
        if (!(value)) {                                         \
            fprintf(stderr, "line %d: %s\n", __LINE__, #value); \
            exit(1);                                            \
        }                                                       \
    } while (0)
Service *nabbit_open_save(IpcReq *req);
void rt_fatal_trace(void)
{
    exit(1);
}
uint64_t plat_now_ns(void)
{
    return test_clock_ns();
}
Service *service_new(const char *name, ServiceHandler handler, void *state)
{
    Service *service = calloc(1, sizeof *service);
    CHECK(service);
    *service = (Service){.name = name, .handler = handler, .state = state, .refs = 1};
    return service;
}
void ipc_return_object(IpcResp *resp, Service *object)
{
    resp->objects[resp->nobjects++] = object;
}

static IpcResp call(Service *service, uint32_t command, const void *data, uint32_t size,
                    const char *path)
{
    IpcReq request = {.cmd = command, .data = data, .data_size = size};
    if (path) {
        strcpy(G2H(0x1000), path);
        request.nx = 1;
        request.x[0] = (IpcBuf){0x1000, strlen(path) + 1};
    }
    IpcResp response = {0};
    service->handler(service, &request, &response);
    return response;
}

static Service *open_file(Service *fs, const char *name, uint32_t mode)
{
    IpcResp response = call(fs, 8, &mode, 4, name);
    CHECK(response.result == 0 && response.nobjects == 1);
    return response.objects[0];
}

static void close_file(Service *file)
{
    file->on_close(file);
    free(file);
}

static IpcResp transfer(Service *file, bool write, uint64_t offset, uint64_t size)
{
    uint64_t payload[] = {0, offset, size};
    IpcReq request = {
        .cmd = write ? 1 : 0, .data = (const uint8_t *)payload, .data_size = sizeof payload};
    if (write) {
        request.na = 1;
        request.a[0] = (IpcBuf){0x2000, 32};
    } else {
        request.nb = 1;
        request.b[0] = (IpcBuf){0x2000, 32};
    }
    IpcResp response = {0};
    file->handler(file, &request, &response);
    return response;
}

int main(int argc, char **argv)
{
#ifdef _WIN32
    CHECK(argc == 3 && _putenv_s("NABBIT_USER_DIR", argv[1]) == 0);
#else
    CHECK(argc == 3 && setenv("NABBIT_USER_DIR", argv[1], 1) == 0);
#endif
    nabbit_profile_init();
    CHECK(test_guest_memory(0x10000));
    uint8_t identity[0x48] = {1};
    identity[0x28] = 1;
    memcpy(identity + 16, nabbit_user_id, 16);
    IpcReq request = {.data = identity, .data_size = sizeof identity};
    Service *fs = nabbit_open_save(&request);
    CHECK(!nabbit_save_busy());
    if (!strcmp(argv[2], "create")) {
        CHECK(!call(fs, 2, NULL, 0, "/nested").result);
        uint64_t create[] = {0, 4};
        CHECK(!call(fs, 0, create, sizeof create, "/nested/data").result);
        CHECK(call(fs, 0, create, sizeof create, "/nested/data").result == (2 | 2 << 9));
        Service *file = open_file(fs, "/nested/data", 3);
        uint64_t size = 42;
        CHECK(!call(file, 3, &size, 8, NULL).result);
        IpcResp response = call(file, 4, NULL, 0, NULL);
        CHECK(!response.result && *(uint64_t *)response.data == 42);
        CHECK(!call(file, 2, NULL, 0, NULL).result);
        close_file(file);
    } else {
        CHECK(!call(fs, 7, NULL, 0, "/nested/data").result);
        if (!strcmp(argv[2], "rollback")) {
            CHECK(!call(fs, 1, NULL, 0, "/nested/data").result);
            CHECK(!call(fs, 3, NULL, 0, "/nested").result);
        }
    }
    for (unsigned i = 0; i < 2; ++i) {
        const char *name = i ? "/two.dat" : "/one.dat";
        if (!strcmp(argv[2], "create")) {
            uint64_t create[] = {0, 4};
            CHECK(call(fs, 0, create, sizeof create, name).result == 0);
            Service *file = open_file(fs, name, 3);
            CHECK(nabbit_save_busy());
            ST32(0x2000, 0x12345678 + i);
            CHECK(transfer(file, true, 0, 4).result == 0);
            CHECK(call(fs, 10, NULL, 0, NULL).result == (2 | 6457 << 9));
            close_file(file);
            CHECK(nabbit_save_busy());
        } else if (!strcmp(argv[2], "rollback")) {
            Service *file = open_file(fs, name, 3);
            ST32(0x2000, 0xdeadbeef);
            CHECK(transfer(file, true, 0, 4).result == 0);
            close_file(file);
        } else {
            Service *file = open_file(fs, name, 1);
            CHECK(!nabbit_save_busy());
            CHECK(transfer(file, false, 0, 4).result == 0);
            CHECK(LD32(0x2000) == 0x12345678 + i);
            IpcResp response = transfer(file, false, 3, 9);
            CHECK(response.result == 0 && *(uint64_t *)response.data == 1);
            CHECK(transfer(file, false, UINT64_MAX, 1).result != 0);
            close_file(file);
        }
    }
    if (!strcmp(argv[2], "create")) {
        CHECK(call(fs, 10, NULL, 0, NULL).result == 0);
        CHECK(!nabbit_save_busy());
        Service *file = open_file(fs, "/one.dat", 2);
        CHECK(nabbit_save_busy());
        close_file(file);
        CHECK(!nabbit_save_busy());
    }
    static const char *bad[] = {"/../outside", "/a/../../outside", "/a\\b", "/C:other", "/NUL",
                                "/a."};
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; ++i)
        CHECK(call(fs, 7, NULL, 0, bad[i]).result == (2 | 6001 << 9));
    CHECK(call(fs, 3, NULL, 0, "/").result != 0);
    puts("Save file and transaction checks passed");
    return 0;
}
