/* z2_kit.c - what the runner (inherited from the Formula One Grand Prix and Zool recompilations) expects and Zool 2
 * does not have: no translation, no export.  The media are read by game/z2_media.c. */
#include "amiga_lingue.h"
#include "amiga_esporta.h"
#include "amiga_disco.h"
#include "amiga_debug.h"
#include "amiga_codice.h"
#include <stdio.h>
#include <string.h>

void z2_interpret_until_return(uint32_t pc);
void z2_discovered(uint32_t pc, int function);

void m68k_illegal_trap(uint32_t pc, uint16_t opcode) {
    fprintf(stderr, "[z2] illegal instruction at $%06X (opcode $%04X)\n", pc, opcode);
    amiga_esame("[error] illegal instruction at $%06X (opcode $%04X)", pc, opcode);
}

size_t amiga_lingue_lung_base(void) { return g_amiga_codice->lunghezza; }
uint32_t amiga_lingue_crc_base(void) { return g_amiga_codice->crc_immagine; }
int amiga_lingue_crc_valido(uint32_t crc) { return crc == g_amiga_codice->crc_immagine; }

int amiga_lingue_immagine(const uint8_t *base, int language, uint8_t *chip, size_t n_chip, char *err, size_t ne) {
    (void)language;
    if (n_chip != g_amiga_codice->lunghezza) {
        snprintf(err, ne, "image of %u bytes, %u expected", (unsigned)n_chip, (unsigned)g_amiga_codice->lunghezza);
        return 0;
    }
    memcpy(chip, base, n_chip);
    return 1;
}

int amiga_esporta(const char *disk, const char *folder, char *msg, size_t n_msg) {
    (void)disk; (void)folder;
    snprintf(msg, n_msg, "no Amiga export");
    return 0;
}

/* the debug window asks for AmigaOS's free memory */
uint32_t amiga_librerie_libera(void) { return 0; }

/* jumps with an index computed at run time: Musashi runs them (z2_musashi.c) */
void hybrid_jmp_interpret(uint32_t target_pc) {
    z2_discovered(target_pc & 0xFFFFFFu, 0);
    z2_interpret_until_return(target_pc);
}

void hybrid_call_interpret(uint32_t target_pc) {
    z2_discovered(target_pc & 0xFFFFFFu, 1);
    z2_interpret_until_return(target_pc);
}
