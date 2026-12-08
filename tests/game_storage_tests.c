#include <windows.h>
#include <stdlib.h>
#include "ipc.h"

#define CHECK(value)                                            \
    do {                                                        \
        if (!(value)) {                                         \
            fprintf(stderr, "line %d: %s\n", __LINE__, #value); \
            exit(1);                                            \
        }                                                       \
    } while (0)
const char *nabbit_image_directory;
void rt_fatal_trace(void)
{
    exit(2);
}
Service *nabbit_open_save(IpcReq *request)
{
    (void)request;
    abort();
}
Service *service_new(const char *name, ServiceHandler handler, void *state)
{
    Service *service = calloc(1, sizeof *service);
    CHECK(service);
    *service = (Service){.name = name, .handler = handler, .state = state, .refs = 1};
    return service;
}
void ipc_return_object(IpcResp *response, Service *service)
{
    response->objects[response->nobjects++] = service;
}

#include "filesystem.c"

static IpcResp call(Service *service, unsigned command, uint64_t first, uint64_t second)
{
    uint64_t data[] = {first, second};
    IpcReq request = {
        .cmd = command, .data = (const uint8_t *)data, .data_size = sizeof data, .nb = 1};
    request.b[0] = (IpcBuf){0x1000, 32};
    IpcResp response = {0};
    service->handler(service, &request, &response);
    return response;
}

int main(int argc, char **argv)
{
    CHECK(argc == 2 || argc == 3);
    bool fallback = argc == 3;
    nabbit_image_directory = argv[1];
    CHECK(VirtualAlloc(G2H(0), 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE) == G2H(0));
    Service fs = {.handler = filesystem};
    IpcResp response = call(&fs, 200, 0, 0);
    CHECK(response.nobjects == 1);
    Service *game = response.objects[0];
    response = call(&fs, 202, 3, UINT64_C(0x0100000000000802));
    CHECK(response.nobjects == 1);
    Service *system = response.objects[0];
    CHECK(call(game, 4, 0, 0).data_size == 8);
    CHECK(call(game, 0, 80, 1).result == 0 && LD8(0x1000) == 'G');
    if (fallback) {
        response = call(system, 4, 0, 0);
        CHECK(response.data_size == 8);
        uint64_t length;
        memcpy(&length, response.data, sizeof length);
        CHECK(length > 0x50);
        CHECK(call(system, 0, 0, 8).result == 0 && LD32(0x1000) == 0x50);
        CHECK(call(system, 0, length - 1, 1).result == 0);
        CHECK(call(system, 0, length, 1).result != 0);
        CHECK(call(system, 0, length, 0).result == 0);
        response = call(&fs, 202, 3, UINT64_C(0x0100000000000802));
        CHECK(response.nobjects == 1);
        Service *other = response.objects[0];
        system->on_close(system);
        free(system);
        system = other;
        CHECK(call(system, 0, 0, 8).result == 0 && LD32(0x1000) == 0x50);
    } else {
        CHECK(call(system, 0, 80, 1).result == 0 && LD8(0x1000) == 'S');
        CHECK(call(system, 0, 81, 1).result != 0);
    }
    CHECK(call(system, 0, UINT64_MAX, 2).result != 0);
    CHECK(call(system, 0, 0, 33).result != 0);
    CHECK(call(&fs, 202, 3, UINT64_C(0x0100000000000803)).result == (2 | 1001 << 9));
    CHECK(call(&fs, 202, 1, UINT64_C(0x0100000000000802)).result == (2 | 1001 << 9));
    system->on_close(system);
    free(system);
    CHECK(call(game, 0, 80, 1).result == 0 && LD8(0x1000) == 'G');
    game->on_close(game);
    free(game);
    puts("Independent game/system storage and read bounds passed");
    return 0;
}
