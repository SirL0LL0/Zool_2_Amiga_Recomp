/* amiga_lingue.h - from the disk's base to the chip RAM image, in
 * Italian or English (a game tool generates the data; not used by Zool 2). */
#ifndef AMIGA_LINGUE_H
#define AMIGA_LINGUE_H

#include <stddef.h>
#include <stdint.h>

enum { LINGUA_ITALIANO = 0, LINGUA_INGLESE = 1 };

size_t   amiga_lingue_lung_base(void);
uint32_t amiga_lingue_crc_base(void);
/* is the image recognised (Italian or English of this version)? */
int      amiga_lingue_crc_valido(uint32_t crc);
/* chip: 1 MB. 1 = done and checked; 0 = error explained in errore */
int      amiga_lingue_immagine(const uint8_t *base, int lingua, uint8_t *chip, size_t n_chip,
                               char *errore, size_t n_errore);

#endif
