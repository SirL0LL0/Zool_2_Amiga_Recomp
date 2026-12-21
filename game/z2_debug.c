/* z2_debug.c - what the debug mode watches in Zool 2 (filled in as the game's variables are found). */
#include "amiga_debug.h"

static const debug_var_t s_var[] = {
    { 0x010A3E, DV_HEX16, "startup error flag (AGA)" },
};

static const debug_aggancio_t s_hooks[] = {
    { 0, 0 },
};

const debug_gioco_t g_debug_gioco = {
    .var        = s_var,
    .n_var      = sizeof s_var / sizeof s_var[0],
    .agganci    = s_hooks,
    .n_agganci  = 0,
    .annotazioni = "z2_annotations.csv",
};
