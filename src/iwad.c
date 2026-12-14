#include "iwad.h"

#include <stdio.h>
#include <string.h>

#include "i_system.h"

static int32_t read_le32(const unsigned char *p)
{
    return (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24);
}

GameMode_t D3_IwadGameMode(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        I_Error("Cannot open IWAD %s", path);

    unsigned char header[12];
    if (fread(header, 1, sizeof header, f) != sizeof header || memcmp(header, "IWAD", 4) != 0) {
        fclose(f);
        I_Error("%s is not an IWAD", path);
    }
    int32_t numlumps = read_le32(header + 4);
    int32_t dirofs = read_le32(header + 8);
    if (numlumps <= 0 || dirofs <= 0 || fseek(f, dirofs, SEEK_SET) != 0) {
        fclose(f);
        I_Error("%s has a corrupt lump directory", path);
    }

    boolean map01 = false, e4m1 = false, e2m1 = false, e1m1 = false;
    unsigned char entry[16];
    for (int32_t i = 0; i < numlumps && fread(entry, 1, sizeof entry, f) == sizeof entry; i++) {
        const char *name = (const char *)entry + 8;
        map01 |= strncmp(name, "MAP01", 8) == 0;
        e4m1 |= strncmp(name, "E4M1", 8) == 0;
        e2m1 |= strncmp(name, "E2M1", 8) == 0;
        e1m1 |= strncmp(name, "E1M1", 8) == 0;
    }
    fclose(f);

    if (map01) return commercial;
    if (e4m1) return retail;
    if (e2m1) return registered;
    if (e1m1) return shareware;
    I_Error("%s contains no maps", path);
    return indetermined;
}
