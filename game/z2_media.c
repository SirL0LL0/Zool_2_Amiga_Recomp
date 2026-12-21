/* z2_media.c - the user's original Zool 2 media inside the program.
 *
 * Every version is recognised from the file the user picks (CRC32 of the whole file):
 *   - AGA (A1200, 2 floppies, IPF): AmigaDOS disks "z2d1" and "z2d2".  The startup-sequence runs `z2`, an
 *     executable whose code and data hunks are packed with RNC ProPack (method 1); the game then loads
 *     its "mng.*" files with dos.library.  Two releases exist (the original and the "Commodore Combat"
 *     compilation): the data files are identical, `z2` is a slightly different build.
 *   - ECS (A500, 2 floppies, IPF): a custom bootblock and trackloader, the same track format as the
 *     Zool 1 floppies (sync $4489, $5555, $C00 words of odd/even MFM, sum, track number).
 *   - CD32 (bin/cue): ISO9660 data track with `zool2` (plain hunk executable, with symbols), the CDXL
 *     intro anims/z2ham.xl and the same data files in disk1/ and disk2/; music on audio tracks 2-10.
 *
 * This file reads the media (IPF, ADF filesystem, ISO9660), loads hunk executables (RNC included) and
 * builds the memory image each version's recompiled C was generated from (amiga_disco_base, used by the
 * runner; tools/z2_image.c for the build).  The fake dos.library (game/z2_os.c) reads files through
 * z2_file_*.
 *
 * IPF (CAPS/SPS): big-endian records CAPS/INFO/IMGE/DATA; each track is a list of blocks (32 bytes) of
 * sync/data/gap/raw elements: sync and raw are MFM cells already, data and gap are bytes to encode (the
 * clock bits stay zero: the decoders mask them). */
#include "amiga_disco.h"
#include "z2_media.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#endif

/* ------------------------------------------------------------ known media */

static const struct { uint32_t crc; int disk; const char *version; const char *what; } s_media[] = {
    { 0x14D753D4u, 1, "aga",    "Zool 2 AGA disk 1 (IPF, SPS 0415)" },
    { 0x3DA01E1Au, 2, "aga",    "Zool 2 AGA disk 2 (IPF, SPS 0415)" },
    { 0xC1101001u, 1, "aga_cc", "Zool 2 AGA disk 1 (IPF, Commodore Combat, SPS 2427)" },
    { 0x193355D6u, 2, "aga_cc", "Zool 2 AGA disk 2 (IPF, Commodore Combat, SPS 2427)" },
    { 0x6C006EA5u, 1, "ecs",    "Zool 2 ECS disk 1 (IPF, SPS 1111)" },
    { 0xFECE9BCCu, 2, "ecs",    "Zool 2 ECS disk 2 (IPF, SPS 1111)" },
    { 0x2AAB4031u, 1, "cd32",   "Zool 2 (Europe) CD32 cue" },
    { 0x418C2812u, 1, "cd32",   "Zool 2 (Europe) (Alt) CD32 cue" },
};
#define N_MEDIA ((int)(sizeof s_media / sizeof s_media[0]))

/* the executables, to recognise a version from its contents too */
#define CRC_Z2_AGA     0xCF9D3222u    /* z2 on disk 1 of the original AGA release */
#define CRC_Z2_AGA_CC  0xA4F49505u    /* z2 of the Commodore Combat release */
#define CRC_ZOOL2_CD32 0x9F0EED2Du    /* zool2 on the CD (both European dumps) */

uint32_t amiga_crc32(const uint8_t *p, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

int amiga_disco_tipo(uint32_t crc) {
    for (int i = 0; i < N_MEDIA; i++) if (s_media[i].crc == crc) return s_media[i].disk;
    return 0;
}
const char *amiga_disco_versione(uint32_t crc) {
    for (int i = 0; i < N_MEDIA; i++) if (s_media[i].crc == crc) return s_media[i].version;
    return NULL;
}
uint32_t amiga_disco_crc(int index) { return index >= 0 && index < N_MEDIA ? s_media[index].crc : 0; }

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }

static uint8_t *read_all(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long l = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *d = l > 0 ? malloc((size_t)l) : NULL;
    if (d && fread(d, 1, (size_t)l, f) != (size_t)l) { free(d); d = NULL; }
    fclose(f);
    if (d) *n = (size_t)l;
    return d;
}

static int ends_with(const char *p, const char *ext) {
    size_t n = strlen(p), e = strlen(ext);
    if (n < e) return 0;
    for (size_t i = 0; i < e; i++) if (tolower((unsigned char)p[n - e + i]) != ext[i]) return 0;
    return 1;
}

static void folder_of(const char *file, char *out, size_t n) {
    snprintf(out, n, "%s", file);
    char *b1 = strrchr(out, '/'), *b2 = strrchr(out, '\\');
    char *b = b1 > b2 ? b1 : b2;
    if (b) b[1] = 0; else out[0] = 0;
}

static int same_name(const char *a, const char *b) {
    for (; *a && *b; a++, b++) if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
    return !*a && !*b;
}

/* ------------------------------------------------------------ IPF -> MFM tracks */

typedef struct { uint8_t *b; size_t n, cap; } mfm_t;

static void mfm_put(mfm_t *m, uint8_t v) {
    if (m->n == m->cap) { m->cap = m->cap ? m->cap * 2 : 16384; m->b = realloc(m->b, m->cap); }
    m->b[m->n++] = v;
}
static void mfm_encode(mfm_t *m, uint8_t v) {         /* data bits only (odd cell positions) */
    uint16_t c = 0;
    for (int i = 0; i < 8; i++) if (v >> i & 1) c |= (uint16_t)(1u << (i * 2));
    mfm_put(m, (uint8_t)(c >> 8));
    mfm_put(m, (uint8_t)c);
}

static int ipf_blocks(const uint8_t *body, size_t n_body, uint32_t nblocks, mfm_t *m) {
    for (uint32_t b = 0; b < nblocks; b++) {
        if ((size_t)(b + 1) * 32 > n_body) return 0;
        const uint8_t *d = body + b * 32;
        uint32_t flag = be32(d + 20), p = be32(d + 28);
        for (;;) {
            if (p >= n_body) return 0;
            uint8_t head = body[p++];
            if (!head) break;
            int type = head & 0x1F, nb = head >> 5;
            uint32_t count = 0;
            for (int i = 0; i < nb; i++) count = count << 8 | body[p++];
            if (flag & 4) count = (count + 7) / 8;           /* length in bits */
            if (p + count > n_body) return 0;
            for (uint32_t i = 0; i < count; i++) {
                if (type == 1 || type == 4) mfm_put(m, body[p + i]);
                else if (type == 2 || type == 3) mfm_encode(m, body[p + i]);
                else return 0;
            }
            p += count;
        }
    }
    return 1;
}

#define IPF_TRACKS 168                    /* 84 cylinders x 2 sides */
typedef struct { mfm_t t[IPF_TRACKS]; } ipf_t;   /* index cylinder * 2 + side */

static void ipf_free(ipf_t *ipf) {
    for (int i = 0; i < IPF_TRACKS; i++) free(ipf->t[i].b);
    free(ipf);
}

static ipf_t *ipf_read(const uint8_t *d, size_t n, char *err, size_t ne) {
    if (n < 12 || memcmp(d, "CAPS", 4)) { snprintf(err, ne, "not an IPF file"); return NULL; }
    static int32_t cyl[2048], side[2048];
    static uint32_t nbl[2048];
    for (int i = 0; i < 2048; i++) cyl[i] = -1;
    ipf_t *ipf = calloc(1, sizeof *ipf);
    size_t p = 0;
    while (p + 12 <= n) {
        uint32_t len = be32(d + p + 4);
        if (!memcmp(d + p, "IMGE", 4) && p + 12 + 56 <= n) {
            uint32_t key = be32(d + p + 12 + 13 * 4);
            if (key < 2048) {
                cyl[key] = (int32_t)be32(d + p + 12);
                side[key] = (int32_t)be32(d + p + 16);
                nbl[key] = be32(d + p + 12 + 10 * 4);
            }
        } else if (!memcmp(d + p, "DATA", 4) && p + 28 <= n) {
            uint32_t size = be32(d + p + 12), crc = be32(d + p + 20), key = be32(d + p + 24);
            if (p + 28 + size > n || amiga_crc32(d + p + 28, size) != crc) {
                snprintf(err, ne, "damaged IPF data");
                ipf_free(ipf);
                return NULL;
            }
            if (key < 2048 && cyl[key] >= 0) {
                int t = cyl[key] * 2 + side[key];
                if (t >= 0 && t < IPF_TRACKS && !ipf->t[t].n) ipf_blocks(d + p + 28, size, nbl[key], &ipf->t[t]);
            }
            p += 28 + size;
            continue;
        }
        if (len < 12) break;
        p += len;
    }
    return ipf;
}

/* ------------------------------------------------------------ AmigaDOS sectors -> ADF */

#define ADF_SIZE 901120u
#define BLOCK    512u

static void odd_even(const uint8_t *b, size_t off, size_t n, uint8_t *out) {
    for (size_t i = 0; i < n; i++) out[i] = (uint8_t)(((b[off + i] & 0x55) << 1) | (b[off + n + i] & 0x55));
}
static uint32_t mfm_sum(const uint8_t *b, size_t off, size_t n) {
    uint32_t s = 0;
    for (size_t i = 0; i < n; i += 4) s ^= be32(b + off + i);
    return s & 0x55555555u;
}

/* the 11 sectors of one track into adf; returns how many were good */
static int dos_track(const mfm_t *m, int track, uint8_t *adf) {
    int good = 0;
    for (size_t i = 0; m->n >= 1088 && i + 4 + 1080 <= m->n; i += 2) {
        if (!(m->b[i] == 0x44 && m->b[i + 1] == 0x89 && m->b[i + 2] == 0x44 && m->b[i + 3] == 0x89)) continue;
        size_t q = i + 4;
        uint8_t info[4], h[4], dsum[4];
        odd_even(m->b, q, 4, info);
        odd_even(m->b, q + 40, 4, h);
        odd_even(m->b, q + 48, 4, dsum);
        if (info[0] != 0xFF || info[1] != track || info[2] >= 11) continue;
        if (mfm_sum(m->b, q, 40) != be32(h) || mfm_sum(m->b, q + 56, 1024) != be32(dsum)) continue;
        odd_even(m->b, q + 56, 512, adf + ((size_t)track * 11 + info[2]) * BLOCK);
        good++;
        i = q + 1080 - 2;
    }
    return good;
}

/* ------------------------------------------------------------ custom tracks (ECS) */

#define TRK_SIZE  0x1800u
#define N_TRK     160

static uint16_t mfm_word(const uint8_t *r, size_t o) {
    uint16_t a = (uint16_t)(r[o] << 8 | r[o + 1]) & 0x5555, b = (uint16_t)(r[o + 2] << 8 | r[o + 3]) & 0x5555;
    return (uint16_t)(a + 2 * b);
}

/* one track of the ECS trackloader (logical track t is on IPF side 1 - t%2); 1 = good */
static int custom_track(const mfm_t *m, int t, uint8_t *data) {
    const uint8_t *r = m->b;
    size_t n = m->n, i = 0;
    if (!n) return 0;
    while (i + 1 < n && !(r[i] == 0x44 && r[i + 1] == 0x89)) i += 2;
    if (i + 1 >= n) return 0;
    while (i + 1 < n && r[i] == 0x44 && r[i + 1] == 0x89) i += 2;
    while (i + 1 < n && !(r[i] == 0x55 && r[i + 1] == 0x55)) { i += 2; if (i > n - 4) return 0; }
    i += 2;
    if (i + 4 * (0xC00 + 2) > n) return 0;
    uint16_t s = 0;
    for (int k = 0; k < 0xC00; k++) {
        uint16_t v = mfm_word(r, i + 4 * (size_t)k);
        data[2 * k] = (uint8_t)(v >> 8);
        data[2 * k + 1] = (uint8_t)v;
        s = (uint16_t)(s + v);
    }
    size_t q = i + 4 * 0xC00;
    return mfm_word(r, q) == s && mfm_word(r, q + 4) == t;
}

/* ------------------------------------------------------------ mounted media */

typedef struct { char volume[16], path[108]; uint8_t *data; uint32_t size; uint32_t lba; } entry_t;

#define MAX_ENTRIES 1024
static entry_t s_entries[MAX_ENTRIES];
static int s_n_entries;
static char s_version[16];             /* version of the mounted media */
static uint8_t *s_adf[3];              /* floppies (AmigaDOS): ADF images */
static uint8_t *s_trk[3];              /* floppies (ECS): decoded custom tracks */
static FILE *s_cd_bin;                 /* CD: the data track */
static char s_cd_tracks[100][600];     /* CD: the file of each track (from the cue) */

const char *z2_media_version(void) { return s_version; }
const uint8_t *z2_media_tracks(int disk) { return disk >= 1 && disk <= 2 ? s_trk[disk] : NULL; }
const char *z2_cd_track_file(int n) { return n > 0 && n < 100 ? s_cd_tracks[n] : ""; }

static void unmount(void) {
    for (int i = 0; i < s_n_entries; i++) free(s_entries[i].data);
    s_n_entries = 0;
    for (int i = 0; i < 3; i++) { free(s_adf[i]); free(s_trk[i]); s_adf[i] = s_trk[i] = NULL; }
    if (s_cd_bin) { fclose(s_cd_bin); s_cd_bin = NULL; }
    memset(s_cd_tracks, 0, sizeof s_cd_tracks);
    s_version[0] = 0;
}

/* --- AmigaDOS (OFS) */
static uint32_t blk32(const uint8_t *adf, uint32_t b, uint32_t off) { return be32(adf + b * BLOCK + off); }

static uint8_t *ofs_file(const uint8_t *adf, uint32_t head, uint32_t *size) {
    uint32_t n = blk32(adf, head, BLOCK - 188);
    uint8_t *out = malloc(n + BLOCK), *w = out;
    uint32_t done = 0;
    for (uint32_t ext = head; ext && ext < 1760;) {
        uint32_t k = blk32(adf, ext, 8);
        for (uint32_t i = 0; i < k && i < 72; i++) {
            uint32_t b = blk32(adf, ext, BLOCK - 204 - i * 4);
            if (b >= 1760 || blk32(adf, b, 0) != 8) { free(out); return NULL; }
            uint32_t used = blk32(adf, b, 12);
            if (used > BLOCK - 24 || done + used > n + BLOCK) { free(out); return NULL; }
            memcpy(w + done, adf + b * BLOCK + 24, used);
            done += used;
        }
        ext = blk32(adf, ext, BLOCK - 8);
    }
    if (done < n) { free(out); return NULL; }
    *size = n;
    return out;
}

static void ofs_dir(const uint8_t *adf, uint32_t dir, const char *volume, const char *prefix, int depth) {
    if (depth > 8) return;
    for (int k = 0; k < 72; k++) {
        for (uint32_t b = blk32(adf, dir, 24 + (uint32_t)k * 4); b && b < 1760; b = blk32(adf, b, BLOCK - 16)) {
            const uint8_t *e = adf + b * BLOCK;
            char name[32];
            int nl = e[BLOCK - 80] < 30 ? e[BLOCK - 80] : 30;
            memcpy(name, e + BLOCK - 79, (size_t)nl);
            name[nl] = 0;
            int32_t sec = (int32_t)blk32(adf, b, BLOCK - 4);
            char path[108];
            snprintf(path, sizeof path, "%s%s", prefix, name);
            if (sec == 2) {
                char sub[108];
                snprintf(sub, sizeof sub, "%s/", path);
                ofs_dir(adf, b, volume, sub, depth + 1);
            } else if (sec == -3 && s_n_entries < MAX_ENTRIES) {
                entry_t *en = &s_entries[s_n_entries];
                en->data = ofs_file(adf, b, &en->size);
                if (!en->data) continue;
                snprintf(en->volume, sizeof en->volume, "%s", volume);
                snprintf(en->path, sizeof en->path, "%s", path);
                s_n_entries++;
            }
        }
    }
}

static int mount_adf(int disk, uint8_t *adf) {
    if (memcmp(adf, "DOS", 3) || blk32(adf, 880, 0) != 2) return 0;
    char volume[32];
    int nl = adf[880 * BLOCK + BLOCK - 80] < 30 ? adf[880 * BLOCK + BLOCK - 80] : 30;
    memcpy(volume, adf + 880 * BLOCK + BLOCK - 79, (size_t)nl);
    volume[nl] = 0;
    ofs_dir(adf, 880, volume, "", 0);
    s_adf[disk] = adf;
    return 1;
}

/* --- ISO9660 (MODE1/2352) */
#define RAW_SECTOR 2352u
#define SECTOR     2048u
static int cd_sector(uint32_t n, uint8_t *b) {
    if (!s_cd_bin || fseek(s_cd_bin, (long)(n * RAW_SECTOR + 16u), SEEK_SET)) return 0;
    return fread(b, 1, SECTOR, s_cd_bin) == SECTOR;
}
static uint8_t *cd_extent(uint32_t lba, uint32_t len) {
    uint8_t *d = malloc(len + SECTOR), b[SECTOR];
    if (!d) return NULL;
    for (uint32_t done = 0, n = lba; done < len; n++, done += SECTOR) {
        if (!cd_sector(n, b)) { free(d); return NULL; }
        memcpy(d + done, b, len - done < SECTOR ? len - done : SECTOR);
    }
    return d;
}
static void iso_dir(uint32_t lba, uint32_t len, const char *prefix, int depth) {
    uint8_t *d = depth < 8 ? cd_extent(lba, len) : NULL;
    if (!d) return;
    for (uint32_t i = 0; i < len;) {
        uint8_t l = d[i];
        if (!l) { i = (i / SECTOR + 1) * SECTOR; continue; }
        const uint8_t *r = d + i;
        char name[64];
        int nl = r[32] < 60 ? r[32] : 60;
        memcpy(name, r + 33, (size_t)nl);
        name[nl] = 0;
        char *sc = strchr(name, ';');
        if (sc) *sc = 0;
        if (!(nl == 1 && (name[0] == 0 || name[0] == 1))) {
            char path[108];
            snprintf(path, sizeof path, "%s%s", prefix, name);
            if (r[25] & 2) {
                char sub[108];
                snprintf(sub, sizeof sub, "%s/", path);
                iso_dir(le32(r + 2), le32(r + 10), sub, depth + 1);
            } else if (s_n_entries < MAX_ENTRIES) {
                entry_t *en = &s_entries[s_n_entries++];
                snprintf(en->volume, sizeof en->volume, "cd0");
                snprintf(en->path, sizeof en->path, "%s", path);
                en->lba = le32(r + 2);
                en->size = le32(r + 10);
                en->data = NULL;              /* read on demand */
            }
        }
        i += l;
    }
    free(d);
}

static int mount_cd(const char *file) {
    char folder[512], bin[1024] = "", line[600], current[600] = "";
    folder_of(file, folder, sizeof folder);
    if (ends_with(file, ".cue")) {
        FILE *c = fopen(file, "r");
        if (!c) return 0;
        while (fgets(line, sizeof line, c)) {
            char *q = strstr(line, "FILE \"");
            if (q) {
                q += 6;
                char *e = strchr(q, '"');
                if (!e) continue;
                *e = 0;
                snprintf(current, sizeof current, "%s%s", folder, q);
                if (!bin[0]) snprintf(bin, sizeof bin, "%s", current);
                continue;
            }
            q = strstr(line, "TRACK ");
            if (q) {
                int t = atoi(q + 6);
                if (t > 0 && t < 100) snprintf(s_cd_tracks[t], sizeof s_cd_tracks[t], "%s", current);
            }
        }
        fclose(c);
    } else {
        snprintf(bin, sizeof bin, "%s", file);
    }
    if (!bin[0] || !(s_cd_bin = fopen(bin, "rb"))) return 0;
    uint8_t pvd[SECTOR];
    if (!cd_sector(16, pvd) || memcmp(pvd + 1, "CD001", 5)) return 0;
    iso_dir(le32(pvd + 156 + 2), le32(pvd + 156 + 10), "", 0);
    return s_n_entries > 0;
}

/* --- files */

/* an AmigaOS path ("z2d1:mng.load", "cd0:disk1/bir", "zool2", "disk1/bir"): entry index or -1.
 * On the CD the game's assigns are applied (z2d1: = cd0:disk1, z2d2: = cd0:disk2). */
int z2_file_find(const char *name) {
    char vol[32] = "", rest[128];
    const char *colon = strchr(name, ':');
    if (colon) {
        size_t l = (size_t)(colon - name) < sizeof vol - 1 ? (size_t)(colon - name) : sizeof vol - 1;
        memcpy(vol, name, l);
        vol[l] = 0;
        name = colon + 1;
    }
    while (*name == '/') name++;
    snprintf(rest, sizeof rest, "%s", name);
    if (s_cd_bin) {
        if (same_name(vol, "z2d1") || same_name(vol, "z2d2")) {
            snprintf(rest, sizeof rest, "disk%c/%s", vol[3], name);
            /* the floppy names "mng.xxx"/"sam.xxx" are plain "xxx" on the CD */
            const char *dot = strchr(name, '.');
            if (dot && (!strncmp(name, "mng.", 4) || !strncmp(name, "sam.", 4)))
                snprintf(rest, sizeof rest, "disk%c/%s", vol[3], dot + 1);
            else if (!strcmp(name, "zoo.mod"))
                snprintf(rest, sizeof rest, "disk%c/mod", vol[3]);
        }
        vol[0] = 0;
    }
    for (int i = 0; i < s_n_entries; i++)
        if ((!vol[0] || same_name(vol, s_entries[i].volume)) && same_name(rest, s_entries[i].path)) return i;
    return -1;
}
uint32_t z2_file_size(int i) { return i >= 0 && i < s_n_entries ? s_entries[i].size : 0; }

uint32_t z2_file_read(int i, uint32_t pos, uint8_t *b, uint32_t n) {
    if (i < 0 || i >= s_n_entries || pos >= s_entries[i].size) return 0;
    entry_t *e = &s_entries[i];
    if (n > e->size - pos) n = e->size - pos;
    if (e->data) { memcpy(b, e->data + pos, n); return n; }
    uint8_t s[SECTOR];
    uint32_t done = 0;
    while (done < n) {
        uint32_t p = pos + done, o = p % SECTOR;
        if (!cd_sector(e->lba + p / SECTOR, s)) break;
        uint32_t k = SECTOR - o < n - done ? SECTOR - o : n - done;
        memcpy(b + done, s + o, k);
        done += k;
    }
    return done;
}

/* a whole file in a new buffer (NULL if missing) */
static uint8_t *file_load(const char *name, uint32_t *size) {
    int i = z2_file_find(name);
    if (i < 0) return NULL;
    *size = z2_file_size(i);
    uint8_t *d = malloc(*size + 4);
    if (d && z2_file_read(i, 0, d, *size) != *size) { free(d); d = NULL; }
    return d;
}

/* ------------------------------------------------------------ mounting */

/* the files of one media set in a folder: paths[0] = disk 1, [1] = disk 2 (wanted version, or the version
 * of the first one found when NULL) */
static int find_media(const char *folder, const char *version, char paths[AMIGA_DISCHI][512]) {
    int found = 0;
#ifdef _WIN32
    static const char *const patterns[] = { "*.ipf", "*.adf", "*.cue" };
    for (int k = 0; k < 3; k++) {
        char pattern[600];
        snprintf(pattern, sizeof pattern, "%s%s", folder, patterns[k]);
        WIN32_FIND_DATAA fd;
        HANDLE h = FindFirstFileA(pattern, &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            char p[600];
            snprintf(p, sizeof p, "%s%s", folder, fd.cFileName);
            const char *v = amiga_disco_versione_file(p);
            if (!v) continue;
            if (!version)
                for (int j = 0; j < 2 && !version; j++)
                    if (paths[j][0]) version = amiga_disco_versione_file(paths[j]);
            if (version && strcmp(v, version)) continue;
            size_t n;
            uint8_t *d = read_all(p, &n);
            int t = d ? amiga_disco_tipo(amiga_crc32(d, n)) : 0;
            free(d);
            if (!t && !strcmp(v, "cd32")) t = 1;
            if (t >= 1 && t <= 2 && !paths[t - 1][0]) { snprintf(paths[t - 1], 512, "%s", p); found++; }
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
#else
    (void)folder; (void)version; (void)paths;
#endif
    return found;
}

int amiga_disco_cerca(const char *folder, char paths[AMIGA_DISCHI][512]) { return find_media(folder, NULL, paths); }
int amiga_disco_cerca_versione(const char *folder, const char *version, char paths[AMIGA_DISCHI][512]) {
    return find_media(folder, version, paths);
}

/* a CD whose cue differs (other line endings, renamed files): recognised from zool2 */
static int cd_recognise(const char *file) {
    unmount();
    int ok = 0;
    if (mount_cd(file)) {
        uint32_t n;
        uint8_t *d = file_load("zool2", &n);
        ok = d && amiga_crc32(d, n) == CRC_ZOOL2_CD32;
        free(d);
    }
    unmount();
    return ok;
}

const char *amiga_disco_versione_file(const char *p) {
    size_t n;
    uint8_t *d = read_all(p, &n);
    if (!d) return NULL;
    const char *v = amiga_disco_versione(amiga_crc32(d, n));
    free(d);
    if (!v && ends_with(p, ".cue") && cd_recognise(p)) v = "cd32";
    return v;
}

static int mount_floppy(int disk, const char *path, const char *version, char *err, size_t ne) {
    size_t n;
    uint8_t *d = read_all(path, &n);
    if (!d) { snprintf(err, ne, "Cannot read %s.", path); return 0; }
    ipf_t *ipf = ipf_read(d, n, err, ne);
    free(d);
    if (!ipf) return 0;
    int ok = 1;
    if (!strcmp(version, "ecs")) {
        /* custom tracks; cylinder 0 of disk 1 is AmigaDOS (bootblock) and stays empty here */
        s_trk[disk] = calloc(1, N_TRK * TRK_SIZE);
        for (int t = disk == 1 ? 2 : 0; t < N_TRK && ok; t++)
            if (!custom_track(&ipf->t[(t / 2) * 2 + 1 - t % 2], t, s_trk[disk] + (size_t)t * TRK_SIZE)) {
                snprintf(err, ne, "%s: track %d unreadable.", path, t);
                ok = 0;
            }
    } else {
        uint8_t *adf = calloc(1, ADF_SIZE);
        for (int t = 0; t < 160 && ok; t++)
            if (dos_track(&ipf->t[t], t, adf) != 11) {
                snprintf(err, ne, "%s: track %d unreadable.", path, t);
                ok = 0;
            }
        if (ok && !mount_adf(disk, adf)) { snprintf(err, ne, "%s: not an AmigaDOS disk.", path); ok = 0; }
        if (!ok) free(adf);
    }
    ipf_free(ipf);
    return ok;
}

/* mounts the media set of `file` (its sibling disk is searched in the same folder) */
int z2_media_open(const char *file, char *err, size_t ne) {
    unmount();
    const char *version = amiga_disco_versione_file(file);
    if (!version) { snprintf(err, ne, "%s is not a known Zool 2 disk or CD.", file); return 0; }
    if (!strcmp(version, "cd32")) {
        if (!mount_cd(file)) { snprintf(err, ne, "Cannot read the CD of %s.", file); unmount(); return 0; }
        snprintf(s_version, sizeof s_version, "%s", version);
        return 1;
    }
    char folder[512], paths[AMIGA_DISCHI][512];
    memset(paths, 0, sizeof paths);
    size_t n;
    uint8_t *d = read_all(file, &n);
    int disk = d ? amiga_disco_tipo(amiga_crc32(d, n)) : 0;
    free(d);
    if (disk < 1 || disk > 2) { snprintf(err, ne, "%s: unknown disk.", file); return 0; }
    snprintf(paths[disk - 1], 512, "%s", file);
    folder_of(file, folder, sizeof folder);
    find_media(folder, version, paths);
    for (int k = 0; k < 2; k++)
        if (!paths[k][0]) { snprintf(err, ne, "Disk %d of the %s version is missing next to %s.", k + 1, version, file); return 0; }
    for (int k = 0; k < 2; k++)
        if (!mount_floppy(k + 1, paths[k], version, err, ne)) { unmount(); return 0; }
    snprintf(s_version, sizeof s_version, "%s", version);
    return 1;
}

/* ------------------------------------------------------------ RNC ProPack, method 1 */

typedef struct { const uint8_t *src; size_t n, p; uint32_t buf; int cnt; } rnc_t;
typedef struct { uint32_t code; int len, value; } huf_t;

static uint32_t rnc_lw(const rnc_t *r, size_t o) {
    uint8_t b[4] = { 0, 0, 0, 0 };
    for (int i = 0; i < 4; i++) if (o + (size_t)i < r->n) b[i] = r->src[o + (size_t)i];
    return le32(b);
}
static void rnc_adv(rnc_t *r, int n) {
    r->buf >>= n;
    r->cnt -= n;
    if (r->cnt < 16) {
        r->p += 2;
        r->buf |= rnc_lw(r, r->p) << r->cnt;
        r->cnt += 16;
    }
}
static uint32_t rnc_bits(rnc_t *r, uint32_t mask, int n) { uint32_t v = r->buf & mask; rnc_adv(r, n); return v; }
static void rnc_fix(rnc_t *r) {
    r->cnt -= 16;
    r->buf &= (1u << r->cnt) - 1u;
    r->buf |= rnc_lw(r, r->p) << r->cnt;
    r->cnt += 16;
}
static int rnc_table(rnc_t *r, huf_t *t) {
    int num = (int)rnc_bits(r, 0x1F, 5), k = 0, len[32], maxlen = 1;
    for (int i = 0; i < num; i++) { len[i] = (int)rnc_bits(r, 0xF, 4); if (len[i] > maxlen) maxlen = len[i]; }
    uint32_t code = 0;
    for (int l = 1; l <= maxlen && num; l++) {
        for (int j = 0; j < num; j++)
            if (len[j] == l) {
                uint32_t m = 0;
                for (int b = 0; b < l; b++) m = m << 1 | (code >> b & 1);
                t[k].code = m; t[k].len = l; t[k].value = j;
                code++; k++;
            }
        code <<= 1;
    }
    return k;
}
static long rnc_huf(rnc_t *r, const huf_t *t, int n) {
    for (int i = 0; i < n; i++)
        if ((r->buf & ((1u << t[i].len) - 1u)) == t[i].code) {
            rnc_adv(r, t[i].len);
            long v = t[i].value;
            if (v >= 2) {
                uint32_t b = 1u << (v - 1);
                v = (long)(b | rnc_bits(r, b - 1u, t[i].value - 1));
            }
            return v;
        }
    return -1;
}
/* unpacks "RNC\1..." (src, n bytes) into out (*out_n = unpacked size); 1 = done */
static int rnc_unpack(const uint8_t *src, size_t n, uint8_t **out, uint32_t *out_n) {
    if (n < 18 || memcmp(src, "RNC\1", 4)) return 0;
    uint32_t size = be32(src + 4);
    uint8_t *o = malloc(size + 1);
    rnc_t r = { src, n, 18, 0, 16 };
    r.buf = rnc_lw(&r, 18);
    rnc_adv(&r, 2);
    uint32_t w = 0;
    huf_t raw[32], dist[32], len[32];
    while (w < size) {
        int nr = rnc_table(&r, raw), nd = rnc_table(&r, dist), nl = rnc_table(&r, len);
        long count = (long)rnc_bits(&r, 0xFFFF, 16);
        for (;;) {
            long l = rnc_huf(&r, raw, nr);
            if (l < 0 || w + (uint32_t)l > size || (l && r.p + (size_t)l > n)) { free(o); return 0; }
            if (l) { memcpy(o + w, src + r.p, (size_t)l); w += (uint32_t)l; r.p += (size_t)l; rnc_fix(&r); }
            if (--count <= 0) break;
            long pos = rnc_huf(&r, dist, nd) + 1, k = rnc_huf(&r, len, nl) + 2;
            if (pos < 1 || k < 2 || (uint32_t)pos > w || w + (uint32_t)k > size) { free(o); return 0; }
            for (; k > 0; k--, w++) o[w] = o[w - (uint32_t)pos];
        }
    }
    *out = o;
    *out_n = size;
    return 1;
}

/* ------------------------------------------------------------ hunk executables */

#define MAX_HUNKS 8
typedef struct {
    int n;
    struct { uint32_t type, size; uint8_t *data; uint32_t len; } h[MAX_HUNKS];
    /* relocations: (hunk, offset, target hunk) */
    uint32_t (*rel)[3];
    size_t n_rel, cap_rel;
} hunks_t;

static void add_rel(hunks_t *x, uint32_t hunk, uint32_t off, uint32_t target) {
    if (x->n_rel == x->cap_rel) { x->cap_rel = x->cap_rel ? x->cap_rel * 2 : 4096; x->rel = realloc(x->rel, x->cap_rel * sizeof *x->rel); }
    x->rel[x->n_rel][0] = hunk; x->rel[x->n_rel][1] = off; x->rel[x->n_rel][2] = target;
    x->n_rel++;
}
static void hunks_free(hunks_t *x) {
    for (int i = 0; i < x->n; i++) free(x->h[i].data);
    free(x->rel);
}

/* reads a RELOC32 block at d+o (bounded by n), relative target numbers shifted by `shift` */
static size_t read_reloc32(hunks_t *x, uint32_t hunk, const uint8_t *d, size_t o, size_t n, int shift) {
    for (;;) {
        if (o + 4 > n) return 0;
        uint32_t c = be32(d + o); o += 4;
        if (!c) return o;
        if (o + 4 + 4 * (size_t)c > n) return 0;
        uint32_t target = be32(d + o) + (uint32_t)shift; o += 4;
        for (uint32_t k = 0; k < c; k++, o += 4) add_rel(x, hunk, be32(d + o), target);
    }
}

/* parses a hunk executable; RNC-packed hunks (the AGA z2: "<size> <packed size> RNC..." with the code and
 * then a RELOC32 block whose hunk numbers skip the decruncher hunk 0) are unpacked, and the decruncher
 * hunk is dropped.  1 = done */
static int hunks_parse(const uint8_t *d, size_t n, hunks_t *x) {
    memset(x, 0, sizeof *x);
    if (n < 24 || be32(d) != 0x3F3) return 0;
    size_t o = 4;
    while (o + 4 <= n && be32(d + o)) o += 4 + 4 * (size_t)be32(d + o);
    o += 4;
    uint32_t first = be32(d + o + 4), last = be32(d + o + 8);
    o += 12;
    if (last < first || last - first + 1 > MAX_HUNKS) return 0;
    x->n = (int)(last - first + 1);
    for (int i = 0; i < x->n; i++) x->h[i].size = (be32(d + o + 4 * (size_t)i) & 0x3FFFFFFFu) * 4u;
    o += 4 * (size_t)x->n;
    int cur = -1;
    while (o + 4 <= n) {
        uint32_t t = be32(d + o) & 0x3FFFFFFFu;
        o += 4;
        if (t == 0x3E9 || t == 0x3EA || t == 0x3EB) {
            if (++cur >= x->n || o + 4 > n) return 0;
            uint32_t l = be32(d + o) * 4u;
            o += 4;
            x->h[cur].type = t;
            if (t != 0x3EB) {
                if (o + l > n) return 0;
                x->h[cur].data = malloc(l + 4);
                memcpy(x->h[cur].data, d + o, l);
                x->h[cur].len = l;
                o += l;
            }
        } else if (t == 0x3EC) {
            if (cur < 0 || !(o = read_reloc32(x, (uint32_t)cur, d, o, n, 0))) return 0;
        } else if (t == 0x3F0) {
            while (o + 4 <= n && be32(d + o)) o += 4 + 4 * (size_t)be32(d + o) + 4;
            o += 4;
        } else if (t == 0x3F1) {
            o += 4 + 4 * (size_t)be32(d + o);
        } else if (t != 0x3F2) {
            return 0;
        }
    }
    /* RNC-packed hunks */
    int packed = 0;
    for (int i = 0; i < x->n; i++) {
        uint8_t *p = x->h[i].data;
        if (!p || x->h[i].len < 30 || memcmp(p + 8, "RNC\1", 4)) continue;
        uint32_t real = be32(p), un;
        uint8_t *u;
        if (!rnc_unpack(p + 8, x->h[i].len - 8, &u, &un) || real > un) return 0;
        if (real + 4 <= un && be32(u + real) == 0x3EC && !read_reloc32(x, (uint32_t)i, u, real + 4, un, 1)) { free(u); return 0; }
        free(p);
        x->h[i].data = u;
        x->h[i].len = real;
        packed = 1;
    }
    if (packed) {                                   /* drop the decruncher (hunk 0) */
        free(x->h[0].data);
        memmove(&x->h[0], &x->h[1], sizeof x->h[0] * (size_t)(x->n - 1));
        x->n--;
        size_t k = 0;
        for (size_t i = 0; i < x->n_rel; i++) {
            if (x->rel[i][0] == 0) continue;        /* the decruncher's own relocations */
            x->rel[k][0] = x->rel[i][0] - 1; x->rel[k][1] = x->rel[i][1]; x->rel[k][2] = x->rel[i][2] - 1;
            k++;
        }
        x->n_rel = k;
    }
    return 1;
}

/* loads the hunks at the given addresses and relocates; 1 = done */
static int hunks_place(const hunks_t *x, const uint32_t *addr, uint8_t *mem, size_t len) {
    for (int i = 0; i < x->n; i++) {
        if (addr[i] + x->h[i].size > len || x->h[i].len > x->h[i].size) return 0;
        if (x->h[i].data) memcpy(mem + addr[i], x->h[i].data, x->h[i].len);
    }
    for (size_t i = 0; i < x->n_rel; i++) {
        uint32_t h = x->rel[i][0], off = x->rel[i][1], t = x->rel[i][2];
        if ((int)h >= x->n || (int)t >= x->n || off + 4 > x->h[h].size) return 0;
        uint8_t *p = mem + addr[h] + off;
        put32(p, be32(p) + addr[t]);
    }
    return 1;
}

/* ------------------------------------------------------------ memory images */

/* Layout (2 MB of chip memory): the fake OS below $10000 (game/z2_os.c), the stack under $10000, the
 * hunks from $10000, each on a 4 KB boundary; AllocMem above them.  Vectors: SSP at 0, PC at 4 (the
 * runner then puts the fake ExecBase at 4). */
static int build_from_exe(const char *exe, uint32_t want_crc, uint8_t *mem, size_t len, char *err, size_t ne) {
    uint32_t n;
    uint8_t *d = file_load(exe, &n);
    if (!d) { snprintf(err, ne, "%s is missing on the disk.", exe); return 0; }
    if (want_crc && amiga_crc32(d, n) != want_crc) { free(d); snprintf(err, ne, "%s is not the expected one.", exe); return 0; }
    hunks_t x;
    int ok = hunks_parse(d, n, &x);
    free(d);
    if (!ok) { hunks_free(&x); snprintf(err, ne, "%s: unexpected hunk structure.", exe); return 0; }
    uint32_t addr[MAX_HUNKS], a = Z2_PROGRAM;
    for (int i = 0; i < x.n; i++) { addr[i] = a; a = (a + x.h[i].size + 0xFFFu) & ~0xFFFu; }
    memset(mem, 0, len);
    ok = a <= len && hunks_place(&x, addr, mem, len);
    hunks_free(&x);
    if (!ok) { snprintf(err, ne, "%s does not fit in memory.", exe); return 0; }
    put32(mem, Z2_STACK);
    put32(mem + 4, Z2_PROGRAM);
    return 1;
}

/* checks `n` bytes at `a`, then writes `w` (w_n bytes) there: 1 = done */
static int patch(uint8_t *mem, uint32_t a, const uint8_t *want, size_t n, const uint8_t *w, size_t w_n) {
    if (memcmp(mem + a, want, n)) return 0;
    memcpy(mem + a, w, w_n);
    return 1;
}

/* AGA: the manual protection (PROT_SCR, called once from the start-up at $10B6A) jumps straight to its success path
 * (the game's copper list, the screen set-up at $21FC8, copper DMA on), as the CD32 version does without asking.
 * Original release: PROT_SCR $26B8A, success $26DFC; Commodore Combat release: $26BF0, $26E62. */
static int aga_patches(uint8_t *mem, uint32_t prot_scr, uint32_t success, char *err, size_t ne) {
    static const uint8_t prot[] = { 0x33, 0xFC, 0x00, 0x01, 0x00, 0x03, 0x11, 0xEE };
    static const uint8_t ok[] = { 0x23, 0xFC, 0x00, 0x05, 0xF0, 0x3A, 0x00, 0x01, 0xF4, 0x78 };
    const uint8_t jmp[] = { 0x4E, 0xF9, (uint8_t)(success >> 24), (uint8_t)(success >> 16), (uint8_t)(success >> 8),
                            (uint8_t)success };
    if (memcmp(mem + success, ok, sizeof ok) || !patch(mem, prot_scr, prot, sizeof prot, jmp, sizeof jmp)) {
        snprintf(err, ne, "AGA: the protection is not the expected one.");
        return 0;
    }
    return 1;
}

/* ECS: the loader's decompressor ($7011A of the loader that the bootblock reads to $70000 from sectors $77C-$77F).
 * A byte-oriented scheme: control byte c, then
 *   %00nnnnnn  n literal bytes (n = 0: end)
 *   %0100nnnn  n+3 bytes continuing the byte difference of the last two bytes
 *   %0101nnnn  n+2 words continuing the word difference of the last two words
 *   %0110nnnn  n+3 copies of the last byte          %0111nnnn  n+2 copies of the last word
 *   %10oooooo  3 bytes from o+3 back                %110lllpp p  l+4 bytes from (pp<<8|p)+3 back
 *   %111ooooo o l  l+5 bytes from (ooooo<<8|o)+3 back
 * Returns the end of the output, 0 if the data run out. */
static uint32_t ecs_unpack(uint8_t *mem, uint32_t src, uint32_t dst, uint32_t len) {
    uint32_t s = src, d = dst;
#define NEED(k) do { if (s + (k) > len || d + 64 + 0x2000 > len) return 0; } while (0)
    for (;;) {
        NEED(3);
        uint8_t c = mem[s++];
        if (!(c & 0x80)) {
            if (!(c & 0x40)) {
                uint32_t n = c & 0x3F;
                if (!n) return d;
                NEED(n);
                memmove(mem + d, mem + s, n); s += n; d += n;
            } else if (!(c & 0x20)) {
                if (!(c & 0x10)) {
                    uint8_t step = (uint8_t)(mem[d - 1] - mem[d - 2]), v = (uint8_t)(mem[d - 1] + step);
                    for (int k = (c & 0xF) + 3; k > 0; k--) { mem[d++] = v; v = (uint8_t)(v + step); }
                } else {
                    uint16_t a = (uint16_t)(mem[d - 4] << 8 | mem[d - 3]), b = (uint16_t)(mem[d - 2] << 8 | mem[d - 1]);
                    uint16_t step = (uint16_t)(b - a), v = (uint16_t)(b + step);
                    for (int k = (c & 0xF) + 2; k > 0; k--) { mem[d++] = (uint8_t)(v >> 8); mem[d++] = (uint8_t)v; v = (uint16_t)(v + step); }
                }
            } else if (!(c & 0x10)) {
                uint8_t v = mem[d - 1];
                for (int k = (c & 0xF) + 3; k > 0; k--) mem[d++] = v;
            } else {
                uint8_t h = mem[d - 2], l = mem[d - 1];
                for (int k = (c & 0xF) + 2; k > 0; k--) { mem[d++] = h; mem[d++] = l; }
            }
        } else {
            uint32_t off, n;
            if (!(c & 0x40)) { off = (c & 0x3Fu) + 3; n = 3; }
            else if (c & 0x20) { off = ((c & 0x1Fu) << 8 | mem[s]) + 3; n = mem[s + 1] + 5u; s += 2; }
            else { off = ((c & 3u) << 8 | mem[s]) + 3; n = ((c & 0x1Cu) >> 2) + 4; s += 1; }
            if (off > d) return 0;
            for (; n > 0; n--, d++) mem[d] = mem[d - off];
        }
    }
#undef NEED
}

/* the game's UNMANGLE (ECS $96EA6) is the same scheme: a packed block (n bytes) into out; returns the unpacked
 * length, 0 on error */
size_t z2_unmangle(const uint8_t *src, size_t n, uint8_t *out, size_t out_max) {
    size_t total = n + out_max + 0x2100;
    uint8_t *m = calloc(1, total);
    if (!m) return 0;
    memcpy(m, src, n);
    uint32_t start = (uint32_t)((n + 0x2000 + 1) & ~1u);
    uint32_t end = ecs_unpack(m, 0, start, (uint32_t)total);
    size_t got = end > start ? end - start : 0;
    if (got > out_max) got = 0;
    if (got) memcpy(out, m + start, got);
    free(m);
    return got;
}

/* ECS: what the bootblock and the loader do on a machine with 1 MB of chip memory (the only configuration besides
 * 512 KB + 512 KB slow memory that the loader accepts): sectors $677-$728 of disk 1 (12 sectors of 512 bytes per
 * track) are read to $1000 and unpacked to $80002, then `jmp $80002` with the stack at $6FFFC.  1 MB image. */
#define ECS_MEMORY 0x100000u
static int build_ecs(uint8_t *mem, size_t len, char *err, size_t ne) {
    const uint8_t *trk = s_trk[1];
    if (!trk || len < ECS_MEMORY) { snprintf(err, ne, "ECS: disk 1 is not mounted."); return 0; }
    memset(mem, 0, len);
    for (uint32_t sct = 0x677; sct <= 0x728; sct++)
        memcpy(mem + 0x1000 + (sct - 0x677) * 512u, trk + (sct / 12) * TRK_SIZE + (sct % 12) * 512u, 512);
    uint32_t end = ecs_unpack(mem, 0x1000, 0x80002, ECS_MEMORY);
    if (!end) { snprintf(err, ne, "ECS: the game does not unpack."); return 0; }
    memset(mem, 0, 0x80000);                        /* the packed data and the loader's work areas */
    /* the manual protection (PROT_SCR $95D7A, called once from $80080) jumps to its success path: the screen
     * set-up at $9102C, then rts (as in the AGA versions) */
    static const uint8_t prot[] = { 0x33, 0xFC, 0x00, 0x01, 0x00, 0x09, 0x87, 0x2A };
    static const uint8_t ok[] = { 0x4E, 0xB9, 0x00, 0x09, 0x10, 0x2C, 0x4E, 0x75 };
    static const uint8_t jmp[] = { 0x4E, 0xF9, 0x00, 0x09, 0x5F, 0xE4 };
    if (memcmp(mem + 0x95FE4, ok, sizeof ok) || !patch(mem, 0x95D7A, prot, sizeof prot, jmp, sizeof jmp)) {
        snprintf(err, ne, "ECS: the protection is not the expected one.");
        return 0;
    }
    put32(mem, 0x6FFFC);
    put32(mem + 4, 0x80002);
    return 1;
}

/* MUSIC AND FX on the floppies (game/z2_sound.c): the options' SOUNDS value wraps at 3 instead of 2
 * (`cmpi.b #2,SOUNDS` after `addq.b #1,SOUNDS`), so 2 is a fourth value */
static int sound_patch(uint8_t *mem, uint32_t cmpi, uint32_t var, char *err, size_t ne) {
    const uint8_t want[] = { 0x0C, 0x39, 0x00, 0x02, (uint8_t)(var >> 24), (uint8_t)(var >> 16), (uint8_t)(var >> 8), (uint8_t)var };
    const uint8_t w[] = { 0x0C, 0x39, 0x00, 0x03 };
    if (!patch(mem, cmpi, want, sizeof want, w, sizeof w)) {
        snprintf(err, ne, "The options' sound setting is not the expected one ($%X).", cmpi);
        return 0;
    }
    return 1;
}

/* the image of the mounted media's version into mem (len bytes): 1 = done */
int z2_build_image(uint8_t *mem, size_t len, char *err, size_t ne) {
    if (!strcmp(s_version, "aga"))
        return build_from_exe("z2d1:z2", CRC_Z2_AGA, mem, len, err, ne) && aga_patches(mem, 0x26B8A, 0x26DFC, err, ne) &&
               sound_patch(mem, 0x26610, 0x311FE, err, ne);
    if (!strcmp(s_version, "aga_cc"))
        return build_from_exe("z2d1:z2", CRC_Z2_AGA_CC, mem, len, err, ne) && aga_patches(mem, 0x26BF0, 0x26E62, err, ne) &&
               sound_patch(mem, 0x26676, 0x311FE, err, ne);
    if (!strcmp(s_version, "cd32")) return build_from_exe("zool2", CRC_ZOOL2_CD32, mem, len, err, ne);
    if (!strcmp(s_version, "ecs")) return build_ecs(mem, len, err, ne) && sound_patch(mem, 0x9581A, 0x9873A, err, ne);
    snprintf(err, ne, "The %s version is not supported yet.", s_version[0] ? s_version : "unknown");
    return 0;
}

int amiga_disco_base(const char *file, uint8_t *base, size_t len, uint32_t want_crc, char *err, size_t ne) {
    if (!z2_media_open(file, err, ne) || !z2_build_image(base, len, err, ne)) return 0;
    uint32_t crc = amiga_crc32(base, len);
    if (want_crc && crc != want_crc) {
        snprintf(err, ne, "The memory image built from %s (CRC %08X) is not the one this program was made from (%08X).",
                 file, crc, want_crc);
        return 0;
    }
    return 1;
}
