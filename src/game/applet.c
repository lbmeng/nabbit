#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdatomic.h>

#include "ipc.h"
#include "language.h"

const uint8_t nabbit_user_id[16] = {'N', 'S', 'M', 'B', 'U', 'D', 'P', 'C', 1, 0, 0, 0, 0, 0, 0, 1};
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

typedef struct {
    uint64_t size;
    uint8_t data[0x88];
} Storage;

static void storage_accessor(Service *service, IpcReq *req, IpcResp *resp)
{
    Storage *storage = service->state;
    if (req->cmd == 0) {
        OUT(uint64_t, 0) = storage->size;
        resp_size(resp, 8);
    } else if (req->cmd == 11) {
        IpcBuf *buffer = out_buf(req, 0);
        if (req->data_size < 8 || !buffer)
            FATAL("invalid applet storage request\n");
        uint64_t offset = IN(uint64_t, 0);
        if (offset > storage->size || buffer->size > storage->size - offset)
            FATAL("applet storage read outside the object\n");
        memcpy(BUFP(buffer), storage->data + offset, buffer->size);
    } else
        unknown(service, req);
}

static void storage_handler(Service *service, IpcReq *req, IpcResp *resp)
{
    if (req->cmd == 0)
        ipc_return_object(resp, service_new("IStorageAccessor", storage_accessor, service->state));
    else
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
            Storage *storage = calloc(1, sizeof *storage);
            if (!storage)
                FATAL("cannot allocate launch parameter\n");
            storage->size = sizeof storage->data;
            uint32_t header[] = {0xc79497ca, 1};
            memcpy(storage->data, header, sizeof header);
            memcpy(storage->data + 8, nabbit_user_id, sizeof nabbit_user_id);
            user_returned = true;
            ipc_return_object(resp, service_new("IStorage", storage_handler, storage));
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
        {11, "ILibraryAppletCreator", unknown_object},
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
