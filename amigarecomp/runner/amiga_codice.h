/* amiga_codice.h — several versions of the same game in one executable.
 *
 * The C generated from each image (AGA, ECS, CD32...) is in a library of its own, with all its
 * symbols renamed with the version's prefix (CMake, tools/rinomina_simboli.cmake): so
 * the func_XXXXXX functions of different versions live together.  Each library also contains
 * amiga_codice_versione.c, which describes its code in an amiga_codice_t (renamed
 * <version>_amiga_codice).  The runner picks the version when it loads the game; the
 * generated code's functions it uses (call_by_address...) go through the chosen version. */
#ifndef AMIGA_CODICE_H
#define AMIGA_CODICE_H
#include <stdint.h>

typedef struct {
    const char *nome;                    /* "aga", "ecs", "cd32" */
    void (*call_by_address)(uint32_t addr);
    int (*dispatch_size)(void);
    int *split_sp_popped;
    uint32_t crc_immagine;               /* the image the C comes from (immagine_crc.h) */
    uint32_t lunghezza;
} amiga_codice_t;

/* all the compiled versions (CMake: codici_versioni.c), ended by NULL */
extern const amiga_codice_t *const g_amiga_codici[];
/* the chosen version (at first the first one) */
extern const amiga_codice_t *g_amiga_codice;

/* chooses by name or by the image's CRC: 1 = found */
int amiga_codice_per_nome(const char *nome);
int amiga_codice_per_crc(uint32_t crc_immagine);

#endif
