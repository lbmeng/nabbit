#include <math.h>
#include <stdlib.h>

#include "kernel.h"
#include "runner_host.h"
#include "runtime_host.h"
#include "ipc.h"
#include "language.h"

#define CHECK(test)                                            \
    do {                                                       \
        if (!(test)) {                                         \
            fprintf(stderr, "line %d: %s\n", __LINE__, #test); \
            exit(1);                                           \
        }                                                      \
    } while (0)

static unsigned child_calls;
static unsigned child_cores;

void rt_fatal_trace(void)
{
    exit(1);
}
const char *loader_symbol_at(uint32_t address, uint32_t *offset)
{
    (void)address;
    *offset = 0;
    return NULL;
}
uint32_t nabbit_random(void)
{
    static uint32_t state = 0x12345678;
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

_Noreturn void runner_fail(const char *message)
{
    fprintf(stderr, "%s\n", message);
    exit(1);
}

static void check_stack_diagnostics(void)
{
    uint32_t page = 0x70000000;
    plat_commit(GUEST_BASE + page, 0x1000);
    plat_commit(GUEST_BASE + MAIN_BASE, 0x1000);
    ST32(MAIN_BASE, 0xeb000000);
    ST32(page + 0xff8, SDK_BASE + 0x3ffffc);
    ST32(page + 0xffc, MAIN_BASE + 4);
    char line[64];
    pthread_mutex_lock(&g_klock);
    CHECK(kernel_stack_callers(page + 0xff8, line, sizeof line) == 1);
    CHECK(!strcmp(line, " 200004"));
    CHECK(kernel_game_callers(page + 0xffc, line, sizeof line) == 1);
    CHECK(kernel_stack_callers(page + 0x1000, line, sizeof line) == 0 && !*line);
    CHECK(kernel_stack_callers(UINT32_MAX - 1, line, sizeof line) == 0);
    CHECK(kernel_stack_callers(page, NULL, 0) == 0);
    CHECK(kernel_stack_callers(page, line, 1) == 0 && !*line);
    pthread_mutex_unlock(&g_klock);
}

SERVICE("fixture", fixture_service)
{
    (void)s;
    if (req->cmd == 42) {
        CHECK(req->nin_objects == 1 && req->in_objects[0]);
        CHECK(!strcmp(req->in_objects[0]->name, "fixture"));
        CHECK(!req->ndomain_in || req->data_size == 0);
        OUT(uint32_t, 0) = 0x55;
        resp_size(resp, 4);
        return;
    }
    CHECK(req->cmd == 41 && req->data_size >= 4);
    OUT(uint32_t, 0) = IN(uint32_t, 0) + 7;
    resp_size(resp, 4);
}

static uint32_t *request(Cpu *cpu, uint32_t type, uint32_t command)
{
    uint32_t *message = G2H(cpu->tpidruro);
    memset(message, 0, 0x100);
    message[0] = type;
    message[1] = 10;
    memcpy(message + 4, "SFCI", 4);
    message[6] = command;
    return message;
}

static void check_ipc(Cpu *cpu)
{
    uint32_t port = ipc_connect_named_port("sm:");
    CHECK(port);
    uint32_t *message = request(cpu, 4, 0);
    CHECK(ipc_handle_request(cpu, port) == 0 && message[6] == 0);
    message = request(cpu, 4, 1);
    memcpy(message + 8, "fixture", 8);
    CHECK(ipc_handle_request(cpu, port) == 0 && message[6] == 0);
    CHECK(message[1] & 0x80000000);
    uint32_t session = message[3];
    CHECK(session);
    message = request(cpu, 4, 41);
    message[8] = 0x12345678;
    CHECK(ipc_handle_request(cpu, session) == 0 && message[8] == 0x1234567f);
    message = request(cpu, 4, 42);
    message[1] |= 0x80000000;
    message[2] = 2;
    message[3] = session;
    CHECK(ipc_handle_request(cpu, session) == 0 && message[8] == 0x55);
    message = request(cpu, 5, 3);
    CHECK(ipc_handle_request(cpu, session) == 0 && message[8] == 0x8000);
    message = request(cpu, 5, 0);
    CHECK(ipc_handle_request(cpu, session) == 0 && message[8] == 1);
    message = request(cpu, 4, 0);
    message[1] = 14;
    message[4] = 1 | 20 << 16;
    message[5] = 1;
    message[6] = 0;
    memcpy(message + 8, "SFCI", 4);
    message[10] = 41;
    message[12] = 100;
    CHECK(ipc_handle_request(cpu, session) == 0 && message[12] == 107);
    for (uint32_t object = 0; object <= 256; object += object ? 255 : 1) {
        message = request(cpu, 4, 0);
        message[1] = 14;
        message[4] = 1 | 1 << 8 | 16 << 16;
        message[5] = 1;
        message[6] = 0;
        memcpy(message + 8, "SFCI", 4);
        message[10] = 42;
        message[12] = object;
        int result = ipc_handle_request(cpu, session);
        CHECK(object == 1 ? result == 0 && message[12] == 0x55 : result != 0);
    }
    message = request(cpu, 4, 0);
    message[0] |= 9 << 16;
    CHECK(ipc_handle_request(cpu, session) != 0);
    message = request(cpu, 4, 0);
    message[1] = 0x3ff;
    CHECK(ipc_handle_request(cpu, session) != 0);
}

static IpcResp call_service(Service *service, uint32_t command, const void *data, uint32_t size)
{
    IpcReq request = {.cmd = command, .data = data, .data_size = size};
    IpcResp response = {0};
    service->handler(service, &request, &response);
    return response;
}

static void check_random_mii(Service *mii)
{
    // Wire bounds cover every appearance field without using the generator tables
    static const uint8_t maxima[] = {
        3, 11, 1,  127, 127, 1,  3,  11, 9,  11, 11, 131, 99, 1,  61, 99, 7,
        6, 7,  12, 18,  23,  99, 8,  6,  11, 12, 18, 17,  8,  18, 35, 99, 8,
        6, 18, 99, 5,   5,   8,  16, 19, 99, 7,  20, 1,   8,  16, 30, 0,
    };
    _Static_assert(sizeof maxima == 0x58 - 0x26, "Mii wire field bounds");
    uint8_t previous_id[16] = {0};
    unsigned genders = 0, colors = 0;
    for (uint32_t age = 0; age <= 3; ++age) {
        for (uint32_t gender = 0; gender <= 2; ++gender) {
            for (uint32_t race = 0; race <= 3; ++race) {
                uint32_t filters[] = {age, gender, race};
                for (unsigned sample = 0; sample < 64; ++sample) {
                    IpcResp response = call_service(mii, 6, filters, sizeof filters);
                    const uint8_t *info = response.data;
                    CHECK(response.result == 0 && response.data_size == 0x58);
                    CHECK((info[8] & 0xc0) == 0x80 && (info[6] & 0xf0) == 0x40);
                    CHECK(memcmp(info, previous_id, sizeof previous_id));
                    memcpy(previous_id, info, sizeof previous_id);
                    CHECK(!memcmp(info + 0x10, "n\0o\0 \0n\0a\0m\0e\0", 14));
                    for (unsigned field = 0; field < sizeof maxima; ++field)
                        CHECK(info[0x26 + field] <= maxima[field]);
                    CHECK(info[0x41] >= 3);
                    CHECK(gender == 2 || info[0x28] == gender);
                    CHECK(info[0x29] == 64 && info[0x2a] == 64);
                    CHECK(info[0x32] == info[0x3c] && info[0x32] == info[0x4a]);
                    if (age == 0 || info[0x28] == 1)
                        CHECK(info[0x4b] == 0 && info[0x4c] == 0);
                    genders |= 1u << info[0x28];
                    colors |= 1u << info[0x27];
                }
            }
        }
    }
    CHECK(genders == 3 && colors == 0xfff);
    const uint32_t invalid[][3] = {{4, 0, 0}, {0, 3, 0}, {0, 0, 4}, {0, UINT32_MAX, 0}};
    for (unsigned index = 0; index < sizeof invalid / sizeof invalid[0]; ++index) {
        IpcResp response = call_service(mii, 6, invalid[index], sizeof invalid[index]);
        CHECK(response.result == (126 | 1 << 9) && response.data_size == 0);
    }
    for (unsigned size = 0; size < 12; ++size)
        CHECK(call_service(mii, 6, invalid[0], size).result == (126 | 1 << 9));
}

static void check_mii(Cpu *cpu)
{
    IpcResp response = call_service(service_lookup("mii:e"), 0, NULL, 0);
    CHECK(response.nobjects == 1);
    Service *mii = response.objects[0];
    for (uint32_t source = 0; source < 4; ++source) {
        response = call_service(mii, 2, &source, sizeof source);
        CHECK(response.result == 0 && response.data_size == 4);
        CHECK(*(uint32_t *)response.data == (source & 2 ? 6 : 0));
        response = call_service(mii, 0, &source, sizeof source);
        CHECK(response.result == 0 && response.data_size == 1 && response.data[0] == 0);
    }
    response = call_service(mii, 1, NULL, 0);
    CHECK(response.data_size == 1 && response.data[0] == 0);

    uint32_t source = 3;
    uint32_t address = cpu->tpidruro + 0x500;
    uint8_t *bytes = G2H(address);
    IpcReq request = {.cmd = 3, .data = (const uint8_t *)&source, .data_size = 4, .nb = 1};
    request.b[0] = (IpcBuf){address, 6 * 0x5c};
    memset(bytes, 0xcd, 0x300);
    response = (IpcResp){0};
    mii->handler(mii, &request, &response);
    CHECK(response.result == 0 && *(uint32_t *)response.data == 6);
    uint8_t defaults[6][0x58];
    for (unsigned i = 0; i < 6; ++i) {
        const uint8_t *entry = bytes + i * 0x5c;
        memcpy(defaults[i], entry, sizeof defaults[i]);
        CHECK((entry[8] & 0xc0) == 0x80 && (entry[6] & 0xf0) == 0x40);
        CHECK(LD32(address + i * 0x5c + 0x58) == 1);
        CHECK(!memcmp(entry + 0x10, "n\0o\0 \0n\0a\0m\0e\0", 14));
        CHECK(entry[0x28] == (i >= 3) && entry[0x29] == 64 && entry[0x2a] == 64);
        CHECK(entry[0x41] == 10 && entry[0x46] == 19 && entry[0x57] == 0);
        for (unsigned j = 0; j < i; ++j)
            CHECK(memcmp(defaults[j], entry, 16));
    }
    CHECK(defaults[0][0x2e] == 4 && defaults[0][0x31] == 68 && defaults[0][0x32] == 8);
    CHECK(defaults[5][0x31] == 12 && defaults[5][0x32] == 1 && defaults[5][0x27] == 7);
    for (unsigned i = 6 * 0x5c; i < 0x300; ++i)
        CHECK(bytes[i] == 0xcd);

    // Short buffers return the completed prefix without touching the remainder
    request.b[0].size = 2 * 0x5c + 7;
    memset(bytes, 0xcd, 0x300);
    response = (IpcResp){0};
    mii->handler(mii, &request, &response);
    CHECK(response.result == (126 | 2 << 9) && *(uint32_t *)response.data == 2);
    for (unsigned i = 2 * 0x5c; i < 0x300; ++i)
        CHECK(bytes[i] == 0xcd);
    request.nb = 0;
    response = (IpcResp){0};
    mii->handler(mii, &request, &response);
    CHECK(response.result == (126 | 2 << 9) && *(uint32_t *)response.data == 0);

    // The second interface and direct builder produce the same wire records
    response = call_service(service_lookup("mii:u"), 0, NULL, 0);
    Service *user = response.objects[0];
    request.cmd = 4;
    request.nb = 1;
    request.b[0].size = 6 * 0x58;
    memset(bytes, 0xcd, 0x300);
    response = (IpcResp){0};
    user->handler(user, &request, &response);
    CHECK(response.result == 0 && *(uint32_t *)response.data == 6);
    CHECK(!memcmp(bytes, defaults, sizeof defaults));
    for (unsigned i = sizeof defaults; i < 0x300; ++i)
        CHECK(bytes[i] == 0xcd);
    for (uint32_t index = 0; index < 6; ++index) {
        response = call_service(user, 7, &index, 4);
        CHECK(response.result == 0 && response.data_size == 0x58);
        CHECK(!memcmp(response.data, defaults[index], 0x58));
    }
    source = 1;
    memset(bytes, 0xcd, 0x300);
    response = (IpcResp){0};
    user->handler(user, &request, &response);
    CHECK(response.result == 0 && *(uint32_t *)response.data == 0);
    for (unsigned i = 0; i < 0x300; ++i)
        CHECK(bytes[i] == 0xcd);
    source = 4;
    CHECK(call_service(user, 2, &source, 4).result == (126 | 1 << 9));
    CHECK(call_service(user, 2, NULL, 0).result == (126 | 1 << 9));
    source = 6;
    CHECK(call_service(user, 7, &source, 4).result == (126 | 1 << 9));
    CHECK(call_service(user, 7, NULL, 0).result == (126 | 1 << 9));
    check_random_mii(user);
}

static void check_applet_storage(Cpu *cpu, Service *proxy)
{
    IpcResp response = call_service(proxy, 11, NULL, 0);
    Service *creator = response.objects[0];
    uint64_t size = 32;
    response = call_service(creator, 10, &size, sizeof size);
    CHECK(response.result == 0 && response.nobjects == 1);
    Service *storage = response.objects[0];
    Service *writer = call_service(storage, 0, NULL, 0).objects[0];
    Service *reader = call_service(storage, 0, NULL, 0).objects[0];
    storage->on_close(storage);
    response = call_service(reader, 0, NULL, 0);
    CHECK(response.data_size == 8 && *(uint64_t *)response.data == size);

    uint32_t address = cpu->tpidruro + 0x500;
    uint64_t offset = 28;
    uint8_t *bytes = G2H(address);
    memcpy(bytes, "abcdefgh", 8);
    IpcReq request = {.cmd = 10, .data = (const uint8_t *)&offset, .data_size = 8, .na = 1};
    request.a[0] = (IpcBuf){address, 8};
    response = (IpcResp){0};
    writer->handler(writer, &request, &response);
    CHECK(response.result == 0);
    writer->on_close(writer);

    memset(bytes, 0xcd, 64);
    request.cmd = 11;
    request.na = 0;
    request.nb = 1;
    request.b[0] = (IpcBuf){address, 64};
    offset = 0;
    response = (IpcResp){0};
    reader->handler(reader, &request, &response);
    CHECK(response.result == 0);
    for (unsigned index = 0; index < 28; ++index)
        CHECK(bytes[index] == 0);
    CHECK(!memcmp(bytes + 28, "abcd", 4));
    for (unsigned index = 32; index < 64; ++index)
        CHECK(bytes[index] == 0xcd);
    offset = size;
    memset(bytes, 0xcd, 64);
    reader->handler(reader, &request, &response);
    CHECK(response.result == 0);
    for (unsigned index = 0; index < 64; ++index)
        CHECK(bytes[index] == 0xcd);
    offset = UINT64_MAX;
    response = (IpcResp){0};
    reader->handler(reader, &request, &response);
    CHECK(response.result == (128 | 503 << 9));
    request.nb = 0;
    response = (IpcResp){0};
    reader->handler(reader, &request, &response);
    CHECK(response.result == (128 | 500 << 9));
    reader->on_close(reader);

    const uint64_t invalid[] = {0, 1024 * 1024 + 1, UINT64_MAX};
    for (unsigned index = 0; index < sizeof invalid / sizeof invalid[0]; ++index)
        CHECK(call_service(creator, 10, &invalid[index], 8).result == (128 | 500 << 9));
    CHECK(call_service(creator, 10, NULL, 0).result == (128 | 500 << 9));
}

static void push_applet_argument(Cpu *cpu, Service *creator, Service *applet, const void *data,
                                 uint64_t size)
{
    Service *storage = call_service(creator, 10, &size, 8).objects[0];
    Service *writer = call_service(storage, 0, NULL, 0).objects[0];
    uint64_t offset = 0;
    uint32_t address = cpu->tpidruro + 0x800;
    memcpy(G2H(address), data, (size_t)size);
    IpcReq request = {.cmd = 10, .data = (const uint8_t *)&offset, .data_size = 8, .na = 1};
    request.a[0] = (IpcBuf){address, size};
    IpcResp response = {0};
    writer->handler(writer, &request, &response);
    CHECK(response.result == 0);
    writer->on_close(writer);
    request = (IpcReq){.cmd = 100, .nin_objects = 1, .in_objects = {storage}};
    response = (IpcResp){0};
    applet->handler(applet, &request, &response);
    CHECK(response.result == 0);
    storage->on_close(storage);
}

static void check_controller_applet(Cpu *cpu, Service *proxy, Service *common)
{
    Service *creator = call_service(proxy, 11, NULL, 0).objects[0];
    Service *hid = service_lookup("hid");
    uint32_t address = cpu->tpidruro + 0x800;
    ST32(address, 0);
    ST32(address + 4, 1);
    ST32(address + 8, 2);
    IpcReq request = {.cmd = 102, .na = 1, .a = {{address, 12}}};
    IpcResp response = {0};
    hid->handler(hid, &request, &response);
    int32_t sticks[4] = {0};
    nabbit_input_update_player(0, true, 0, sticks);
    nabbit_input_update_player(1, false, 0, sticks);
    nabbit_input_update_player(2, false, 0, sticks);

    uint32_t creation[] = {12, 0};
    for (unsigned scenario = 0; scenario < 5; ++scenario) {
        Service *applet = call_service(creator, 0, creation, 8).objects[0];
        CHECK(call_service(applet, 10, NULL, 0).result != 0);
        CHECK(call_service(applet, 30, NULL, 0).result == (128 | 2 << 9));
        uint32_t common_args[8] = {0x20, 0, 3};
        uint32_t private_args[5] = {0x14, 0x21c, 0, 0x1f, 0};
        uint8_t support[0x21c] = {2, 2, 1, 1, 1, 0};
        if (scenario == 3)
            support[0] = 255, support[1] = 0, support[5] = 1;
        push_applet_argument(cpu, creator, applet, common_args, sizeof common_args);
        push_applet_argument(cpu, creator, applet, private_args, sizeof private_args);
        push_applet_argument(cpu, creator, applet, support, sizeof support);
        uint32_t state_event = call_service(applet, 0, NULL, 0).copy_handles[0];
        uint32_t other_state = call_service(applet, 0, NULL, 0).copy_handles[0];
        CHECK(state_event != other_state && handle_get(state_event) == handle_get(other_state));
        uint32_t data_event = call_service(applet, 105, NULL, 0).copy_handles[0];
        CHECK(!handle_get(state_event)->signaled && !handle_get(data_event)->signaled);
        if (scenario == 2) {
            nabbit_input_update_player(1, true, 0, sticks);
            nabbit_input_update_player(2, true, 0, sticks);
        }
        if (scenario == 3) {
            nabbit_input_update_player(0, false, 0, sticks);
            nabbit_input_update_player(2, true, 0, sticks);
        }
        if (scenario == 4)
            nabbit_input_update_player(2, true, 0, sticks);
        CHECK(call_service(applet, 10, NULL, 0).result == 0);
        unsigned minimum, maximum;
        if (scenario != 3) {
            CHECK(nabbit_applet_controller_request(&minimum, &maximum));
            CHECK(minimum == 2 && maximum == 2 && !handle_get(state_event)->signaled);
            CHECK(call_service(applet, 101, NULL, 0).result == (128 | 2 << 9));
            if (scenario == 1)
                nabbit_applet_controller_cancel();
            else {
                nabbit_input_update_player(1, true, 0, sticks);
                nabbit_input_update_player(2, false, 0, sticks);
                nabbit_applet_controller_poll();
            }
        }
        CHECK(!nabbit_applet_controller_request(&minimum, &maximum));
        CHECK(handle_get(state_event)->signaled && handle_get(data_event)->signaled);
        CHECK(call_service(applet, 10, NULL, 0).result != 0);
        CHECK(call_service(applet, 1, NULL, 0).data[0] == 1);
        CHECK(call_service(applet, 30, NULL, 0).result == 0);
        Service *output = call_service(applet, 101, NULL, 0).objects[0];
        CHECK(!handle_get(data_event)->signaled);
        CHECK(call_service(applet, 101, NULL, 0).result == (128 | 2 << 9));
        Service *reader = call_service(output, 0, NULL, 0).objects[0];
        uint64_t offset = 0;
        request = (IpcReq){.cmd = 11,
                           .data = (const uint8_t *)&offset,
                           .data_size = 8,
                           .nb = 1,
                           .b = {{address, 12}}};
        response = (IpcResp){0};
        reader->handler(reader, &request, &response);
        CHECK(response.result == 0 && LD32(address + 4) == (scenario == 3 ? 2 : 0));
        CHECK(LD32(address) == (scenario == 1 ? 0 : scenario == 3 ? 1 : 2));
        CHECK(LD32(address + 8) == (scenario == 1 ? 2 : 0));
        reader->on_close(reader);
        output->on_close(output);
        cpu->r[0] = state_event;
        rt_svc(cpu, 0x16, 0);
        CHECK(handle_get(other_state)->signaled);
        cpu->r[0] = other_state;
        rt_svc(cpu, 0x16, 0);
        cpu->r[0] = data_event;
        rt_svc(cpu, 0x16, 0);
        applet->on_close(applet);
        nabbit_input_update_player(0, true, 0, sticks);
        nabbit_input_update_player(1, false, 0, sticks);
        nabbit_input_update_player(2, false, 0, sticks);
        CHECK(call_service(common, 1, NULL, 0).result == 0);
    }
    creation[0] = 13;
    CHECK(call_service(creator, 0, creation, 8).result != 0);
    ST32(address, 0);
    request = (IpcReq){.cmd = 102, .na = 1, .a = {{address, 4}}};
    response = (IpcResp){0};
    hid->handler(hid, &request, &response);
}

static void check_application_services(Cpu *cpu)
{
    IpcResp response = call_service(service_lookup("appletOE"), 0, NULL, 0);
    CHECK(response.nobjects == 1);
    Service *proxy = response.objects[0];
    check_applet_storage(cpu, proxy);
    response = call_service(proxy, 0, NULL, 0);
    Service *common = response.objects[0];
    response = call_service(common, 0, NULL, 0);
    CHECK(response.ncopy == 1 && handle_get(response.copy_handles[0])->signaled);
    response = call_service(common, 1, NULL, 0);
    CHECK(response.result == 0 && *(uint32_t *)response.data == 15);
    response = call_service(common, 1, NULL, 0);
    CHECK(response.result == (128 | 3 << 9));
    check_controller_applet(cpu, proxy, common);
    response = call_service(proxy, 20, NULL, 0);
    Service *application = response.objects[0];
    static const char *const codes[] = {"en-US", "en-GB",   "ja",      "fr",    "de", "es-419",
                                        "es",    "it",      "nl",      "fr-CA", "pt", "ru",
                                        "ko",    "zh-Hant", "zh-Hans", "pt-BR"};
    for (unsigned i = 0; i < sizeof codes / sizeof *codes; ++i) {
        nabbit_language_init(0xffff, codes[i]);
        IpcResp system = call_service(service_lookup("set"), 0, NULL, 0);
        IpcResp desired = call_service(application, 21, NULL, 0);
        char expected[8] = {0};
        strcpy(expected, codes[i]);
        CHECK(system.data_size == 8 && desired.data_size == 8);
        CHECK(!memcmp(system.data, expected, 8) && !memcmp(desired.data, expected, 8));
    }
    uint32_t kind = 2;
    response = call_service(application, 1, &kind, sizeof kind);
    CHECK(response.nobjects == 1);
    response = call_service(response.objects[0], 0, NULL, 0);
    Service *accessor = response.objects[0];
    response = call_service(accessor, 0, NULL, 0);
    CHECK(*(uint64_t *)response.data == 0x88);
    uint64_t offset = 0;
    IpcReq request = {.cmd = 11, .data = (const uint8_t *)&offset, .data_size = 8, .nb = 1};
    request.b[0] = (IpcBuf){cpu->tpidruro + 0x100, 0x88};
    memset(&response, 0, sizeof response);
    accessor->handler(accessor, &request, &response);
    CHECK(LD32(cpu->tpidruro + 0x100) == 0xc79497ca);
    response = call_service(application, 1, &kind, sizeof kind);
    CHECK(response.result == (128 | 2 << 9));
    response = call_service(service_lookup("apm"), 0, NULL, 0);
    Service *performance = response.objects[0];
    uint32_t configuration[] = {1, 0x12345678};
    response = call_service(performance, 0, configuration, sizeof configuration);
    CHECK(response.result == 0);
    response = call_service(performance, 1, configuration, 4);
    CHECK(*(uint32_t *)response.data == configuration[1]);
    response = call_service(proxy, 3, NULL, 0);
    Service *audio = response.objects[0];
    float volumes[] = {0.5f, 0.25f};
    call_service(audio, 0, volumes, sizeof volumes);
    response = call_service(audio, 1, NULL, 0);
    CHECK(*(float *)response.data == 0.5f && nabbit_applet_audio_gain() == 0.5f);
    response = call_service(audio, 2, NULL, 0);
    CHECK(*(float *)response.data == 0.25f);

    check_mii(cpu);
    uint32_t source = 1;

    Service *reports = service_lookup("prepo:u");
    IpcReq report = {
        .cmd = 10101, .data = (const uint8_t *)&source, .data_size = 16, .nx = 1, .na = 1};
    report.x[0] = (IpcBuf){cpu->tpidruro + 0x100, 8};
    report.a[0] = (IpcBuf){cpu->tpidruro + 0x110, 16};
    ST32(cpu->tpidruro + 0x110, 0x12345678);
    response = (IpcResp){0};
    reports->handler(reports, &report, &response);
    CHECK(response.result == 0 && LD32(cpu->tpidruro + 0x110) == 0x12345678);

    response = call_service(proxy, 1, NULL, 0);
    Service *self = response.objects[0];
    call_service(self, 1, NULL, 0);
    call_service(self, 1, NULL, 0);
    nabbit_applet_request_exit();
    CHECK(!nabbit_applet_exit_ready());
    response = call_service(common, 0, NULL, 0);
    CHECK(handle_get(response.copy_handles[0])->signaled);
    response = call_service(common, 1, NULL, 0);
    CHECK(response.result == 0 && *(uint32_t *)response.data == 4);
    call_service(self, 2, NULL, 0);
    CHECK(!nabbit_applet_exit_ready());
    call_service(self, 2, NULL, 0);
    CHECK(nabbit_applet_exit_ready());
    nabbit_applet_request_exit();
    response = call_service(common, 1, NULL, 0);
    CHECK(response.result == (128 | 3 << 9));
}

static void check_vibration(Cpu *cpu, Service *hid)
{
    uint32_t left = 3, right = 0x10003;
    IpcResp response = call_service(hid, 200, &left, sizeof left);
    CHECK(response.data_size == 8 && *(uint32_t *)response.data == 1);
    CHECK(*(uint32_t *)(response.data + 4) == 1);
    response = call_service(hid, 200, &right, sizeof right);
    CHECK(*(uint32_t *)(response.data + 4) == 2);
    response = call_service(hid, 203, NULL, 0);
    CHECK(response.nobjects == 1);
    CHECK(call_service(response.objects[0], 0, &left, sizeof left).result == 0);
    response = call_service(hid, 205, NULL, 0);
    CHECK(response.data_size == 1 && response.data[0] == 1);

    struct {
        uint32_t handle;
        float value[4];
        uint32_t pad;
        uint64_t aruid;
    } single = {
        left,
        {0.5f, 160, 0.25f, 320},
        0,
        0,
    };
    CHECK(call_service(hid, 201, &single, sizeof single).result == 0);
    CHECK(nabbit_input_rumble() == 0x7fff3fff);
    single.handle = right;
    single.value[0] = 0.25f;
    single.value[2] = 0.75f;
    call_service(hid, 201, &single, sizeof single);
    CHECK(nabbit_input_rumble() == 0x7fffbfff);
    response = call_service(hid, 202, &right, sizeof right);
    CHECK(response.data_size == 16 && !memcmp(response.data, single.value, sizeof single.value));

    // Batch IPC retains each hand, clamps invalid amplitudes, and mixes both bands
    uint32_t handles = cpu->tpidruro + 0x100, values = handles + 0x20;
    ST32(handles, left);
    ST32(handles + 4, right);
    float batch[2][4] = {{1.5f, 160, -0.25f, 320}, {NAN, 160, 0.125f, 320}};
    memcpy(G2H(values), batch, sizeof batch);
    IpcReq request = {.cmd = 206, .nx = 2};
    request.x[0] = (IpcBuf){handles, 8};
    request.x[1] = (IpcBuf){values, 32};
    response = (IpcResp){0};
    hid->handler(hid, &request, &response);
    CHECK(response.result == 0 && nabbit_input_rumble() == 0xffff1fff);
    single.value[0] = single.value[2] = 0;
    call_service(hid, 201, &single, sizeof single);
    CHECK(nabbit_input_rumble() == 0xffff0000);
    single.handle = 0x103;
    single.value[0] = single.value[2] = 1;
    call_service(hid, 201, &single, sizeof single);
    CHECK(nabbit_input_rumble() == 0xffff0000);

    request.x[0].size = 7;
    hid->handler(hid, &request, &response);
    CHECK(response.result != 0 && nabbit_input_rumble() == 0xffff0000);
    request.x[0].size = 8;
    request.x[1].size = 16;
    response = (IpcResp){0};
    hid->handler(hid, &request, &response);
    CHECK(response.result != 0 && nabbit_input_rumble() == 0xffff0000);
    CHECK(call_service(hid, 201, &single, 19).result != 0);

    uint8_t permitted = 0;
    call_service(hid, 204, &permitted, sizeof permitted);
    response = call_service(hid, 205, NULL, 0);
    CHECK(response.data[0] == 0 && nabbit_input_rumble() == 0);
    single.handle = left;
    call_service(hid, 201, &single, sizeof single);
    CHECK(nabbit_input_rumble() == 0);
    permitted = 1;
    call_service(hid, 204, &permitted, sizeof permitted);
    CHECK(nabbit_input_rumble() == 0);
    call_service(hid, 201, &single, sizeof single);
    CHECK(nabbit_input_rumble() == UINT32_MAX);
    call_service(hid, 104, NULL, 0);
    CHECK(nabbit_input_rumble() == 0);
    call_service(hid, 103, NULL, 0);
    CHECK(nabbit_input_rumble() == 0);
}

static uint32_t latest_pad_entry(unsigned player)
{
    uint32_t ring = 0x03309a28 + player * 0x5000;
    return ring + 0x20 + (uint32_t)LD64(ring + 16) * 0x30;
}

static void check_npad_swap(Cpu *cpu, Service *hid)
{
    // Pressing A on the second controller at the title swaps Npad IDs 0 and 1
    int32_t first[] = {100, -200, 0, 0}, second[] = {0, 0, 300, -400};
    nabbit_input_update_player(0, true, 0, first);
    nabbit_input_update_player(1, true, 1, second);
    uint32_t events[2];
    for (uint32_t id = 0; id < 2; ++id) {
        events[id] = call_service(hid, 106, &id, sizeof id).copy_handles[0];
        cpu->r[0] = events[id];
        rt_svc(cpu, 0x17, 0);
        CHECK(cpu->r[0] == 0);
    }
    struct {
        uint32_t a, b;
        uint64_t aruid;
    } swap = {0, 1, 1};
    uint64_t sample = LD64(latest_pad_entry(0));
    CHECK(call_service(hid, 130, &swap, sizeof swap - 1).result != 0);
    swap.b = UINT32_MAX;
    CHECK(call_service(hid, 130, &swap, sizeof swap).result != 0);
    swap.b = 0x20;
    CHECK(call_service(hid, 130, &swap, sizeof swap).result == 0);
    swap.b = 0;
    CHECK(call_service(hid, 130, &swap, sizeof swap).result == 0);
    CHECK(!handle_get(events[0])->signaled && !handle_get(events[1])->signaled);
    CHECK(LD64(latest_pad_entry(0)) == sample);

    swap.b = 1;
    IpcResp response = call_service(hid, 130, &swap, sizeof swap);
    CHECK(response.result == 0 && response.data_size == 0);
    CHECK(handle_get(events[0])->signaled && handle_get(events[1])->signaled);
    CHECK(LD64(latest_pad_entry(0)) == sample + 1);
    CHECK(LD64(latest_pad_entry(0) + 16) == 1 && LD64(latest_pad_entry(1) + 16) == 0);
    CHECK(LD64(latest_pad_entry(0) + 6 * 0x350 + 16) == 1);
    CHECK(!memcmp(G2H(latest_pad_entry(0) + 24), second, sizeof second));
    CHECK(!memcmp(G2H(latest_pad_entry(1) + 24), first, sizeof first));

    // Further input and motor commands must follow the new assignments
    nabbit_input_update_player(0, true, 2, first);
    nabbit_input_update_player(1, true, 0xc0, second);
    CHECK(LD64(latest_pad_entry(0) + 16) == 0xc0 && LD64(latest_pad_entry(1) + 16) == 2);
    struct {
        uint32_t handle;
        float value[4];
    } vibration = {3, {1, 160, 0.5f, 320}};
    CHECK(call_service(hid, 201, &vibration, sizeof vibration).result == 0);
    CHECK(nabbit_input_rumble_player(1) == 0xffff7fff && nabbit_input_rumble_player(0) == 0);
    nabbit_input_update_player(1, false, 1, second);
    CHECK(nabbit_input_available_players() == 2 && !nabbit_input_rumble_player(1));
    CHECK(LD32(0x03309a00) == 0 && LD64(latest_pad_entry(0) + 16) == 0);
    CHECK(call_service(hid, 130, &swap, sizeof swap).result == 0);
    CHECK(nabbit_input_available_players() == 1 && LD64(latest_pad_entry(0) + 16) == 2);
    CHECK(LD32(0x0330ea00) == 0 && LD64(latest_pad_entry(1) + 16) == 0);
}

static void check_local_players(Cpu *cpu, Service *hid)
{
    uint32_t ids = cpu->tpidruro + 0x100;
    for (unsigned player = 0; player < 4; ++player)
        ST32(ids + 4 * player, player);
    IpcReq request = {.cmd = 102, .nx = 1};
    request.x[0] = (IpcBuf){ids, 16};
    IpcResp response = {0};
    hid->handler(hid, &request, &response);
    CHECK(response.result == 0);
    call_service(hid, 103, NULL, 0);
    check_npad_swap(cpu, hid);
    int32_t sticks[4][4] = {
        {1, 2, 3, 4}, {100, 200, 300, 400}, {-1, -2, -3, -4}, {32767, -32767, 0, 0}};
    for (unsigned player = 0; player < 4; ++player) {
        nabbit_input_update_player(player, true, UINT64_C(1) << player, sticks[player]);
        CHECK(LD32(0x03309a00 + player * 0x5000) == 1);
        uint32_t entry = latest_pad_entry(player);
        CHECK(LD64(entry + 16) == (UINT64_C(1) << player));
        CHECK(!memcmp(G2H(entry + 24), sticks[player], sizeof sticks[player]));
        CHECK(LD32(entry + 40) == 3);
        struct {
            uint32_t handle;
            float value[4];
        } vibration = {3 | player << 8, {(player + 1) * 0.25f, 160, 0, 320}};
        CHECK(call_service(hid, 201, &vibration, sizeof vibration).result == 0);
        CHECK(nabbit_input_rumble_player(player)
              == ((uint32_t)((player + 1) * 0.25f * 65535) << 16));
    }
    CHECK(nabbit_input_rumble() == 0x3fff0000);
    uint32_t right = 0x10303;
    response = call_service(hid, 200, &right, sizeof right);
    CHECK(*(uint32_t *)response.data == 1 && *(uint32_t *)(response.data + 4) == 2);
    nabbit_input_update_player(1, false, UINT64_MAX, sticks[1]);
    CHECK(LD32(0x0330ea00) == 0 && nabbit_input_rumble_player(1) == 0);
    uint32_t disconnected = latest_pad_entry(1);
    CHECK(LD64(disconnected + 16) == 0 && LD32(disconnected + 40) == 0);
    for (unsigned axis = 0; axis < 4; ++axis)
        CHECK(LD32(disconnected + 24 + axis * 4) == 0);
    CHECK(LD64(latest_pad_entry(2) + 16) == 4 && nabbit_input_rumble_player(2) == 0xbfff0000);
    nabbit_input_update_player(1, true, 0x80, sticks[1]);
    CHECK(LD32(0x0330ea00) == 1 && nabbit_input_rumble_player(1) == 0);
    CHECK(LD64(latest_pad_entry(1) + 16) == 0x80);
    request.x[0].size = 4;
    hid->handler(hid, &request, &response);
    nabbit_input_update_player(2, true, UINT64_MAX, sticks[2]);
    CHECK(LD32(0x03313a00) == 0 && nabbit_input_rumble_player(2) == 0);
    call_service(hid, 104, NULL, 0);
    for (unsigned player = 0; player < 4; ++player)
        CHECK(nabbit_input_rumble_player(player) == 0);
    nabbit_input_update_player(4, true, 1, sticks[0]);
    CHECK(nabbit_input_rumble_player(4) == 0);
}

static void check_input_services(Cpu *cpu)
{
    Service *hid = service_lookup("hid");
    uint64_t mode[] = {0, 2};
    call_service(hid, 128, mode, sizeof mode);
    IpcResp mode_response = call_service(hid, 129, NULL, 0);
    CHECK(mode_response.data_size == 8 && *(uint64_t *)mode_response.data == 2);
    CHECK(call_service(hid, 126, NULL, 0).result == 0);
    CHECK(call_service(hid, 127, NULL, 0).result == 0);
    IpcResp response = call_service(hid, 0, NULL, 0);
    response = call_service(response.objects[0], 0, NULL, 0);
    CHECK(response.ncopy == 1);
    cpu->r[0] = response.copy_handles[0];
    cpu->r[1] = 0x03300000;
    cpu->r[2] = 0x40000;
    cpu->r[3] = 1;
    rt_svc(cpu, 0x13, 0);
    CHECK(cpu->r[0] == 0);
    call_service(hid, 103, NULL, 0);
    check_vibration(cpu, hid);
    int32_t sticks[] = {-20000, 32767, 100, -200};
    for (unsigned i = 0; i < 40; ++i)
        nabbit_input_update(UINT64_C(0x8000) + i, sticks);
    uint32_t pad = 0x03309a00, ring = pad + 0x28;
    CHECK(LD32(pad) == 1);
    CHECK(LD64(ring + 8) == 17 && LD64(ring + 24) == 16);
    uint32_t latest = ring + 0x20 + (uint32_t)LD64(ring + 16) * 0x30;
    CHECK(LD64(latest) == 40 && LD64(latest + 8) == 40);
    CHECK(LD64(latest + 16) == 0x8027 && LD32(latest + 40) == 3);
    CHECK(!memcmp(G2H(latest + 24), sticks, sizeof sticks));
    uint32_t motion = pad + 0x1758;
    CHECK(LD64(motion + 24) == 0);
    call_service(hid, 66, NULL, 0);
    nabbit_input_update(0, sticks);
    CHECK(LD64(motion + 24) == 1);
    for (unsigned i = 0; i < 39; ++i)
        nabbit_input_update(0, sticks);
    latest = motion + 0x20 + (uint32_t)LD64(motion + 16) * 0x68;
    CHECK(LD64(motion + 8) == 17 && LD64(motion + 24) == 16);
    CHECK(LD64(latest) == 40 && LD64(latest + 16) == 40);
    CHECK(LD64(latest + 8) == 8000000 && LDF(latest + 32) == -1.0f);
    CHECK(LDF(latest + 60) == 1.0f && LDF(latest + 76) == 1.0f && LDF(latest + 92) == 1.0f);
    CHECK(LD32(latest + 96) == 1);
    for (unsigned i = 0; i < 3; ++i)
        CHECK(LDF(latest + 36 + i * 4) == 0.0f);
    call_service(hid, 67, NULL, 0);
    nabbit_input_update(0, sticks);
    CHECK(LD64(latest) == 40);
    uint8_t fusion = 1;
    call_service(hid, 69, &fusion, sizeof fusion);
    response = call_service(hid, 68, NULL, 0);
    CHECK(response.data_size == 1 && response.data[0] == 1);
    response = call_service(hid, 82, NULL, 0);
    CHECK(response.data_size == 1 && response.data[0] == 1);
    call_service(hid, 104, NULL, 0);
    nabbit_input_update(0, sticks);
    CHECK(LD32(pad) == 0);
    check_local_players(cpu, hid);
}

static void check_language_and_account(Cpu *cpu)
{
    Service *settings = service_lookup("set");
    IpcReq request = {.cmd = 5, .nb = 1};
    request.b[0] = (IpcBuf){cpu->tpidruro + 0x100, 17};
    memset(G2H(cpu->tpidruro + 0x100), 0xa5, 32);
    IpcResp response = {0};
    settings->handler(settings, &request, &response);
    CHECK(*(uint32_t *)response.data == 2);
    CHECK(!memcmp(G2H(cpu->tpidruro + 0x108), "en-US\0\0", 8));
    CHECK(*(uint8_t *)G2H(cpu->tpidruro + 0x110) == 0xa5);
    response = call_service(service_lookup("acc:u0"), 4, NULL, 0);
    CHECK(response.data_size == 16 && !memcmp(response.data, "NSMBUDPC", 8));
}

static uint32_t set_affinity(Cpu *cpu, uint32_t handle, int ideal, uint64_t mask)
{
    cpu->r[0] = handle;
    cpu->r[1] = (uint32_t)ideal;
    cpu->r[2] = (uint32_t)mask;
    cpu->r[3] = (uint32_t)(mask >> 32);
    rt_svc(cpu, 0x0f, 0);
    return cpu->r[0];
}

static void check_affinity(Cpu *cpu)
{
    const uint32_t self = 0xffff8000;
    CHECK(set_affinity(cpu, self, 2, 4) == 0);
    rt_svc(cpu, 0x10, 0);
    CHECK(cpu->r[0] == 2);
    cpu->r[2] = self;
    rt_svc(cpu, 0x0e, 0);
    CHECK(cpu->r[0] == 0 && cpu->r[1] == 2 && cpu->r[2] == 4 && cpu->r[3] == 0);
    CHECK(set_affinity(cpu, self, -3, 6) == 0);
    CHECK(set_affinity(cpu, self, -3, 2) == 0xe801);
    CHECK(set_affinity(cpu, self, -1, 2) == 0);
    rt_svc(cpu, 0x10, 0);
    CHECK(cpu->r[0] == 1);
    cpu->r[2] = self;
    rt_svc(cpu, 0x0e, 0);
    CHECK(cpu->r[0] == 0 && cpu->r[1] == UINT32_MAX && cpu->r[2] == 2);
    CHECK(set_affinity(cpu, self, 4, 1) == 0xe201);
    CHECK(set_affinity(cpu, self, 0, UINT64_C(1) << 32) == 0xe201);
    CHECK(set_affinity(cpu, self, 0, 0) == 0xe801);
    CHECK(set_affinity(cpu, self, 0, 2) == 0xe801);
    CHECK(set_affinity(cpu, 0xabcdef, 0, 1) == 0xe401);
    rt_svc(cpu, 0x45, 0);
    CHECK(cpu->r[0] == 0);
    uint32_t event = cpu->r[1];
    CHECK(set_affinity(cpu, event, 0, 1) == 0xe401);
    cpu->r[2] = event;
    rt_svc(cpu, 0x0e, 0);
    CHECK(cpu->r[0] == 0xe401);
    rt_svc(cpu, 0x10, 0);
    CHECK(cpu->r[0] == 1);
    CHECK(set_affinity(cpu, self, -2, 0) == 0);
    rt_svc(cpu, 0x10, 0);
    CHECK(cpu->r[0] == 0);
}

void guest_call(Cpu *cpu, uint32_t address)
{
    if (address == 2) {
        unsigned expected_core = cpu->r[0];
        rt_svc(cpu, 0x10, 0);
        CHECK(cpu->r[0] == expected_core);
        __atomic_fetch_or(&child_cores, 1u << cpu->r[0], __ATOMIC_SEQ_CST);
        __atomic_fetch_add(&child_calls, 1, __ATOMIC_SEQ_CST);
        rt_svc(cpu, 0x0a, 0);
        abort();
    }
    CHECK(address == 1);
    CHECK(cpu->tpidruro >= TLS_BASE);
    CHECK(kernel_current_thread() != NULL);
    check_affinity(cpu);
    check_ipc(cpu);
    check_application_services(cpu);
    check_input_services(cpu);
    check_language_and_account(cpu);
    cpu->r[0] = 0;
    cpu->r[1] = 4;
    cpu->r[2] = 0xffff8001;
    cpu->r[3] = 0;
    rt_svc(cpu, 0x29, 0);
    CHECK(cpu->r[0] == 0 && cpu->r[1] == HEAP_BASE && cpu->r[2] == 0);
    cpu->r[1] = 0x200000;
    rt_svc(cpu, 0x01, 0);
    CHECK(cpu->r[0] == 0 && cpu->r[1] == HEAP_BASE && kernel_heap_size() == 0x200000);
    cpu->r[0] = cpu->r[13] - 0x100;
    cpu->r[2] = HEAP_BASE;
    rt_svc(cpu, 0x06, 0);
    CHECK(cpu->r[0] == 0 && LD64(cpu->r[13] - 0x100) == HEAP_BASE);
    CHECK(LD64(cpu->r[13] - 0xf8) == 0x200000);
    CHECK(LD32(cpu->r[13] - 0xf0) == 5);
    cpu->r[1] = HEAP_MAX + 0x1000;
    rt_svc(cpu, 0x01, 0);
    CHECK(cpu->r[0] == 0xd001 && kernel_heap_size() == 0x200000);

    cpu->r[1] = 0x10000;
    cpu->r[2] = 0x1000;
    cpu->r[3] = 0;
    rt_svc(cpu, 0x15, 0);
    CHECK(cpu->r[0] != 0);
    cpu->r[1] = HEAP_BASE + 1;
    cpu->r[2] = 0x1000;
    cpu->r[3] = 0;
    rt_svc(cpu, 0x15, 0);
    CHECK(cpu->r[0] != 0);
    cpu->r[1] = HEAP_BASE;
    cpu->r[2] = 0x1000;
    cpu->r[3] = 2;
    rt_svc(cpu, 0x15, 0);
    CHECK(cpu->r[0] != 0);
    cpu->r[1] = HEAP_BASE;
    cpu->r[2] = 0x1000;
    cpu->r[3] = 0;
    rt_svc(cpu, 0x15, 0);
    CHECK(cpu->r[0] == 0);
    KTransferMem *transfer = (KTransferMem *)handle_get(cpu->r[1]);
    CHECK(transfer && transfer->addr == HEAP_BASE && transfer->size == 0x1000);
    cpu->r[0] = cpu->r[1];
    rt_svc(cpu, 0x16, 0);

    rt_svc(cpu, 0x45, 0);
    CHECK(cpu->r[0] == 0);
    uint32_t writable = cpu->r[1], readable = cpu->r[2];
    cpu->r[0] = writable;
    rt_svc(cpu, 0x11, 0);
    CHECK(cpu->r[0] == 0);
    ST32(cpu->r[13] - 0x80, readable);
    cpu->r[0] = 0;
    cpu->r[1] = cpu->r[13] - 0x80;
    cpu->r[2] = 1;
    cpu->r[3] = 0;
    rt_svc(cpu, 0x18, 0);
    CHECK(cpu->r[0] == 0 && cpu->r[1] == 0);
    cpu->r[0] = readable;
    rt_svc(cpu, 0x17, 0);
    CHECK(cpu->r[0] == 0);
    cpu->r[0] = 0;
    cpu->r[1] = cpu->r[13] - 0x80;
    cpu->r[2] = 1;
    cpu->r[3] = 0;
    rt_svc(cpu, 0x18, 0);
    CHECK(cpu->r[0] == 0xea01);

    kernel_map_region(STACK_BASE, 0x10000, 0xb, 3);
    for (unsigned core = 0; core < 2; ++core) {
        cpu->r[0] = 44;
        cpu->r[1] = 2;
        cpu->r[2] = core;
        cpu->r[3] = STACK_BASE + 0x10000;
        cpu->r[4] = 0;
        rt_svc(cpu, 0x08, 0);
        CHECK(cpu->r[0] == 0);
        uint32_t child = cpu->r[1];
        CHECK(set_affinity(cpu, child, (int)core, UINT64_C(1) << core) == 0);
        cpu->r[0] = child;
        rt_svc(cpu, 0x09, 0);
        CHECK(cpu->r[0] == 0);
        ST32(cpu->r[13] - 0x80, child);
        cpu->r[0] = 1000000000;
        cpu->r[1] = cpu->r[13] - 0x80;
        cpu->r[2] = 1;
        cpu->r[3] = 0;
        rt_svc(cpu, 0x18, 0);
        CHECK(cpu->r[0] == 0 && cpu->r[1] == 0);
        CHECK(__atomic_load_n(&child_calls, __ATOMIC_SEQ_CST) == core + 1);
        CHECK(!pthread_join(((KThread *)handle_get(child))->host, NULL));
        cpu->r[0] = child;
        rt_svc(cpu, 0x16, 0);
        CHECK(cpu->r[0] == 0 && handle_get(child) == NULL);
    }
    CHECK(__atomic_load_n(&child_cores, __ATOMIC_SEQ_CST) == 3);
}

int main(void)
{
    CHECK(plat_reserve_guest());
    kernel_init();
    check_stack_diagnostics();
    KThread *thread = kernel_create_main_thread(1, 0x10000, 44);
    kernel_run_main(thread, 0, 0, 0, 0);
    CHECK(!pthread_join(thread->host, NULL));
    puts("Kernel memory, event and thread checks passed");
    return 0;
}
