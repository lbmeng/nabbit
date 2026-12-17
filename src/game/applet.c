#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdatomic.h>

#include "ipc.h"
#include "language.h"
#include "active_profile.h"

static KEvent *focus_event;
static uint32_t focus_handle;
static bool pending_focus = true;
static bool exit_requested, pending_exit;
static unsigned exit_locks;
static uint32_t performance_configuration[2] = {0x92220008, 0x92220008};
static uint32_t self_settings[128];
static _Atomic float main_volume = 1.0f, library_volume = 1.0f;

float nabbit_applet_audio_gain(void)
{
    return atomic_load(&main_volume);
}

void nabbit_applet_request_exit(void)
{
    pthread_mutex_lock(&g_klock);
    if (!exit_requested) {
        exit_requested = pending_exit = true;
        if (focus_event)
            kernel_signal(focus_event);
    }
    pthread_mutex_unlock(&g_klock);
}

bool nabbit_applet_exit_ready(void)
{
    pthread_mutex_lock(&g_klock);
    bool ready = exit_requested && !exit_locks;
    pthread_mutex_unlock(&g_klock);
    return ready;
}

static void unknown(Service *service, IpcReq *request)
{
    FATAL("unimplemented applet interface %s command %u\n", service->name, request->cmd);
}

static void unknown_object(Service *service, IpcReq *req, IpcResp *resp)
{
    (void)resp;
    unknown(service, req);
}

static void audio_controller(Service *service, IpcReq *req, IpcResp *resp)
{
    switch (req->cmd) {
    case 0: {
        if (req->data_size < 8)
            FATAL("missing applet master volumes\n");
        float main = IN(float, 0), library = IN(float, 4);
        if (!isfinite(main) || main < 0 || !isfinite(library) || library < 0)
            FATAL("invalid applet master volume\n");
        atomic_store(&main_volume, main);
        atomic_store(&library_volume, library);
        break;
    }
    case 1:
        OUT(float, 0) = atomic_load(&main_volume);
        resp_size(resp, 4);
        break;
    case 2:
        OUT(float, 0) = atomic_load(&library_volume);
        resp_size(resp, 4);
        break;
    default:
        unknown(service, req);
    }
}

static uint32_t event_handle(bool signaled)
{
    uint32_t write, read;
    KEvent *event = kernel_create_event_pair(&write, &read);
    if (signaled) {
        pthread_mutex_lock(&g_klock);
        kernel_signal(event);
        pthread_mutex_unlock(&g_klock);
    }
    return read;
}

static void common_state(Service *service, IpcReq *req, IpcResp *resp)
{
    switch (req->cmd) {
    case 0:
        resp->copy_handles[resp->ncopy++] = focus_handle;
        break;
    case 1:
        pthread_mutex_lock(&g_klock);
        if (pending_exit) {
            OUT(uint32_t, 0) = 4;
            resp_size(resp, 4);
            pending_exit = false;
            focus_event->signaled = pending_focus;
        } else if (pending_focus) {
            OUT(uint32_t, 0) = 15;
            resp_size(resp, 4);
            pending_focus = false;
            focus_event->signaled = false;
        } else
            resp->result = 128 | 3 << 9;
        pthread_mutex_unlock(&g_klock);
        break;
    case 5:
    case 9:
        OUT(uint8_t, 0) = 1;
        resp_size(resp, 1);
        break;
    case 6:
        OUT(uint32_t, 0) = 1;
        resp_size(resp, 4);
        break;
    case 8:
        OUT(uint8_t, 0) = 0;
        resp_size(resp, 1);
        break;
    case 13:
    case 61:
        resp->copy_handles[resp->ncopy++] = event_handle(false);
        break;
    case 60:
        OUT(uint32_t, 0) = 1920;
        OUT(uint32_t, 4) = 1080;
        resp_size(resp, 8);
        break;
    default:
        unknown(service, req);
    }
}

static void self_controller(Service *service, IpcReq *req, IpcResp *resp)
{
    switch (req->cmd) {
    case 0:
        exit(0);
    case 1:
        pthread_mutex_lock(&g_klock);
        ++exit_locks;
        pthread_mutex_unlock(&g_klock);
        break;
    case 2:
        pthread_mutex_lock(&g_klock);
        if (!exit_locks)
            FATAL("unbalanced applet exit unlock\n");
        --exit_locks;
        pthread_mutex_unlock(&g_klock);
        break;
    case 9:
        resp->copy_handles[resp->ncopy++] = event_handle(true);
        break;
    case 10:
    case 11:
    case 12:
    case 13:
    case 14:
    case 16:
    case 50:
    case 62:
        // The standalone application has fixed focus and operation mode
        if (!req->data_size)
            FATAL("missing self-controller setting\n");
        memcpy(&self_settings[req->cmd], req->data, req->data_size < 4 ? req->data_size : 4);
        break;
    case 40:
        OUT(uint64_t, 0) = 1;
        resp_size(resp, 8);
        break;
    case 69:
        OUT(uint8_t, 0) = 0;
        resp_size(resp, 1);
        break;
    default:
        unknown(service, req);
    }
}

static void window_controller(Service *service, IpcReq *req, IpcResp *resp)
{
    switch (req->cmd) {
    case 1:
        OUT(uint64_t, 0) = 0x1234;
        resp_size(resp, 8);
        break;
    case 10:
        break;
    default:
        unknown(service, req);
    }
}

enum {
    APPLET_NOT_AVAILABLE = 128 | 2 << 9,
    APPLET_OBJECT_INVALID = 128 | 500 << 9,
    APPLET_OUT_OF_BOUNDS = 128 | 503 << 9,
    APPLET_ALLOCATION_FAILED = 128 | 600 << 9,
    APPLET_STORAGE_LIMIT = 1024 * 1024,
};

typedef struct {
    atomic_uint refs;
    pthread_mutex_t lock;
    size_t size;
    uint8_t data[];
} Storage;

static Storage *storage_new(size_t size)
{
    if (!size || size > APPLET_STORAGE_LIMIT)
        return NULL;
    Storage *storage = calloc(1, sizeof *storage + size);
    if (storage) {
        storage->size = size;
        atomic_init(&storage->refs, 0);
        pthread_mutex_init(&storage->lock, NULL);
    }
    return storage;
}

static void storage_close(Service *service)
{
    Storage *storage = service->state;
    if (atomic_fetch_sub(&storage->refs, 1) == 1) {
        pthread_mutex_destroy(&storage->lock);
        free(storage);
    }
}

static Service *storage_service(const char *name, ServiceHandler handler, Storage *storage)
{
    atomic_fetch_add(&storage->refs, 1);
    Service *service = service_new(name, handler, storage);
    service->on_close = storage_close;
    return service;
}

static void storage_accessor(Service *service, IpcReq *req, IpcResp *resp)
{
    Storage *storage = service->state;
    if (req->cmd == 0) {
        OUT(uint64_t, 0) = storage->size;
        resp_size(resp, 8);
    } else if (req->cmd == 10 || req->cmd == 11) {
        IpcBuf *buffer = req->cmd == 10 ? in_buf(req, 0) : out_buf(req, 0);
        if (req->data_size < 8 || !buffer) {
            resp->result = APPLET_OBJECT_INVALID;
            return;
        }
        uint64_t offset = IN(uint64_t, 0);
        if (offset > storage->size) {
            resp->result = APPLET_OUT_OF_BOUNDS;
            return;
        }
        size_t size =
            buffer->size < storage->size - offset ? (size_t)buffer->size : storage->size - offset;
        pthread_mutex_lock(&storage->lock);
        if (size) {
            if (req->cmd == 10)
                memcpy(storage->data + offset, BUFP(buffer), size);
            else
                memcpy(BUFP(buffer), storage->data + offset, size);
        }
        pthread_mutex_unlock(&storage->lock);
    } else
        unknown(service, req);
}

static void storage_handler(Service *service, IpcReq *req, IpcResp *resp)
{
    if (req->cmd == 0)
        ipc_return_object(resp,
                          storage_service("IStorageAccessor", storage_accessor, service->state));
    else
        unknown(service, req);
}

typedef struct LibraryApplet {
    uint8_t *arguments[3];
    size_t argument_sizes[3];
    unsigned argument_count, minimum, maximum;
    uint32_t styles;
    bool started, completed, output_taken, left_justify;
    uint8_t output[12];
    KEvent *state_event, *output_event;
} LibraryApplet;

static pthread_mutex_t applet_lock = PTHREAD_MUTEX_INITIALIZER;
static LibraryApplet *controller_request;

static void controller_complete(LibraryApplet *applet, uint32_t mask, bool canceled)
{
    unsigned count = 0;
    uint32_t first = 0;
    for (unsigned player = 0; player < NABBIT_LOCAL_PLAYERS; ++player) {
        if (!(mask & (1u << player)))
            continue;
        if (!count)
            first = player;
        ++count;
    }
    applet->output[0] = count;
    memcpy(applet->output + 4, &first, sizeof first);
    uint32_t result = canceled ? 2 : 0;
    memcpy(applet->output + 8, &result, sizeof result);
    applet->completed = true;
    if (controller_request == applet)
        controller_request = NULL;
    pthread_mutex_lock(&g_klock);
    if (applet->state_event)
        kernel_signal(applet->state_event);
    if (applet->output_event)
        kernel_signal(applet->output_event);
    pending_focus = true;
    if (focus_event)
        kernel_signal(focus_event);
    pthread_mutex_unlock(&g_klock);
    LOG("[applet] controller support %s: players=%u first=%u\n",
        canceled ? "canceled" : "completed", count, first);
}

static void controller_poll_locked(void)
{
    LibraryApplet *applet = controller_request;
    if (!applet)
        return;
    uint32_t mask = applet->styles & 1 ? nabbit_input_available_players() : 0;
    unsigned count = 0;
    for (unsigned player = 0; player < NABBIT_LOCAL_PLAYERS; ++player)
        count += (mask >> player) & 1;
    bool assigned = !applet->left_justify || mask == (1u << count) - 1;
    if (assigned && count >= applet->minimum && count <= applet->maximum)
        controller_complete(applet, mask, false);
}

void nabbit_applet_controller_poll(void)
{
    pthread_mutex_lock(&applet_lock);
    controller_poll_locked();
    pthread_mutex_unlock(&applet_lock);
}

bool nabbit_applet_controller_request(unsigned *minimum, unsigned *maximum)
{
    pthread_mutex_lock(&applet_lock);
    bool pending = controller_request != NULL;
    if (pending) {
        *minimum = controller_request->minimum;
        *maximum = controller_request->maximum;
    }
    pthread_mutex_unlock(&applet_lock);
    return pending;
}

void nabbit_applet_controller_cancel(void)
{
    pthread_mutex_lock(&applet_lock);
    if (controller_request)
        controller_complete(controller_request, 0, true);
    pthread_mutex_unlock(&applet_lock);
}

static void library_close(Service *service)
{
    LibraryApplet *applet = service->state;
    pthread_mutex_lock(&applet_lock);
    if (controller_request == applet)
        controller_request = NULL;
    for (unsigned index = 0; index < applet->argument_count; ++index)
        free(applet->arguments[index]);
    pthread_mutex_lock(&g_klock);
    if (applet->state_event && !applet->state_event->refs)
        free(applet->state_event);
    if (applet->output_event && !applet->output_event->refs)
        free(applet->output_event);
    pthread_mutex_unlock(&g_klock);
    free(applet);
    pthread_mutex_unlock(&applet_lock);
}

static void library_event(KEvent **event, bool signaled, IpcResp *resp)
{
    if (!*event) {
        *event = calloc(1, sizeof **event);
        if (!*event) {
            resp->result = APPLET_ALLOCATION_FAILED;
            return;
        }
        (*event)->type = KOBJ_EVENT;
        (*event)->signaled = signaled;
    }
    resp->copy_handles[resp->ncopy++] = kernel_new_handle(*event);
}

static void controller_start(LibraryApplet *applet, IpcResp *resp)
{
    if (applet->started || applet->completed || controller_request || applet->argument_count != 3
        || applet->argument_sizes[0] < 0x20 || applet->argument_sizes[1] != 0x14
        || applet->argument_sizes[2] < 7) {
        resp->result = APPLET_OBJECT_INVALID;
        return;
    }
    const uint8_t *private = applet->arguments[1], *support = applet->arguments[2];
    uint32_t private_size, support_size;
    memcpy(&private_size, private, 4);
    memcpy(&support_size, private + 4, 4);
    // FullKey controllers are supplied by the host keyboard and gamepad mapping
    if (private_size != 0x14 || support_size != applet->argument_sizes[2] || private[10] != 0) {
        resp->result = APPLET_OBJECT_INVALID;
        return;
    }
    applet->minimum = support[5] ? 1 : support[0];
    applet->maximum = support[5] ? 1 : support[1];
    applet->left_justify = !support[5] && support[3];
    if (applet->maximum > NABBIT_LOCAL_PLAYERS)
        applet->maximum = NABBIT_LOCAL_PLAYERS;
    if (applet->minimum > applet->maximum || !applet->maximum) {
        resp->result = APPLET_OBJECT_INVALID;
        return;
    }
    memcpy(&applet->styles, private + 12, 4);
    if (!(applet->styles & 1)) {
        resp->result = APPLET_OBJECT_INVALID;
        return;
    }
    applet->started = true;
    controller_request = applet;
    LOG("[applet] controller support requested: players=%u..%u styles=%#x\n", applet->minimum,
        applet->maximum, applet->styles);
    controller_poll_locked();
}

static void library_accessor(Service *service, IpcReq *req, IpcResp *resp)
{
    LibraryApplet *applet = service->state;
    pthread_mutex_lock(&applet_lock);
    switch (req->cmd) {
    case 0:
        library_event(&applet->state_event, applet->completed, resp);
        break;
    case 1:
        OUT(uint8_t, 0) = applet->completed;
        resp_size(resp, 1);
        break;
    case 10:
        controller_start(applet, resp);
        break;
    case 20:
        if (!applet->completed)
            controller_complete(applet, 0, true);
        break;
    case 30:
        if (!applet->completed)
            resp->result = APPLET_NOT_AVAILABLE;
        break;
    case 100: {
        Service *object = req->nin_objects == 1 ? req->in_objects[0] : NULL;
        if (applet->started || applet->completed || applet->argument_count == 3 || !object
            || object->handler != storage_handler) {
            resp->result = APPLET_OBJECT_INVALID;
            break;
        }
        Storage *storage = object->state;
        uint8_t *data = malloc(storage->size);
        if (!data) {
            resp->result = APPLET_ALLOCATION_FAILED;
            break;
        }
        pthread_mutex_lock(&storage->lock);
        memcpy(data, storage->data, storage->size);
        pthread_mutex_unlock(&storage->lock);
        unsigned index = applet->argument_count++;
        applet->arguments[index] = data;
        applet->argument_sizes[index] = storage->size;
        break;
    }
    case 101: {
        if (!applet->completed || applet->output_taken) {
            resp->result = APPLET_NOT_AVAILABLE;
            break;
        }
        Storage *storage = storage_new(sizeof applet->output);
        if (!storage) {
            resp->result = APPLET_ALLOCATION_FAILED;
            break;
        }
        memcpy(storage->data, applet->output, sizeof applet->output);
        applet->output_taken = true;
        pthread_mutex_lock(&g_klock);
        if (applet->output_event)
            applet->output_event->signaled = false;
        pthread_mutex_unlock(&g_klock);
        ipc_return_object(resp, storage_service("IStorage", storage_handler, storage));
        break;
    }
    case 105:
        library_event(&applet->output_event, applet->completed && !applet->output_taken, resp);
        break;
    default:
        unknown(service, req);
    }
    pthread_mutex_unlock(&applet_lock);
}

static void library_creator(Service *service, IpcReq *req, IpcResp *resp)
{
    if (req->cmd == 0) {
        if (req->data_size < 8 || IN(uint32_t, 0) != 12 || IN(uint32_t, 4) != 0) {
            resp->result = APPLET_OBJECT_INVALID;
            return;
        }
        LibraryApplet *applet = calloc(1, sizeof *applet);
        if (!applet) {
            resp->result = APPLET_ALLOCATION_FAILED;
            return;
        }
        Service *accessor = service_new("ILibraryAppletAccessor", library_accessor, applet);
        accessor->on_close = library_close;
        ipc_return_object(resp, accessor);
    } else if (req->cmd == 10) {
        if (req->data_size < 8 || IN(uint64_t, 0) == 0 || IN(uint64_t, 0) > APPLET_STORAGE_LIMIT) {
            resp->result = APPLET_OBJECT_INVALID;
            return;
        }
        Storage *storage = storage_new((size_t)IN(uint64_t, 0));
        if (!storage) {
            resp->result = APPLET_ALLOCATION_FAILED;
            return;
        }
        ipc_return_object(resp, storage_service("IStorage", storage_handler, storage));
    } else
        unknown(service, req);
}

static void application_functions(Service *service, IpcReq *req, IpcResp *resp)
{
    static bool user_returned;
    switch (req->cmd) {
    case 1:
        if (req->data_size < 4)
            FATAL("missing launch parameter type\n");
        if (IN(uint32_t, 0) == 2 && !user_returned) {
            Storage *storage = storage_new(0x88);
            if (!storage)
                FATAL("cannot allocate launch parameter\n");
            uint32_t header[] = {0xc79497ca, 1};
            memcpy(storage->data, header, sizeof header);
            memcpy(storage->data + 8, nabbit_user_id, sizeof nabbit_user_id);
            user_returned = true;
            ipc_return_object(resp, storage_service("IStorage", storage_handler, storage));
        } else
            resp->result = 128 | 2 << 9;
        break;
    case 21:
        memcpy(resp->data, nabbit_language_code(), 8);
        resp_size(resp, 8);
        break;
    case 22:
        break;
    case 23:
        memcpy(resp->data, GAME_DISPLAY_VERSION, sizeof GAME_DISPLAY_VERSION);
        resp_size(resp, 16);
        break;
    case 40:
        OUT(uint8_t, 0) = 0;
        resp_size(resp, 1);
        break;
    case 130:
    case 140:
        resp->copy_handles[resp->ncopy++] = event_handle(false);
        break;
    default:
        unknown(service, req);
    }
}

static void application_proxy(Service *service, IpcReq *req, IpcResp *resp)
{
    static const struct {
        uint32_t command;
        const char *name;
        ServiceHandler handler;
    } interfaces[] = {
        {0, "ICommonStateGetter", common_state},
        {1, "ISelfController", self_controller},
        {2, "IWindowController", window_controller},
        {20, "IApplicationFunctions", application_functions},
        {3, "IAudioController", audio_controller},
        {4, "IDisplayController", unknown_object},
        {10, "IProcessWindingController", unknown_object},
        {11, "ILibraryAppletCreator", library_creator},
        {1000, "IDebugFunctions", unknown_object},
    };
    for (unsigned i = 0; i < sizeof interfaces / sizeof interfaces[0]; ++i) {
        if (interfaces[i].command == req->cmd) {
            ipc_return_object(resp, service_new(interfaces[i].name, interfaces[i].handler, NULL));
            return;
        }
    }
    unknown(service, req);
}

SERVICE("appletOE", applet)
{
    if (req->cmd != 0)
        unknown(s, req);
    if (!focus_event) {
        uint32_t write;
        focus_event = kernel_create_event_pair(&write, &focus_handle);
        pthread_mutex_lock(&g_klock);
        kernel_signal(focus_event);
        pthread_mutex_unlock(&g_klock);
    }
    ipc_return_object(resp, service_new("IApplicationProxy", application_proxy, NULL));
}

static void performance_session(Service *service, IpcReq *req, IpcResp *resp)
{
    if (req->data_size < 4 || IN(uint32_t, 0) >= 2)
        FATAL("invalid performance mode\n");
    uint32_t mode = IN(uint32_t, 0);
    if (req->cmd == 0) {
        if (req->data_size < 8)
            FATAL("missing performance configuration\n");
        performance_configuration[mode] = IN(uint32_t, 4);
    } else if (req->cmd == 1) {
        OUT(uint32_t, 0) = performance_configuration[mode];
        resp_size(resp, 4);
    } else
        unknown(service, req);
}

SERVICE("apm", performance)
{
    if (req->cmd == 0)
        ipc_return_object(resp, service_new("apm:ISession", performance_session, NULL));
    else if (req->cmd == 1) {
        OUT(uint32_t, 0) = 1;
        resp_size(resp, 4);
    } else
        unknown(s, req);
}
