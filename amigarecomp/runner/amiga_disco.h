/* amiga_disco.h - from the original disks (IPF, CUE) to the game's memory (Zool 2: game/z2_media.c). */
#ifndef AMIGA_DISCO_H
#define AMIGA_DISCO_H

#include <stddef.h>
#include <stdint.h>

#define AMIGA_DISCHI 2

uint32_t amiga_crc32(const uint8_t *p, size_t n);

/* from the CRC32 of the whole file: the disk's number (1-2), 0 unknown */
int amiga_disco_tipo(uint32_t crc_file);
/* from the CRC32 of the whole file: the game's version ("aga", "ecs"...), NULL if it is not a disk */
const char *amiga_disco_versione(uint32_t crc_file);
/* the version of a file (NULL if it is not a known disk or cannot be read) */
const char *amiga_disco_versione_file(const char *percorso);
/* as amiga_disco_cerca, but only the disks of that version */
int amiga_disco_cerca_versione(const char *cartella, const char *versione, char percorsi[AMIGA_DISCHI][512]);
/* the known CRCs, from index 0 (disk 1); 0 after the last */
uint32_t amiga_disco_crc(int indice);

/* the original disks in a folder (with the final slash, or ""), recognised by CRC:
 * fills the places still empty and returns how many it found */
int amiga_disco_cerca(const char *cartella, char percorsi[AMIGA_DISCHI][512]);

/* from a disk and its sibling in the same folder: reads the tracks, builds the image
 * (lung bytes) and checks its CRC. 1 = done; 0 = error, explained in errore. */
int amiga_disco_base(const char *file, uint8_t *base, size_t lung, uint32_t crc_atteso,
                     char *errore, size_t n_errore);

#endif
