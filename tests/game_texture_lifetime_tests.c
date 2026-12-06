#include <windows.h>
#include <stdlib.h>
#include "nvn/nvn.h"
#undef HLE_FUNC
#define HLE_FUNC(symbol, function) static void function(Cpu *c)
#include "nvn/objects.c"

#define CHECK(value)                                            \
    do {                                                        \
        if (!(value)) {                                         \
            fprintf(stderr, "line %d: %s\n", __LINE__, #value); \
            exit(1);                                            \
        }                                                       \
    } while (0)
static unsigned destroyed, drained;
void rt_fatal_trace(void)
{
    abort();
}
void renderer_sync(void)
{
    ++drained;
}
void backend_texture_destroyed(NvnTexture *texture)
{
    CHECK(texture->width == 8 && drained == 1);
    ++destroyed;
}

int main(void)
{
    CHECK(VirtualAlloc(G2H(0), 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE) == G2H(0));
    NvnPool pool = {.storage = 0x8000, .size = 0x8000};
    SET_HOST(0x1000, &pool);
    Cpu cpu = {0};
    cpu.r[0] = 0x2000;
    hle_nvnTextureBuilderSetDefaults(&cpu);
    G(uint32_t, 0x2000, 0xc) = 1;
    G(uint32_t, 0x2000, 0x10) = G(uint32_t, 0x2000, 0x14) = 8;
    G(uint32_t, 0x2000, 0x18) = 1;
    G(uint32_t, 0x2000, 0x20) = 0x25;
    G(uint64_t, 0x2000, 0x38) = 0x1000;
    cpu.r[0] = 0x3000;
    cpu.r[1] = 0x2000;
    hle_nvnTextureInitialize(&cpu);
    CHECK(cpu.r[0] == 1 && pool.textures);
    NvnTexture *original = pool.textures;
    for (unsigned i = 0; i < 10000; ++i) {
        cpu.r[0] = 0x5000;
        cpu.r[1] = 0x2000;
        hle_nvnTextureInitialize(&cpu);
        CHECK(HOST(NvnTexture, 0x5000) == original);
        cpu.r[0] = 0x5000;
        cpu.r[1] = 0x3000;
        hle_nvnTextureCompare(&cpu);
        CHECK(cpu.r[0] == 1);
        cpu.r[0] = 0x5000;
        hle_nvnTextureFinalize(&cpu);
    }
    CHECK(pool.textures == original && original->pool_next == NULL);
    NvnTexture different = *original;
    SET_HOST(0x5000, &different);
    different.debug_id++;
    different.backend = (void *)(uintptr_t)1;
    different.label[0] = 'x';
    cpu.r[0] = 0x5000;
    cpu.r[1] = 0x3000;
    hle_nvnTextureCompare(&cpu);
    CHECK(cpu.r[0] == 1);
    different.swizzle[0] ^= 1;
    cpu.r[0] = 0x5000;
    cpu.r[1] = 0x3000;
    hle_nvnTextureCompare(&cpu);
    CHECK(cpu.r[0] == 0);
    different = *original;
    different.pool_offset++;
    cpu.r[0] = 0x5000;
    cpu.r[1] = 0x3000;
    hle_nvnTextureCompare(&cpu);
    CHECK(cpu.r[0] == 0);
    memcpy(G2H(0x4000), G2H(0x3000), 0xc0);
    cpu.r[0] = 0x3000;
    hle_nvnTextureFinalize(&cpu);
    CHECK(HOST(NvnTexture, 0x3000) == NULL && destroyed == 0);
    cpu.r[0] = 0x4000;
    hle_nvnTextureGetWidth(&cpu);
    CHECK(cpu.r[0] == 8);
    cpu.r[0] = 0x4000;
    hle_nvnTextureFinalize(&cpu);
    CHECK(destroyed == 0);
    release_pool_textures(&pool);
    CHECK(destroyed == 1 && drained == 1 && pool.textures == NULL);
    release_pool_textures(&pool);
    CHECK(destroyed == 1 && drained == 1);
    puts("Texture copies share pool-owned resources until rendering is drained");
    return 0;
}
