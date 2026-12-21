/* z2_vars.c - the game's variables for each version (CD32 symbols; AGA/ECS addresses found with
 * tools/z2_symbols.py and tools/find_equivalent.py). */
#include <string.h>
#include "genesis_runtime.h"
#include "amiga_codice.h"
#include "z2_vars.h"

uint16_t amiga_hw_registro(uint32_t off);

static const z2_vars_t VARS[] = {
    /* version   game list  COP_LOC   MAINGUY  MOVE     FACE     ENERGY   LIVES    TIME     LEVEL    CHEAT
     *           END_OF_STG FADECOL   FADE_CNT ENDICON  after the world choice */
    { "aga",     0x5F17A,   0x1F478,  0x3637D, 0x36460, 0x36462, 0x311AC, 0x311C4, 0x311BC, 0x3637E, 0x10E7E,
                 0x35F80,   0x354FA,  0x354F6, 0x35F82, 0x254CA },
    { "aga_cc",  0x5F17A,   0x1F478,  0x3637D, 0x36460, 0x36462, 0x311AC, 0x311C4, 0x311BC, 0x3637E, 0x10E7E,
                 0x35F80,   0x354FA,  0x354F6, 0x35F82, 0x254CA },
    { "cd32",    0x59062,   0x201F4,  0x2F755, 0x2F838, 0x2F83A, 0x2A0B2, 0x2A0CA, 0x2A0C2, 0x2F756, 0x1165A,
                 0x2F308,   0x2E81A,  0x2E816, 0x2F30A, 0x26510 },
    { "ecs",     0x800,     0,        0x9D823, 0x9D906, 0x9D908, 0x986E8, 0x98700, 0x986F8, 0x9D824, 0x80308,
                 0x9D426,   0x9C99C,  0x9C998, 0x9D428, 0x9471E },
};

const z2_vars_t *z2_vars(void) {
    if (!g_amiga_codice) return NULL;
    for (size_t i = 0; i < sizeof VARS / sizeof VARS[0]; i++)
        if (!strcmp(VARS[i].version, g_amiga_codice->nome)) return &VARS[i];
    return NULL;
}

int z2_in_level(void) {
    const z2_vars_t *v = z2_vars();
    if (!v) return 0;
    uint32_t list = v->cop_loc ? m68k_read32(v->cop_loc)
                               : (uint32_t)amiga_hw_registro(0x80) << 16 | amiga_hw_registro(0x82);
    return list == v->game_list && m68k_read8(v->mainguy_on) != 0;
}
