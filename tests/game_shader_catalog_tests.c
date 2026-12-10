#include <stdio.h>
#include <stdlib.h>

#include "graphics/catalog.h"

int main(int argc, char **argv)
{
    if (argc != 2)
        return 1;
    FILE *file = fopen(argv[1], "rb");
    if (!file || fseek(file, 0, SEEK_END))
        return 1;
    long size = ftell(file);
    if (size < 0 || size > NABBIT_CATALOG_LIMIT || fseek(file, 0, SEEK_SET))
        return 1;
    unsigned char *data = malloc((size_t)size + 1);
    if (!data || fread(data, 1, (size_t)size, file) != (size_t)size)
        return 1;
    fclose(file);
    NabbitShaderCatalog catalog;
    bool valid = nabbit_catalog_read(data, (size_t)size, &catalog);
    if (valid)
        printf("%u shaders, %u programs\n", catalog.shaders, catalog.programs);
    free(data);
    return valid ? 0 : 2;
}
