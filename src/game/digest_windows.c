#include <windows.h>
#include <bcrypt.h>

#include "digest.h"

bool game_digest(const void *data, size_t size, unsigned char output[GAME_DIGEST_SIZE])
{
    BCRYPT_ALG_HANDLE algorithm;
    if (size > MAXDWORD
        || BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, NULL, 0) != 0)
        return false;
    BCRYPT_HASH_HANDLE hash = NULL;
    bool ok = BCryptCreateHash(algorithm, &hash, NULL, 0, NULL, 0, 0) == 0;
    if (ok)
        ok = BCryptHashData(hash, (unsigned char *)data, (ULONG)size, 0) == 0
             && BCryptFinishHash(hash, output, GAME_DIGEST_SIZE, 0) == 0;
    if (hash)
        BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(algorithm, 0);
    return ok;
}
