/* z2_media.h - the original Zool 2 media (game/z2_media.c). */
#ifndef Z2_MEDIA_H
#define Z2_MEDIA_H
#include <stddef.h>
#include <stdint.h>

#define Z2_MEMORY  0x200000u     /* 2 MB of chip memory (A1200, CD32) */
#define Z2_PROGRAM 0x10000u      /* first hunk */
#define Z2_STACK   0x00FF00u     /* initial stack, under the program */

/* mounts the media set of a file (both floppies of its version, or the CD); 1 = done */
int z2_media_open(const char *file, char *err, size_t ne);
/* version of the mounted media ("aga", "aga_cc", "ecs", "cd32"), "" if none */
const char *z2_media_version(void);
/* builds the memory image of the mounted version; 1 = done */
int z2_build_image(uint8_t *mem, size_t len, char *err, size_t ne);

/* files of the mounted media, by AmigaOS path ("z2d1:mng.load"): index or -1 */
int z2_file_find(const char *name);
uint32_t z2_file_size(int i);
uint32_t z2_file_read(int i, uint32_t pos, uint8_t *b, uint32_t n);

/* ECS: the decoded custom tracks of a disk (160 x $1800), NULL if not mounted */
const uint8_t *z2_media_tracks(int disk);
/* CD: the file of an audio track (from the cue), "" if unknown */
const char *z2_cd_track_file(int n);

#endif
