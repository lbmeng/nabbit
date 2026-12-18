#include <openssl/sha.h>

#include "digest.h"

_Static_assert(GAME_DIGEST_SIZE == SHA256_DIGEST_LENGTH, "module digest size");

bool game_digest(const void *data, size_t size, unsigned char output[GAME_DIGEST_SIZE])
{
    return SHA256(data, size, output) != NULL;
}
