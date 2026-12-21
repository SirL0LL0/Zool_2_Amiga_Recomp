/* z2_image.c - the memory image of a Zool 2 version, from the user's original media (game/z2_media.c), for the
 * recompiler.  The program builds the same image at start-up and checks its CRC.
 *
 *     z2_image <disk or cue> <output.bin> [list]
 *
 * "list" also prints the files of the media. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "z2_media.h"

uint32_t amiga_crc32(const uint8_t *p, size_t n);

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: z2_image <disk or cue> <output.bin> [list]\n"); return 2; }
    char err[600];
    if (!z2_media_open(argv[1], err, sizeof err)) { fprintf(stderr, "%s\n", err); return 1; }
    size_t size = !strcmp(z2_media_version(), "ecs") ? 0x100000u : Z2_MEMORY;
    uint8_t *mem = calloc(1, Z2_MEMORY);
    if (!z2_build_image(mem, size, err, sizeof err)) { fprintf(stderr, "%s\n", err); return 1; }
    FILE *f = fopen(argv[2], "wb");
    if (!f || fwrite(mem, 1, size, f) != size) { fprintf(stderr, "cannot write %s\n", argv[2]); return 1; }
    fclose(f);
    printf("%s: version %s, image CRC %08X\n", argv[2], z2_media_version(), amiga_crc32(mem, size));
    if (argc > 3 && !strcmp(argv[3], "list"))
        for (int i = 0; z2_file_size(i) || i < 4; i++)
            if (z2_file_size(i)) printf("  %d %u\n", i, z2_file_size(i));
    return 0;
}
