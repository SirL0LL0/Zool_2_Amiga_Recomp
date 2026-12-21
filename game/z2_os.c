/* z2_os.c - a fake AmigaOS for the Zool 2 executables (AGA `z2`, CD32 `zool2`).
 *
 * Both are AmigaDOS programs: they open their libraries, take over the machine and then drive the hardware directly;
 * files are loaded with dos.library (game/z2_media.c serves both floppies at once, so no disk swaps), and on the CD32
 * the music is played from the audio tracks with cd.device.
 *
 * The libraries have bases in low memory (under the program) with an empty jump table: `jsr -LVO(A6)` lands on an
 * address without translated code, the runner calls dispatch_override (game/z2_spec.c) and z2_os_call does the
 * function here.  The caller pops the return address itself.  The level 3 vector points to a fake handler (OS_INT3)
 * that calls the interrupt servers added with AddIntServer/AddVBlankInt and returns with RTE.  Unknown calls are
 * written to stderr (Z2_LOG_OS=1 logs every call).
 *
 * Inherited from the Zool 1 CD32 port (game/zool_cd32.c there). */
#include "amiga_files.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "genesis_runtime.h"
#include "amiga_hw.h"
#include "amiga_stato.h"
#include "amiga_codice.h"
#include "amiga_ingressi.h"
#include "z2_media.h"

/* library bases (the jump table is the memory below them, up to OS_TABLE bytes) */
#define OS_EXEC      0x2000u
#define OS_DOS       0x2800u
#define OS_GFX       0x3000u
#define OS_LOWLEVEL  0x3800u
#define OS_NV        0x4000u
#define OS_INTUITION 0x4800u
#define OS_FREEANIM  0x5000u
#define OS_INPUT     0x5800u      /* input.device (io_Device) */
#define OS_CD        0x6000u      /* cd.device */
#define OS_TABLE     0x700u
#define OS_TASK      0x6400u      /* the program's Process */
#define OS_INT3      0x6800u      /* level 3 interrupt handler */
#define OS_COPPER    0x6900u      /* an empty copper list (GfxBase->copinit) */
#define OS_LOWPORT   0x6A00u      /* misc structures handed out by the fake OS */
#define OS_HEAP      0x1A2000u    /* AllocMem: above every hunk of every version */
#define OS_HEAP_END  0x1FF000u

void amiga_glue_salta_al_quadro(void);
static int s_log = -1;
static uint32_t s_heap = OS_HEAP;
static struct { uint32_t code, data; } s_vblank[8];
static int s_n_vblank;
#define MAX_FILES 16
static struct { int entry; uint32_t pos; } s_files[MAX_FILES];   /* dos handles: index + 1 */

int z2_cd32(void) { return g_amiga_codice && !strcmp(g_amiga_codice->nome, "cd32"); }

static void trace(const char *lib, uint32_t lvo, const char *what) {
    if (s_log < 0) s_log = getenv("Z2_LOG_OS") != NULL;
    if (s_log || !what)
        fprintf(stderr, "[os] %s -$%X %s  D0=%08X D1=%08X D2=%08X A0=%06X A1=%06X ret $%06X\n", lib, lvo,
                what ? what : "UNKNOWN", g_cpu.D[0], g_cpu.D[1], g_cpu.D[2], g_cpu.A[0] & 0xFFFFFFu,
                g_cpu.A[1] & 0xFFFFFFu, (uint32_t)m68k_read32(g_cpu.A[7]) & 0xFFFFFFu);
}

static void read_string(uint32_t a, char *b, size_t n) {
    size_t i = 0;
    for (; i + 1 < n; i++) { b[i] = (char)m68k_read8(a + (uint32_t)i); if (!b[i]) break; }
    b[i] = 0;
}

/* callers always want D0 and the flags of tst.l D0 */
static void result(uint32_t v) {
    g_cpu.D[0] = v;
    g_cpu.SR &= ~0x0Fu;
    if (!v) g_cpu.SR |= 4u;
    if (v >> 31) g_cpu.SR |= 8u;
}

static uint32_t alloc(uint32_t n, int clear) {
    n = (n + 7u) & ~7u;
    if (s_heap + n > OS_HEAP_END) return 0;
    uint32_t a = s_heap;
    s_heap += n;
    if (clear) for (uint32_t i = 0; i < n; i++) m68k_write8(a + i, 0);
    return a;
}

/* ------------------------------------------------------------ cd.device: the audio tracks
 * CD_PLAYTRACK (37): io_Offset the first track, io_Length how many.  The game sends it with SendIO and polls CheckIO:
 * the track file (from the cue) plays in the mixer and CheckIO answers "not done" while it plays; AbortIO stops it;
 * CD_PAUSE (40) with io_Length 1/0. */
#define CD_PLAYTRACK 37
#define CD_PAUSE     40
static FILE *s_cd_file;
static uint32_t s_cd_io;
static int s_cd_track, s_cd_last, s_cd_paused;
static double s_cd_pos;                 /* in samples at 44.1 kHz */

static int cd_open_track(int t) {
    if (s_cd_file) { fclose(s_cd_file); s_cd_file = NULL; }
    const char *f = z2_cd_track_file(t);
    if (f[0]) s_cd_file = fopen(f, "rb");
    s_cd_track = t;
    s_cd_pos = 0;
    if (s_log < 0) s_log = getenv("Z2_LOG_OS") != NULL;
    if (s_log || !s_cd_file) fprintf(stderr, "[os cd] track %d: %s\n", t, s_cd_file ? f : "not found");
    return s_cd_file != NULL;
}

static void cd_stop(void) {
    if (s_cd_file) { fclose(s_cd_file); s_cd_file = NULL; }
    s_cd_io = 0;
}

/* in the mixer (48 kHz stereo, on the game thread): the resampled track, over Paula */
static void cd_mix(int16_t *buf, int n, int volume) {
    if (!s_cd_file || s_cd_paused) return;
    const double step = 44100.0 / 48000.0;
    int16_t block[2 * 2048 + 4];
    for (int k = 0; k < n;) {
        uint32_t first = (uint32_t)s_cd_pos;
        int count = n - k < 2048 ? n - k : 2048;
        uint32_t need = (uint32_t)((s_cd_pos + count * step) - first) + 2;
        if (fseek(s_cd_file, (long)first * 4, SEEK_SET)) { cd_stop(); return; }
        size_t got = fread(block, 4, need, s_cd_file);
        if (got < 2) {
            if (s_cd_track < s_cd_last && cd_open_track(s_cd_track + 1)) continue;
            cd_stop();
            return;
        }
        for (int j = 0; j < count && k < n; j++, k++) {
            double p = s_cd_pos - first;
            uint32_t i = (uint32_t)p;
            if (i + 1 >= got) break;
            double f = p - i;
            for (int c = 0; c < 2; c++) {
                double v = block[2 * i + c] * (1 - f) + block[2 * i + 2 + c] * f;
                long o = buf[2 * k + c] + (long)(v * volume / 100);
                buf[2 * k + c] = (int16_t)(o > 32767 ? 32767 : o < -32768 ? -32768 : o);
            }
            s_cd_pos += step;
        }
        if ((uint32_t)s_cd_pos - first + 1 >= got && got < need) {
            if (s_cd_track < s_cd_last && cd_open_track(s_cd_track + 1)) continue;
            cd_stop();
            return;
        }
    }
}

static void cd_command(uint32_t io) {
    unsigned cmd = m68k_read16(io + 0x1Cu);
    uint32_t len = m68k_read32(io + 0x24u), ofs = m68k_read32(io + 0x2Cu);
    if (cmd == CD_PLAYTRACK) {
        cd_stop();
        s_cd_last = (int)(ofs + (len ? len : 1) - 1);
        s_cd_paused = 0;
        if (cd_open_track((int)ofs)) s_cd_io = io;
    } else if (cmd == CD_PAUSE) {
        s_cd_paused = len != 0;
    } else {
        if (s_log < 0) s_log = getenv("Z2_LOG_OS") != NULL;
        if (s_log) fprintf(stderr, "[os cd] command %u len %u data $%X offset %u\n", cmd, len, m68k_read32(io + 0x28u), ofs);
    }
}

/* ------------------------------------------------------------ the CDXL intro
 * The CD32 startup-sequence runs `cdgsxl enddelay 50 multipal view blit xlspeed 150 fireabort nopointer lmbabort
 * anims/z2ham.xl` before the game.  z2ham.xl: blocks of 25584 bytes, each a 32-byte PAN header (type 1, info 1 =
 * HAM, size, previous, number, 224 x 140, 6 planes, 32 bytes of palette, 1000 bytes of audio), the palette (16 colours
 * $0RGB), the 6 planes one after the other (28 x 140 bytes), the audio (8-bit signed, mono) and 1000 bytes of padding.
 * xlspeed 150 = 150 sectors a second: 12 frames a second (4.16 Amiga frames each), audio at 12007 Hz.  Shown by the
 * emulated hardware as cdgsxl does: a HAM6 copper list over the whole screen with the frame's palette, the frame in
 * the middle of 320 x 256 planes; fire stops it. */
#define XL_PLANES  0x1C0000u
#define XL_COPPER  0x1BF000u
#define XL_WIDTH   224
#define XL_HEIGHT  140
#define XL_ROW     40
#define XL_PLANE   (XL_ROW * 256)
#define XL_X       ((320 - XL_WIDTH) / 2 / 8)
#define XL_Y       ((256 - XL_HEIGHT) / 2)
#define XL_RATE    (150.0 * 2048.0)                 /* bytes a second */
static int8_t s_xl_audio[2][32768];
static unsigned s_xl_read, s_xl_written;
static double s_xl_step, s_xl_frac;

static void xl_mix(int16_t *buf, int n, int volume) {
    for (int k = 0; k < n && s_xl_read != s_xl_written; k++) {
        for (int c = 0; c < 2; c++) {
            long o = buf[2 * k + c] + s_xl_audio[c][s_xl_read % sizeof s_xl_audio[0]] * 180 * volume / 100;
            buf[2 * k + c] = (int16_t)(o > 32767 ? 32767 : o < -32768 ? -32768 : o);
        }
        s_xl_frac += s_xl_step;
        while (s_xl_frac >= 1.0 && s_xl_read != s_xl_written) { s_xl_frac -= 1.0; s_xl_read++; }
    }
}

static int fire_pressed(void) { return g_amiga_azione[AZ_FUOCO] || !(m68k_read8(0xBFE001u) & 0x80); }

void z2_cd32_intro(void) {
    int v = z2_file_find("anims/z2ham.xl");
    if (v < 0) return;
    uint32_t len = z2_file_size(v);
    uint32_t c = XL_COPPER, colours;
#define MOVE(r, x) do { m68k_write16(c, (r)); m68k_write16(c + 2, (uint16_t)(x)); c += 4; } while (0)
    MOVE(0x08E, 0x2C81); MOVE(0x090, 0x2CC1); MOVE(0x092, 0x0038); MOVE(0x094, 0x00D0);
    MOVE(0x100, 0x6A00); MOVE(0x102, 0); MOVE(0x104, 0); MOVE(0x106, 0x0C00);
    MOVE(0x108, 0); MOVE(0x10A, 0); MOVE(0x1FC, 0);
    for (int i = 0; i < 6; i++) {
        uint32_t a = XL_PLANES + (uint32_t)i * XL_PLANE;
        MOVE(0x0E0 + 4 * i, a >> 16); MOVE(0x0E2 + 4 * i, a & 0xFFFF);
    }
    colours = c;
    for (int i = 0; i < 16; i++) MOVE(0x180 + 2 * i, 0);
    m68k_write32(c, 0xFFFFFFFEu);
#undef MOVE
    for (uint32_t i = 0; i < 6u * XL_PLANE; i++) m68k_write8(XL_PLANES + i, 0);
    m68k_write16(0xDFF096u, 0x7FFF);
    m68k_write32(0xDFF080u, XL_COPPER);
    m68k_write16(0xDFF096u, 0x8380);                      /* DMAEN, BPLEN, COPEN */
    extern void (*g_amiga_audio_extra)(int16_t *buf, int n, int volume);
    void (*before)(int16_t *, int, int) = g_amiga_audio_extra;
    g_amiga_audio_extra = xl_mix;
    s_xl_read = s_xl_written = 0;
    uint8_t *block = malloc(65536);
    int frames = 0, stopped = 0;
    double due = 0;                                       /* Amiga frames owed to the shown XL frames */
    for (uint32_t pos = 0; block && pos + 32 <= len && !stopped;) {
        uint8_t h[32];
        if (z2_file_read(v, pos, h, 32) != 32) break;
        uint32_t size = (uint32_t)h[2] << 24 | h[3] << 16 | h[4] << 8 | h[5];
        uint32_t planes = (uint32_t)(h[18] << 8 | h[19]), pal = (uint32_t)(h[20] << 8 | h[21]),
                 audio = (uint32_t)(h[22] << 8 | h[23]);
        uint32_t video = (uint32_t)XL_WIDTH / 8 * XL_HEIGHT * planes;
        if (size < 32 || size > 65536 || 32 + pal + video + audio > size ||
            (h[14] << 8 | h[15]) != XL_WIDTH || (h[16] << 8 | h[17]) != XL_HEIGHT || planes != 6) break;
        if (z2_file_read(v, pos, block, size) != size) break;
        pos += size;
        s_xl_step = audio * (XL_RATE / size) / 48000.0;
        for (uint32_t i = 0; i < 16 && 2 * i < pal; i++)
            m68k_write16(colours + 4 * i + 2, (uint16_t)(block[32 + 2 * i] << 8 | block[33 + 2 * i]));
        for (uint32_t pi = 0; pi < 6; pi++)
            for (uint32_t y = 0; y < XL_HEIGHT; y++)
                for (uint32_t x = 0; x < XL_WIDTH / 8; x++)
                    m68k_write8(XL_PLANES + pi * XL_PLANE + (XL_Y + y) * XL_ROW + XL_X + x,
                                block[32 + pal + (pi * XL_HEIGHT + y) * (XL_WIDTH / 8) + x]);
        const uint8_t *snd = block + 32 + pal + video;
        for (uint32_t i = 0; i < audio && s_xl_written - s_xl_read < sizeof s_xl_audio[0]; i++, s_xl_written++) {
            s_xl_audio[0][s_xl_written % sizeof s_xl_audio[0]] = (int8_t)snd[i];
            s_xl_audio[1][s_xl_written % sizeof s_xl_audio[0]] = (int8_t)snd[i];
        }
        frames++;
        for (due += 50.0 * size / XL_RATE; due >= 1.0 && !stopped; due -= 1.0) {
            amiga_glue_salta_al_quadro();
            if (frames > 2 && fire_pressed()) stopped = 1;
        }
    }
    free(block);
    for (int k = 0; k < 50 && !stopped; k++) amiga_glue_salta_al_quadro();   /* enddelay 50 */
    m68k_write16(0xDFF096u, 0x7FFF);
    m68k_write32(0xDFF080u, OS_COPPER);
    m68k_write16(0xDFF096u, 0x83F0);                      /* the system's DMA again (the game expects it) */
    s_xl_read = s_xl_written;
    g_amiga_audio_extra = before;
    for (uint32_t i = 0; i < 0x40000u; i++) m68k_write8(XL_COPPER + i, 0);
    fprintf(stderr, "[cd32 intro] %d frames%s\n", frames, stopped ? " (stopped with fire)" : "");
    while (stopped && fire_pressed()) amiga_glue_salta_al_quadro();   /* the fire that stopped it is not for the game */
}

/* ------------------------------------------------------------ exec */
static void exec_call(uint32_t lvo) {
    char name[64];
    switch (lvo) {
    case 0x1E: {                                          /* Supervisor(A5 code): runs it, returns with RTE */
        uint32_t code = g_cpu.A[5];
        trace("exec", lvo, "Supervisor");
        uint32_t ret = m68k_read32(g_cpu.A[7]);
        g_cpu.A[7] += 4;                                  /* the frame RTE expects: SR, return */
        g_cpu.A[7] -= 4; m68k_write32(g_cpu.A[7], ret);
        g_cpu.A[7] -= 2; m68k_write16(g_cpu.A[7], g_cpu.SR);
        g_cpu.SR |= 0x2000u;
        call_by_address(code);
        g_rte_pending = 0;
        return;
    }
    case 0x78: case 0x7E: case 0x84: case 0x8A: trace("exec", lvo, "Disable/Enable/Forbid/Permit"); return;
    case 0x96: result(0); trace("exec", lvo, "SetSR"); return;
    case 0xA2: result(0); trace("exec", lvo, "SetIntVector"); return;
    case 0xA8:                                            /* AddIntServer(D0 number, A1 interrupt) */
        if (g_cpu.D[0] == 5 && s_n_vblank < 8) {          /* INTB_VERTB */
            s_vblank[s_n_vblank].code = m68k_read32(g_cpu.A[1] + 0x12u);
            s_vblank[s_n_vblank].data = m68k_read32(g_cpu.A[1] + 0x0Eu);
            s_n_vblank++;
        }
        fprintf(stderr, "[os] AddIntServer(%u, $%06X) code $%06X\n", g_cpu.D[0], g_cpu.A[1] & 0xFFFFFFu,
                m68k_read32(g_cpu.A[1] + 0x12u) & 0xFFFFFFu);
        return;
    case 0xAE: {                                          /* RemIntServer(D0, A1) */
        uint32_t code = m68k_read32(g_cpu.A[1] + 0x12u);
        for (int i = 0; i < s_n_vblank; i++)
            if (s_vblank[i].code == code) { s_vblank[i] = s_vblank[--s_n_vblank]; break; }
        trace("exec", lvo, "RemIntServer");
        return;
    }
    case 0xC6: case 0x2AC: {                              /* AllocMem / AllocVec (D0 bytes, D1 requirements) */
        uint32_t a = alloc(g_cpu.D[0], (g_cpu.D[1] & 0x10000u) != 0);
        if (!a) fprintf(stderr, "[os] AllocMem(%u): out of memory\n", g_cpu.D[0]);
        trace("exec", lvo, "AllocMem");
        result(a);
        return;
    }
    case 0xD2: case 0x2B2: trace("exec", lvo, "FreeMem"); return;
    case 0xD8: {                                          /* AvailMem(D1 requirements) */
        uint32_t free_mem = OS_HEAP_END - s_heap;
        result(free_mem);
        trace("exec", lvo, "AvailMem");
        return;
    }
    case 0x126: trace("exec", lvo, "FindTask"); result(OS_TASK); return;
    case 0x12C: result(0); trace("exec", lvo, "SetTaskPri"); return;
    case 0x132: result(0); trace("exec", lvo, "SetSignal"); return;
    case 0x13E: result(g_cpu.D[0]); trace("exec", lvo, "Wait"); return;
    case 0x14A: { static int s = 16; trace("exec", lvo, "AllocSignal"); result((uint32_t)(s < 31 ? s++ : 31)); return; }
    case 0x144: case 0x150: case 0x162: case 0x168: case 0x16E: case 0x17A:
        trace("exec", lvo, "Signal/FreeSignal/AddPort/RemPort/PutMsg/ReplyMsg");
        return;
    case 0x174: result(0); trace("exec", lvo, "GetMsg"); return;
    case 0x180: result(0); trace("exec", lvo, "WaitPort"); return;
    case 0x186: result(0); trace("exec", lvo, "FindPort"); return;
    case 0x228: case 0x198: {                             /* OpenLibrary(A1 name) / OldOpenLibrary */
        read_string(g_cpu.A[1], name, sizeof name);
        uint32_t b = !strcmp(name, "dos.library") ? OS_DOS : !strcmp(name, "graphics.library") ? OS_GFX
                   : !strcmp(name, "lowlevel.library") ? OS_LOWLEVEL : !strcmp(name, "nonvolatile.library") ? OS_NV
                   : !strcmp(name, "intuition.library") ? OS_INTUITION : !strcmp(name, "freeanim.library") ? OS_FREEANIM : 0;
        if (!b) fprintf(stderr, "[os] OpenLibrary(\"%s\"): not available\n", name);
        trace("exec", lvo, "OpenLibrary");
        result(b);
        return;
    }
    case 0x19E: trace("exec", lvo, "CloseLibrary"); return;
    case 0x1BC: {                                         /* OpenDevice(A0 name, D0 unit, A1 io, D1) */
        read_string(g_cpu.A[0], name, sizeof name);
        uint32_t dev = !strcmp(name, "cd.device") ? OS_CD : !strcmp(name, "input.device") ? OS_INPUT : 0;
        if (dev) m68k_write32(g_cpu.A[1] + 0x14u, dev);   /* io_Device */
        m68k_write8(g_cpu.A[1] + 0x1Fu, dev ? 0 : 0xFF);  /* io_Error */
        fprintf(stderr, "[os] OpenDevice(\"%s\")%s\n", name, dev ? "" : ": not available");
        result(dev ? 0 : 0xFFFFFFFFu);
        return;
    }
    case 0x1C2: trace("exec", lvo, "CloseDevice"); return;
    case 0x1C8: case 0x1CE: {                             /* DoIO / SendIO (A1 io) */
        uint32_t io = g_cpu.A[1];
        if (m68k_read32(io + 0x14u) == OS_CD) cd_command(io);
        else trace("exec", lvo, "DoIO/SendIO (input.device)");
        m68k_write8(io + 0x1Fu, 0);
        result(0);
        return;
    }
    case 0x1DA:                                           /* WaitIO: a track is not waited for, it is stopped */
        if (g_cpu.A[1] == s_cd_io) cd_stop();
        result(0);
        return;
    case 0x1D4:                                           /* CheckIO: the playing track is not done */
        result(g_cpu.A[1] == s_cd_io && s_cd_file ? 0 : g_cpu.A[1]);
        return;
    case 0x1E0:                                           /* AbortIO */
        if (g_cpu.A[1] == s_cd_io) cd_stop();
        m68k_write8(g_cpu.A[1] + 0x1Fu, 0xFE);            /* IOERR_ABORTED */
        result(0);
        return;
    case 0x270: case 0x276: {                             /* CopyMem / CopyMemQuick(A0 src, A1 dst, D0 size) */
        for (uint32_t i = 0; i < g_cpu.D[0]; i++) m68k_write8(g_cpu.A[1] + i, m68k_read8(g_cpu.A[0] + i));
        trace("exec", lvo, "CopyMem");
        return;
    }
    case 0x27C: case 0x282: case 0x288: trace("exec", lvo, "CacheClearU/CacheClearE/CacheControl"); result(0); return;
    case 0x28E: {                                         /* CreateIORequest(A0 port, D0 size) */
        uint32_t a = alloc(g_cpu.D[0], 1);
        if (a) m68k_write32(a + 0x0Eu, g_cpu.A[0]);
        trace("exec", lvo, "CreateIORequest");
        result(a);
        return;
    }
    case 0x29A: result(alloc(0x22, 1)); trace("exec", lvo, "CreateMsgPort"); return;
    case 0x294: case 0x2A0: trace("exec", lvo, "DeleteIORequest/DeleteMsgPort"); return;
    }
    trace("exec", lvo, NULL);
    result(0);
}

/* ------------------------------------------------------------ dos */
static void dos_call(uint32_t lvo) {
    char name[128];
    switch (lvo) {
    case 0x1E: case 0x54: {                               /* Open(D1 name, D2 mode) / Lock(D1, D2) */
        read_string(g_cpu.D[1], name, sizeof name);
        int e = z2_file_find(name), h = 0;
        for (int i = 0; i < MAX_FILES && e >= 0; i++)
            if (!s_files[i].entry) { s_files[i].entry = e + 1; s_files[i].pos = 0; h = i + 1; break; }
        if (s_log < 0) s_log = getenv("Z2_LOG_OS") != NULL;
        if (s_log || e < 0) fprintf(stderr, "[os] %s(\"%s\") -> %d\n", lvo == 0x1E ? "Open" : "Lock", name, h);
        result((uint32_t)h);
        return;
    }
    case 0x24: case 0x5A: {                               /* Close(D1) / UnLock(D1) */
        uint32_t h = g_cpu.D[1];
        if (h >= 1 && h <= MAX_FILES) s_files[h - 1].entry = 0;
        result(1);
        return;
    }
    case 0x2A: {                                          /* Read(D1, D2 buffer, D3 bytes) */
        uint32_t h = g_cpu.D[1], b = g_cpu.D[2], n = g_cpu.D[3];
        if (h < 1 || h > MAX_FILES || !s_files[h - 1].entry) { result(0xFFFFFFFFu); return; }
        uint8_t *t = malloc(n ? n : 1);
        uint32_t got = z2_file_read(s_files[h - 1].entry - 1, s_files[h - 1].pos, t, n);
        for (uint32_t i = 0; i < got; i++) m68k_write8(b + i, t[i]);
        free(t);
        s_files[h - 1].pos += got;
        result(got);
        return;
    }
    case 0x30: result(g_cpu.D[3]); trace("dos", lvo, "Write"); return;
    case 0x36: case 0x3C: result(0); trace("dos", lvo, "Input/Output"); return;
    case 0x42: {                                          /* Seek(D1, D2 position, D3 mode -1/0/1) */
        uint32_t h = g_cpu.D[1];
        if (h < 1 || h > MAX_FILES || !s_files[h - 1].entry) { result(0xFFFFFFFFu); return; }
        uint32_t before = s_files[h - 1].pos, len = z2_file_size(s_files[h - 1].entry - 1);
        int32_t d = (int32_t)g_cpu.D[2], mode = (int32_t)g_cpu.D[3];
        s_files[h - 1].pos = (uint32_t)(mode < 0 ? d : mode > 0 ? (int32_t)len + d : (int32_t)before + d);
        result(before);
        return;
    }
    case 0x66: {                                          /* Examine(D1 lock, D2 fib) */
        uint32_t h = g_cpu.D[1], fib = g_cpu.D[2];
        if (h < 1 || h > MAX_FILES || !s_files[h - 1].entry) { result(0); return; }
        m68k_write32(fib + 0x7Cu, z2_file_size(s_files[h - 1].entry - 1));   /* fib_Size */
        m68k_write32(fib + 0x04u, 0xFFFFFFFDu);           /* fib_DirEntryType: file */
        result(1);
        return;
    }
    case 0x84: result(0); trace("dos", lvo, "IoErr"); return;
    case 0xC6: result(0); trace("dos", lvo, "Delay"); return;
    }
    trace("dos", lvo, NULL);
    result(0);
}

/* ------------------------------------------------------------ graphics */
static void gfx_call(uint32_t lvo) {
    switch (lvo) {
    case 0x10E: trace("graphics", lvo, "WaitTOF"); amiga_glue_salta_al_quadro(); result(0); return;
    case 0xDE: case 0xE4: case 0x1C8: case 0x1CE: trace("graphics", lvo, "LoadView/WaitBlit/OwnBlitter/DisownBlitter"); result(0); return;
    }
    trace("graphics", lvo, NULL);
    result(0);
}

/* ------------------------------------------------------------ lowlevel (CD32) */
static uint32_t joypad(void) {
    uint16_t j = m68k_read16(0xDFF00Cu);
    int right = j >> 1 & 1, left = j >> 9 & 1, down = (j >> 1 ^ j) & 1, up = (j >> 9 ^ j >> 8) & 1;
    int fire = !(m68k_read8(0xBFE001u) & 0x80);
    /* the blue button (CD32_JOYPAD: "up" when Zool is not on a wall, where the d-pad's up climbs) = the joystick's
     * up, which already holds the Jump button through the runner's jump filter (game/z2_controls.c): the raw
     * button bypassed it (a held button jumped again at every landing) */
    int jump = up, play = g_amiga_azione[AZ_OPZIONI];
    return 0x10000000u | (fire ? 1u << 20 : 0) | (jump ? 1u << 22 : 0) | (play ? 1u << 17 : 0) |
           (up ? 8u : 0) | (down ? 4u : 0) | (left ? 2u : 0) | (right ? 1u : 0);
}
extern uint64_t g_os_quadri;
extern uint32_t g_cycle_accumulator;
static uint64_t cycles_now(void) { return g_os_quadri * AMIGA_CICLI_QUADRO + g_cycle_accumulator / g_amiga_cpu_x; }
static void lowlevel_call(uint32_t lvo) {
    switch (lvo) {
    case 0x1E: result(g_cpu.D[0] == 1 ? joypad() : 0); return;   /* ReadJoyPort(D0 port) */
    case 0x24: result(2); trace("lowlevel", lvo, "GetLanguageSelection"); return;   /* English */
    case 0x48: result(0); trace("lowlevel", lvo, "SystemControlA"); return;
    case 0x6C:                                            /* AddVBlankInt(A0 code, A1 data) */
        if (s_n_vblank < 8) { s_vblank[s_n_vblank].code = g_cpu.A[0]; s_vblank[s_n_vblank].data = g_cpu.A[1]; s_n_vblank++; }
        fprintf(stderr, "[os] AddVBlankInt($%06X, $%06X)\n", g_cpu.A[0] & 0xFFFFFFu, g_cpu.A[1] & 0xFFFFFFu);
        result((uint32_t)s_n_vblank);
        return;
    case 0x72: s_n_vblank = 0; trace("lowlevel", lvo, "RemVBlankInt"); return;
    case 0x66: {                                          /* ElapsedTime(A0 EClockVal): seconds in 16.16 */
        static uint64_t before;
        uint64_t now = cycles_now(), e = now / 10u;
        m68k_write32(g_cpu.A[0], (uint32_t)(e >> 32));
        m68k_write32(g_cpu.A[0] + 4u, (uint32_t)e);
        uint64_t d = before ? now - before : 0;
        before = now;
        result((uint32_t)(d * 65536u / AMIGA_CLOCK_CPU));
        trace("lowlevel", lvo, "ElapsedTime");
        return;
    }
    }
    trace("lowlevel", lvo, NULL);
    result(0);
}

/* ------------------------------------------------------------ nonvolatile (CD32 high scores) */
static void nv_file(char *b, size_t n) {
    char app[32], item[32];
    read_string(g_cpu.A[0], app, sizeof app);
    read_string(g_cpu.A[1], item, sizeof item);
    for (char *c = app; *c; c++) if (!isalnum((unsigned char)*c)) *c = '_';
    for (char *c = item; *c; c++) if (!isalnum((unsigned char)*c)) *c = '_';
    char name[96];
    snprintf(name, sizeof name, "cd32_%s_%s.nv", app, item);
    snprintf(b, n, "%s", amiga_file("hiscore", name));
}
static void nv_call(uint32_t lvo) {
    char name[1200];                                      /* the full path (hiscore/ next to the exe) */
    switch (lvo) {
    case 0x1E: {                                          /* GetCopyNV(A0 app, A1 item, D1): copy or NULL */
        nv_file(name, sizeof name);
        FILE *f = fopen(name, "rb");
        if (!f) {                                         /* the old place, next to the exe (read once) */
            const char *base = strrchr(name, '/');
            if (base) f = fopen(amiga_file(NULL, base + 1), "rb");
        }
        uint8_t b[4096];
        size_t n = f ? fread(b, 1, sizeof b, f) : 0;
        if (f) fclose(f);
        uint32_t a = n ? alloc((uint32_t)n, 0) : 0;
        for (size_t i = 0; a && i < n; i++) m68k_write8(a + (uint32_t)i, b[i]);
        fprintf(stderr, "[os] GetCopyNV %s: %u bytes\n", name, a ? (unsigned)n : 0u);
        result(a);
        return;
    }
    case 0x24: result(0); trace("nonvolatile", lvo, "FreeNV"); return;
    case 0x2A: {                                          /* StoreNV(A0 app, A1 item, A2 data, D0 tens of bytes, D1) */
        nv_file(name, sizeof name);
        uint32_t n = g_cpu.D[0] * 10u, d = g_cpu.A[2];
        FILE *f = n && n <= 4096 ? fopen(name, "wb") : NULL;
        for (uint32_t i = 0; f && i < n; i++) fputc(m68k_read8(d + i), f);
        if (f) fclose(f);
        fprintf(stderr, "[os] StoreNV %s: %u bytes%s\n", name, n, f ? "" : " (not written)");
        result(f ? 0 : 1);
        return;
    }
    }
    trace("nonvolatile", lvo, NULL);
    result(0);
}

/* ------------------------------------------------------------ level 3 interrupt */
static uint32_t s_save_d[8], s_save_a[8];
static void int3_handler(void) {
    memcpy(s_save_d, g_cpu.D, sizeof s_save_d);
    memcpy(s_save_a, g_cpu.A, sizeof s_save_a);
    uint16_t req = m68k_read16(0xDFF01Eu);
    if (req & 0x20) {
        for (int i = 0; i < s_n_vblank; i++) {
            g_cpu.A[1] = s_vblank[i].data;
            g_cpu.A[7] -= 4;
            m68k_write32(g_cpu.A[7], 0);
            uint32_t slot = g_cpu.A[7];
            call_by_address(s_vblank[i].code);
            if (g_cpu.A[7] == slot) g_cpu.A[7] += 4;
        }
    }
    m68k_write16(0xDFF09Cu, req & 0x70);                  /* copper, VBlank, blitter */
    memcpy(g_cpu.D, s_save_d, sizeof s_save_d);
    memcpy(g_cpu.A, s_save_a, sizeof s_save_a);
    g_cpu.SR = m68k_read16(g_cpu.A[7]); g_cpu.A[7] += 2;  /* RTE */
    g_cpu.PC = m68k_read32(g_cpu.A[7]); g_cpu.A[7] += 4;
    g_rte_pending = 1;
}

/* an address without translated code: if it belongs to the fake OS, its function (1 = done) */
int z2_os_call(uint32_t addr) {
    addr &= 0xFFFFFFu;
    if (addr == OS_INT3) { int3_handler(); return 1; }
    static const uint32_t bases[] = { OS_EXEC, OS_DOS, OS_GFX, OS_LOWLEVEL, OS_NV, OS_INTUITION, OS_FREEANIM };
    static const char *const names[] = { "exec", "dos", "graphics", "lowlevel", "nonvolatile", "intuition", "freeanim" };
    for (int i = 0; i < 7; i++) {
        if (addr >= bases[i] || addr < bases[i] - OS_TABLE) continue;
        uint32_t lvo = bases[i] - addr;
        switch (i) {
        case 0: exec_call(lvo); break;
        case 1: dos_call(lvo); break;
        case 2: gfx_call(lvo); break;
        case 3: lowlevel_call(lvo); break;
        case 4: nv_call(lvo); break;
        default: trace(names[i], lvo, NULL); result(0); break;
        }
        return 1;
    }
    return 0;
}

/* the machine as the program finds it: ExecBase, library bases, the Process, the system's level 3 handler */
void z2_os_start(void) {
    extern void (*g_amiga_audio_extra)(int16_t *buf, int n, int volume);
    if (z2_cd32()) g_amiga_audio_extra = cd_mix;          /* the CD's audio tracks */
    /* ExecBase: version 40, MaxLocMem 2 MB, AttnFlags 68010|68020, VBlankFrequency/PowerSupplyFrequency 50 */
    m68k_write32(4, OS_EXEC);
    m68k_write16(OS_EXEC + 0x14u, 40);
    m68k_write32(OS_EXEC + 0x3Eu, Z2_MEMORY);
    m68k_write16(OS_EXEC + 0x128u, 0x0003);
    m68k_write8(OS_EXEC + 0x212u, 50);
    m68k_write8(OS_EXEC + 0x213u, 50);
    m68k_write32(OS_EXEC + 0x114u, OS_TASK);              /* ThisTask */
    static const uint32_t bases[] = { OS_DOS, OS_GFX, OS_LOWLEVEL, OS_NV, OS_INTUITION, OS_FREEANIM, OS_INPUT, OS_CD };
    for (int i = 0; i < 8; i++) m68k_write16(bases[i] + 0x14u, 40);
    /* the Process: started from the CLI (pr_CLI != 0, so no Workbench message is awaited) */
    m68k_write8(OS_TASK + 0x08u, 13);                     /* NT_PROCESS */
    m68k_write32(OS_TASK + 0xACu, 1);                     /* pr_CLI */
    /* GfxBase: copinit, PAL, AGA */
    m68k_write32(OS_COPPER, 0xFFFFFFFEu);
    m68k_write32(OS_GFX + 0x26u, OS_COPPER);
    m68k_write16(OS_GFX + 0xCEu, 4);                      /* DisplayFlags: PAL */
    m68k_write8(OS_GFX + 0xECu, 0x0F);                    /* ChipRevBits0: AGA */
    m68k_write32(0xDFF080u, OS_COPPER);
    m68k_write32(0x6Cu, OS_INT3);                         /* the system's level 3 */
    m68k_write16(0xDFF09Au, 0xC020);                      /* VBlank on (the system is running) */
    m68k_write16(0xDFF096u, 0x83F0);                      /* DMA as the system leaves it: master, bitplanes, copper,
                                                             blitter, sprites, disk (the game only clears what it
                                                             does not want) */
}

/* savestates: the fake OS (heap, VBlank servers, frame count) and the CD audio track with its position */
void z2_os_state(amiga_stato_t *st) {
    int cd_open = s_cd_file != NULL;
    AMIGA_STATO_VAR(st, s_heap);
    AMIGA_STATO_VAR(st, s_n_vblank);
    AMIGA_STATO_VAR(st, s_vblank);
    AMIGA_STATO_VAR(st, g_os_quadri);
    AMIGA_STATO_VAR(st, s_cd_io);
    AMIGA_STATO_VAR(st, s_cd_track);
    AMIGA_STATO_VAR(st, s_cd_last);
    AMIGA_STATO_VAR(st, s_cd_paused);
    AMIGA_STATO_VAR(st, s_cd_pos);
    AMIGA_STATO_VAR(st, cd_open);
    if (getenv("Z2_LOG_OS")) fprintf(stderr, "[os] state %s: cd track %d open %d pos %.0f\n", st->carica ? "load" : "save",
                                     s_cd_track, cd_open, s_cd_pos);
    if (!st->carica) return;
    if (s_cd_file) { fclose(s_cd_file); s_cd_file = NULL; }
    if (cd_open && s_cd_track > 0) {
        double pos = s_cd_pos;
        uint32_t io = s_cd_io;
        if (cd_open_track(s_cd_track)) s_cd_pos = pos;
        s_cd_io = io;
    }
}
