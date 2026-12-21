/* amiga_esporta.h - Amiga versions built from the user's disk
 * (floppy ADF and WHDLoad install, .lha); not used by Zool 2. */
#ifndef AMIGA_ESPORTA_H
#define AMIGA_ESPORTA_H

#include <stddef.h>

/* disco: the original disk (IPF or ADF). cartella: where to write; it is created.
 * 1 = done, and msg says what is there and where; 0 = error, explained in msg. */
int amiga_esporta(const char *disco, const char *cartella, char *msg, size_t n_msg);

#endif
