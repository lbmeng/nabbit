// IPC message parsing / serialization and session management.
#include <stdlib.h>
#include <string.h>

#include "rt.h"
#include "ipc.h"

#if defined(__linux__)
extern const ServiceDef __start_services[], __stop_services[];
#else
// PE/COFF: .svc$a < .svc$m (entries, ipc.h) < .svc$z (the linker sorts by the text after '$')
__attribute__((section(".svc$a"), used)) static const ServiceDef __start_services[1];
__attribute__((section(".svc$z"), used)) static const ServiceDef __stop_services[1];
#endif

static void stub_handler(Service *s, IpcReq *req, IpcResp *resp) {
    (void)resp;
    FATAL("unimplemented IPC service %s command %u\n", s->name, req->cmd);
}

Service *service_new(const char *name, ServiceHandler h, void *state) {
    Service *s = calloc(1, sizeof *s);
    s->name = strdup(name);
    s->handler = h;
    s->state = state;
    return s;
}

Service *service_lookup(const char *name) {
    const ServiceDef *start = __start_services, *stop = __stop_services;
    __asm__("" : "+r"(start), "+r"(stop));
    for (const ServiceDef *d = start; d < stop; d++)
        if (d->name && !strcmp(d->name, name)) return service_new(name, d->handler, NULL);
    LOG("[ipc] no HLE implementation for service '%s', will stop on first command\n", name);
    return service_new(name, stub_handler, NULL);
}

void ipc_return_object(IpcResp *resp, Service *s) { resp->objects[resp->nobjects++] = s; }

static uint32_t session_new(Service *s) {
    KSession *k = calloc(1, sizeof *k);
    k->obj.type = KOBJ_SESSION;
    k->svc = s;
    s->refs++;
    return kernel_new_handle(&k->obj);
}

static void service_release(Service *s) {
    if (s && --s->refs == 0 && s->on_close) s->on_close(s);
}

uint32_t ipc_connect_named_port(const char *name) {
    if (!strcmp(name, "sm:")) return session_new(service_lookup("sm:"));
    LOG("[ipc] ConnectToNamedPort('%s') unsupported\n", name);
    return 0;
}

// ------------------------------------------------------------------ sm:
SERVICE("sm:", sm_handler) {
    (void)s;
    switch (req->cmd) {
    case 0: break;  // RegisterClient
    case 1: {  // GetServiceHandle(name)
        char name[9] = {0};
        memcpy(name, req->data, 8);
        LOG("[sm] GetService %s\n", name);
        ipc_return_object(resp, service_lookup(name));
        break;
    }
    default:
        LOG("[sm] unknown cmd %u\n", req->cmd);
    }
}

// ------------------------------------------------------------------ message codec
static uint64_t buf_addr(const uint32_t *w) {
    return w[1] | ((uint64_t)(w[2] >> 28) << 32) | ((uint64_t)((w[2] >> 2) & 7) << 36);
}

int ipc_handle_request(Cpu *c, uint32_t handle) {
    KObject *o = handle_get(handle);
    if (!o || o->type != KOBJ_SESSION) {
        LOG("[ipc] SendSyncRequest on bad handle %x\n", handle);
        return 0xE401;
    }
    KSession *sess = (KSession *)o;
    uint32_t *msg = (uint32_t *)G2H(c->tpidruro);
    IpcReq req = {0};
    IpcResp resp = {0};
    req.type = msg[0] & 0xFFFF;
    int nx = (msg[0] >> 16) & 0xF, na = (msg[0] >> 20) & 0xF, nb = (msg[0] >> 24) & 0xF;
    uint32_t raw_words = msg[1] & 0x3FF;
    uint32_t cflags = (msg[1] >> 10) & 0xF;
    if (nx > 8 || na > 8 || nb > 8 || (msg[0] >> 28)) { LOG("[ipc] rejected message for %s at codec line %d\n", sess->svc->name, __LINE__); return 0xF001; }
    uint32_t *limit = msg + 0x40;
    uint32_t *p = msg + 2;
    if (msg[1] & 0x80000000u) {
        uint32_t hd = *p++;
        if (hd & 1) { req.pid = p[0] | ((uint64_t)p[1] << 32); p += 2; }
        req.ncopy = (hd >> 1) & 0xF;
        req.nmove = (hd >> 5) & 0xF;
        if (req.ncopy > 8 || req.nmove > 8 || req.ncopy + req.nmove > limit - p) { LOG("[ipc] rejected message for %s at codec line %d\n", sess->svc->name, __LINE__); return 0xF001; }
        for (int i = 0; i < req.ncopy; i++) req.copy_handles[i] = *p++;
        for (int i = 0; i < req.nmove; i++) req.move_handles[i] = *p++;
    }
    if (nx * 2 + (na + nb) * 3 > limit - p) { LOG("[ipc] rejected message for %s at codec line %d\n", sess->svc->name, __LINE__); return 0xF001; }
    for (int i = 0; i < nx; i++, p += 2) {
        req.x[i].addr = p[1] | ((uint64_t)((p[0] >> 12) & 0xF) << 32) | ((uint64_t)((p[0] >> 6) & 0x7) << 36);
        req.x[i].size = p[0] >> 16;
    }
    req.nx = nx;
    for (int i = 0; i < na; i++, p += 3) {
        req.a[i].size = p[0] | ((uint64_t)((p[2] >> 24) & 0xF) << 32);
        req.a[i].addr = buf_addr(p);
    }
    req.na = na;
    for (int i = 0; i < nb; i++, p += 3) {
        req.b[i].size = p[0] | ((uint64_t)((p[2] >> 24) & 0xF) << 32);
        req.b[i].addr = buf_addr(p);
    }
    req.nb = nb;
    if (raw_words > (uint32_t)(limit - p)) { LOG("[ipc] rejected message for %s at codec line %d\n", sess->svc->name, __LINE__); return 0xF001; }
    uint32_t *raw = p;
    // raw data is aligned to 16 bytes relative to the message start
    uint32_t *aligned = (uint32_t *)(((uintptr_t)raw + 15) & ~(uintptr_t)15);
    if (cflags >= 2) {
        uint32_t *cdesc = raw + raw_words;
        int ncd = cflags == 2 ? 1 : (int)cflags - 2;
        if (ncd > 8 || ncd * 2 > limit - cdesc) { LOG("[ipc] rejected message for %s at codec line %d\n", sess->svc->name, __LINE__); return 0xF001; }
        for (int i = 0; i < ncd; i++) {
            req.c[i].addr = cdesc[2 * i] | ((uint64_t)(cdesc[2 * i + 1] & 0xFFFF) << 32);
            req.c[i].size = cdesc[2 * i + 1] >> 16;
        }
        req.nc = ncd;
    }
    IpcBuf *groups[] = {req.x, req.a, req.b, req.c};
    int counts[] = {req.nx, req.na, req.nb, req.nc};
    for (int group = 0; group < 4; ++group) {
        for (int i = 0; i < counts[group]; ++i) {
            IpcBuf *buffer = &groups[group][i];
            if (buffer->size && (buffer->addr > UINT32_MAX || buffer->size > UINT32_MAX
                    || !kernel_mapped(buffer->addr, (uint32_t)buffer->size))) {
                LOG("[ipc] unmapped buffer group %d index %d address %llx size %llx\n",
                    group, i, (unsigned long long)buffer->addr, (unsigned long long)buffer->size);
                { LOG("[ipc] rejected message for %s at codec line %d\n", sess->svc->name, __LINE__); return 0xF001; }
            }
        }
    }
    // Back output buffers before host code writes them
    for (int i = 0; i < req.nb; i++) if (req.b[i].size) plat_commit(GUEST_BASE + req.b[i].addr, req.b[i].size);
    for (int i = 0; i < req.nc; i++) if (req.c[i].size) plat_commit(GUEST_BASE + req.c[i].addr, req.c[i].size);

    if (req.type == 2) {  // close
        LOG("[ipc] close session %s (handle %x)\n", sess->svc->name, handle);
        if (!sess->domain) service_release(sess->svc);
        return 0;
    }
    uint8_t *payload = (uint8_t *)aligned;
    uint8_t *raw_end = (uint8_t *)(raw + raw_words);
    uint8_t *payload_end = raw_end;
    if (payload + 16 > raw_end) { LOG("[ipc] rejected message for %s at codec line %d\n", sess->svc->name, __LINE__); return 0xF001; }
    bool dom = false;
    if (req.type == 4 || req.type == 6) {
        if (sess->domain) {
            dom = true;
            uint8_t dcmd = payload[0];
            uint8_t nin = payload[1];
            uint16_t dsize = *(uint16_t *)(payload + 2);
            req.domain_obj = *(uint32_t *)(payload + 4);
            if (dcmd == 2) {  // close object
                if (req.domain_obj < 256) {
                    Service *so = sess->domain->objs[req.domain_obj];
                    sess->domain->objs[req.domain_obj] = NULL;
                    service_release(so);
                }
                goto write_response;
            }
            if (dsize < 16 || nin > 8 || payload + 16 + dsize + 4 * nin > raw_end) { LOG("[ipc] rejected message for %s at codec line %d\n", sess->svc->name, __LINE__); return 0xF001; }
            req.ndomain_in = nin;
            req.nin_objects = nin;
            for (int i = 0; i < nin; i++) {
                uint32_t id = *(uint32_t *)(payload + 16 + dsize + 4 * i);
                req.domain_in_objs[i] = id;
                if (id >= 256 || !sess->domain->objs[id]) return 0xE401;
                req.in_objects[i] = sess->domain->objs[id];
            }
            payload_end = payload + 16 + dsize;
            payload += 16;
        } else {
            req.nin_objects = req.ncopy;
            for (int i = 0; i < req.ncopy; i++) {
                KObject *object = handle_get(req.copy_handles[i]);
                if (object && object->type == KOBJ_SESSION && !((KSession *)object)->domain)
                    req.in_objects[i] = ((KSession *)object)->svc;
            }
        }
        if (payload + 16 > raw_end || memcmp(payload, "SFCI", 4)) { LOG("[ipc] rejected message for %s at codec line %d\n", sess->svc->name, __LINE__); return 0xF001; }
        req.cmd = *(uint32_t *)(payload + 8);
        req.data = payload + 16;
        req.data_size = (uint32_t)(payload_end - (payload + 16));
        Service *target = sess->svc;
        if (sess->domain) {
            target = req.domain_obj < 256 ? sess->domain->objs[req.domain_obj] : NULL;
            if (!target) { LOG("[ipc] domain object %u missing\n", req.domain_obj); return 0xE401; }
        }
        if (ENV("NABBIT_TRACE_IPC")) LOG("[ipc] %s cmd %u\n", target->name, req.cmd);
        target->handler(target, &req, &resp);
    } else if (req.type == 5 || req.type == 7) {  // control
        req.cmd = *(uint32_t *)(payload + 8);
        switch (req.cmd) {
        case 0:  // ConvertCurrentObjectToDomain
            sess->domain = calloc(1, sizeof(Domain));
            sess->domain->objs[1] = sess->svc;
            resp_size(&resp, 4);
            *(uint32_t *)resp.data = 1;
            break;
        case 2: case 4: {  // CloneCurrentObject(Ex)
            uint32_t h = session_new(sess->svc);
            ((KSession *)handle_get(h))->domain = sess->domain;
            resp.move_handles[resp.nmove++] = h;
            break;
        }
        case 3:  // QueryPointerBufferSize
            *(uint16_t *)resp.data = 0x8000;
            resp_size(&resp, 4);
            break;
        default:
            LOG("[ipc] control cmd %u\n", req.cmd);
        }
    } else {
        LOG("[ipc] message type %u\n", req.type);
    }

write_response:;
    if (ENV("NABBIT_TRACE_IPC"))
        for (int i = 0; i < resp.ncopy; i++) LOG("[ipc]   %s cmd %u -> copy handle %x\n", sess->svc->name, req.cmd, resp.copy_handles[i]);
    uint32_t domain_out[8];
    int ndomain_out = 0;
    for (int i = 0; i < resp.nobjects; i++) {
        if (dom) {
            int id = 1;
            while (id < 256 && sess->domain->objs[id]) id++;
            if (id == 256) FATAL("IPC domain object table is full\n");
            sess->domain->objs[id] = resp.objects[i];
            resp.objects[i]->refs++;
            domain_out[ndomain_out++] = id;
        } else {
            resp.move_handles[resp.nmove++] = session_new(resp.objects[i]);
        }
    }
    memset(msg, 0, 0x100);
    uint32_t *w = msg;
    int has_handles = resp.ncopy || resp.nmove;
    uint32_t payload_words = 4 + (resp.data_size + 3) / 4;
    if (dom) payload_words += 4 + ndomain_out;
    uint32_t raw_size = payload_words + 4;
    w[0] = 0;
    w[1] = raw_size | (has_handles ? 0x80000000u : 0);
    uint32_t *q = w + 2;
    if (has_handles) {
        *q++ = (resp.ncopy << 1) | (resp.nmove << 5);
        for (int i = 0; i < resp.ncopy; i++) *q++ = resp.copy_handles[i];
        for (int i = 0; i < resp.nmove; i++) *q++ = resp.move_handles[i];
    }
    uint32_t *out = (uint32_t *)(((uintptr_t)q + 15) & ~(uintptr_t)15);
    if (out + payload_words > limit) FATAL("IPC response exceeds the TLS message buffer\n");
    if (dom) {
        out[0] = ndomain_out;
        out += 4;
    }
    memcpy(out, "SFCO", 4);
    out[1] = 0;
    out[2] = resp.result;
    out[3] = 0;
    memcpy(out + 4, resp.data, resp.data_size);
    if (dom)
        for (int i = 0; i < ndomain_out; i++) out[4 + (resp.data_size + 3) / 4 + i] = domain_out[i];
    return 0;
}
