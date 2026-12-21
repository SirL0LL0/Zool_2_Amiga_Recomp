/*
 * rom_parser.c - Amiga image for the m68k-recomp-core frontend.
 *
 * The Amiga has no cartridge: the code runs in chip RAM. The frontend however
 * works on an "image" with the 68000 vector table at $000000, so
 * the image given to the recompiler is a snapshot of memory
 * (chip RAM and beyond) taken when the game is about to start, with at its top the
 * vectors the game will install: $0 SSP, $4 entry, $64-$7C interrupt
 * autovectors, $80-$BC traps. The game's tool prepares it
 * (tools/z2_image.c); the engine knows nothing of the game.
 *
 * We stay compatible with the frontend's GenesisRom interface: the Genesis
 * header fields (checksum, names, region) mean nothing here and
 * stay empty.
 */
#include "rom_parser.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define AMIGA_IMAGE_MAX 0x01000000u     /* the whole 24-bit space */

bool rom_parse(const char *path, GenesisRom *out) {
    memset(out, 0, sizeof(*out));
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "[AmigaRecomp] cannot open %s\n", path); return false; }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size < 0x400 || (unsigned long)size > AMIGA_IMAGE_MAX) {
        fprintf(stderr, "[AmigaRecomp] invalid image size: %ld\n", size);
        fclose(f);
        return false;
    }
    out->rom_data = (uint8_t *)malloc((size_t)size);
    if (!out->rom_data || fread(out->rom_data, 1, (size_t)size, f) != (size_t)size) {
        fprintf(stderr, "[AmigaRecomp] reading %s failed\n", path);
        fclose(f);
        free(out->rom_data);
        out->rom_data = NULL;
        return false;
    }
    fclose(f);
    out->rom_size = (uint32_t)size;
    out->initial_sp = rom_read32(out, 0);
    out->initial_pc = rom_read32(out, 4);
    snprintf(out->domestic_name, sizeof out->domestic_name, "AMIGA CHIP RAM IMAGE");
    snprintf(out->overseas_name, sizeof out->overseas_name, "AMIGA CHIP RAM IMAGE");
    if (out->initial_pc == 0 || out->initial_pc >= out->rom_size) {
        fprintf(stderr, "[AmigaRecomp] the entry vector ($4) does not point into the image\n");
        return false;
    }
    return true;
}

void rom_free(GenesisRom *rom) {
    free(rom->rom_data);
    rom->rom_data = NULL;
    rom->rom_size = 0;
}

uint8_t rom_read8(const GenesisRom *rom, uint32_t addr) {
    if (rom->read8_override) return rom->read8_override(addr, rom->read8_user);
    addr &= 0xFFFFFFu;
    return addr < rom->rom_size ? rom->rom_data[addr] : 0xFF;
}

uint16_t rom_read16(const GenesisRom *rom, uint32_t addr) {
    return (uint16_t)(rom_read8(rom, addr) << 8 | rom_read8(rom, addr + 1));
}

uint32_t rom_read32(const GenesisRom *rom, uint32_t addr) {
    return (uint32_t)rom_read16(rom, addr) << 16 | rom_read16(rom, addr + 2);
}
