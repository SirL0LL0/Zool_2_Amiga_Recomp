/* z2_hiscore.c - the high scores of the floppy versions, saved in hiscore/ next to the executable (the CD32 saves
 * its own through nonvolatile.library, game/z2_os.c).
 *
 * HISCR_TAB (CD32 symbols; the CD32 stores the same 112 bytes, $70, with StoreNV): 8 entries of a long score and a
 * 10-letter name, AGA/aga_cc $3120E, ECS $9874A.  The game fills it with its defaults at start-up (FIRST_HISC): the
 * first time it is seen filled, the saved table replaces it; then every change is written (the name is typed one
 * letter at a time, the file follows).  Not saved while a cheat is on (ours or the game's CHEAT word), as the
 * WHDLoad slave does.  Z2_NO_HISCORE=1 neither loads nor saves. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "genesis_runtime.h"
#include "amiga_codice.h"
#include "amiga_files.h"
#include "z2_vars.h"

#define TABLE_LEN 0x70
int z2_cheats_on(void);

static uint32_t table_at(void) {
    if (!g_amiga_codice) return 0;
    const char *v = g_amiga_codice->nome;
    if (!strcmp(v, "aga") || !strcmp(v, "aga_cc")) return 0x3120E;
    if (!strcmp(v, "ecs")) return 0x9874A;
    return 0;
}

static const char *file_name(void) {
    char n[64];
    snprintf(n, sizeof n, "%s_hiscores.bin", g_amiga_codice->nome);
    return amiga_file("hiscore", n);
}

void z2_hiscore_frame(void) {
    static int loaded;
    static uint8_t last[TABLE_LEN];
    uint32_t t = table_at();
    if (!t || getenv("Z2_NO_HISCORE")) return;
    uint8_t now[TABLE_LEN];
    for (int i = 0; i < TABLE_LEN; i++) now[i] = m68k_read8(t + (uint32_t)i);
    if (!loaded) {
        if (!now[4]) return;                              /* not filled yet (the first name's first letter) */
        loaded = 1;
        FILE *f = fopen(file_name(), "rb");
        if (f) {
            uint8_t b[TABLE_LEN];
            if (fread(b, 1, TABLE_LEN, f) == TABLE_LEN) {
                for (int i = 0; i < TABLE_LEN; i++) m68k_write8(t + (uint32_t)i, b[i]);
                memcpy(now, b, sizeof now);
                fprintf(stderr, "[hiscore] loaded %s\n", file_name());
            }
            fclose(f);
        }
        memcpy(last, now, sizeof last);
        return;
    }
    if (!memcmp(now, last, sizeof now)) return;
    memcpy(last, now, sizeof last);
    if (z2_cheats_on()) { fprintf(stderr, "[hiscore] changed with a cheat on: not saved\n"); return; }
    FILE *f = fopen(file_name(), "wb");
    if (f) { fwrite(now, 1, TABLE_LEN, f); fclose(f); fprintf(stderr, "[hiscore] saved %s\n", file_name()); }
}
