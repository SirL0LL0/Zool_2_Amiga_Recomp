/* amiga_codice_versione.c — compiled into each version's library, with its generated C
 * (see amiga_codice.h): after the symbols are renamed it becomes <version>_amiga_codice.
 * CMake defines AMIGA_CODICE_NOME. */
#include "genesis_runtime.h"
#include "immagine_crc.h"
#include "amiga_codice.h"

int game_dispatch_table_size(void);

const amiga_codice_t amiga_codice = {
    AMIGA_CODICE_NOME,
    call_by_address,
    game_dispatch_table_size,
    &g_split_sp_popped,
    AMIGA_IMAGE_CRC32,
    AMIGA_IMAGE_LUNGHEZZA,
};
