/* z2_sound.c - "MUSIC AND FX" on the floppy versions, as the CD32 has (its music comes from the CD).
 *
 * The option SOUNDS is a byte (AGA $311FE): -1 FX, 0 NONE, 1 MUSIC; the options screen adds 1 and wraps at 2.  The
 * image is patched to wrap at 3 (game/z2_media.c), so 2 is a fourth value, shown as "MUSIC AND FX" (hook on the
 * text of DRAW_OPTS).  A new game started with 2 runs in effects mode (-1, the game's ADD_SFX plays its effects) and
 * the world's module, which the game loads at MUSIC_AD in every mode, is played by game/z2_music.c; back on the
 * options screen the value is 2 again. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "genesis_runtime.h"
#include "amiga_codice.h"
#include "z2_vars.h"
#include "amiga_stato.h"

int z2_music_start(const uint8_t *mod, size_t n);
size_t z2_unmangle(const uint8_t *src, size_t n, uint8_t *out, size_t out_max);
const uint8_t *z2_media_tracks(int disk);
int z2_ecs_disk(void);
void z2_music_stop(void);
void z2_music_pause(int on);
int z2_music_active(void);
void z2_music_mix(int16_t *buf, int n, int total_volume);

typedef struct {
    const char *version;
    uint32_t sound;                 /* the option byte */
    uint32_t draw_opts, text_bsr;   /* DRAW_OPTS; its `bsr WRITE_TEXT` after `lea MUSIC_TXT,A0` */
    uint32_t music_ad;              /* long: where the world's module is */
    uint32_t text_at;               /* where our text goes (memory the game does not use) */
    uint32_t ecs_fx_load, ecs_mus_tab;   /* ECS: the effects' load (hook), the table of the modules' sectors */
} sound_t;

static const sound_t SOUND[] = {
    { "aga",    0x311FE, 0x2667A, 0x2669E, 0x31016, 0x1A1F00, 0, 0 },
    { "aga_cc", 0x311FE, 0x266E0, 0x26704, 0x31016, 0x1A1F00, 0, 0 },
    /* ECS: the game loads the module (12-byte entries: first and last sector, destination) only in MUSIC mode;
     * in effects mode ($93A9A) it is read and unpacked here, from the current disk */
    { "ecs",    0x9873A, 0x95886, 0x958AA, 0,       0x1FF000, 0x93A9A, 0x93C46 },
};

static const sound_t *S(void) {
    if (!g_amiga_codice) return NULL;
    for (size_t i = 0; i < sizeof SOUND / sizeof SOUND[0]; i++)
        if (!strcmp(SOUND[i].version, g_amiga_codice->nome)) return &SOUND[i];
    return NULL;
}

static int s_music_fx;              /* this game was started with MUSIC AND FX */
static uint32_t s_playing;          /* the module being played (its address) and its level */
static int s_level = -1;

/* the length of a module from its header (patterns + samples) */
static size_t module_len(uint32_t a) {
    int max = 0;
    for (int i = 0; i < 128; i++) if (m68k_read8(a + 952 + (uint32_t)i) > max) max = m68k_read8(a + 952 + (uint32_t)i);
    size_t n = 1084 + (size_t)(max + 1) * 1024;
    for (int i = 0; i < 31; i++) n += (size_t)m68k_read16(a + 20 + 30 * (uint32_t)i + 22) * 2;
    return n;
}

static uint8_t *s_ecs_mod;          /* ECS: the module unpacked here */
static size_t s_ecs_len;

static void ecs_load_module(void) {
    const sound_t *s = S();
    const uint8_t *trk = z2_media_tracks(z2_ecs_disk());
    if (!trk) return;
    uint32_t e = s->ecs_mus_tab + 12u * m68k_read8(z2_vars()->level_num);
    uint32_t first = m68k_read32(e), last = m68k_read32(e + 4);
    if (last < first || last >= 160u * 12u) return;
    size_t n = (size_t)(last - first + 1) * 512u;
    uint8_t *packed = malloc(n);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t sct = first + i / 512u;
        packed[i] = trk[(sct / 12u) * 0x1800u + (sct % 12u) * 512u + i % 512u];
    }
    free(s_ecs_mod);
    s_ecs_mod = malloc(0x60000);
    s_ecs_len = z2_unmangle(packed, n, s_ecs_mod, 0x60000);
    free(packed);
    if (getenv("Z2_LOG_MUSIC")) fprintf(stderr, "[music] ECS module: sectors $%X-$%X, %u bytes\n", first, last, (unsigned)s_ecs_len);
}

static void play_module(void) {
    if (S()->ecs_mus_tab) {
        if (s_ecs_len) z2_music_start(s_ecs_mod, s_ecs_len);
        return;
    }
    uint32_t a = m68k_read32(S()->music_ad);
    if (m68k_read32(a + 1080) != 0x4D2E4B2Eu) return;  /* "M.K." */
    size_t n = module_len(a);
    if (n > 0x80000) return;
    uint8_t *m = malloc(n);
    if (!m) return;
    for (size_t i = 0; i < n; i++) m[i] = m68k_read8(a + (uint32_t)i);
    z2_music_start(m, n);
    free(m);
    s_playing = a;
}

/* Before a load (START_DISK, an empty stub on AGA) with the music fading out (MUSIC_ON negative: the game lowers
 * MUSIC_VOL every frame, then MUSIC_ON = 0, the level 6 vector = NULL_IRQ and MT_END): from a floppy the load
 * outlasted the fade; here it is instant and the new data overwrote the samples still playing (distorted sound,
 * fixed the same way in the WHDLoad slave 1.2/1.20).  The fade's end is done at once.  Music playing normally (the
 * menus' loads) is left alone.  AGA and aga_cc (the ECS reader keeps the disk's pace; the CD32 plays CD audio). */
static void stop_fading_music(uint32_t pc) {
    static const struct { const char *v; uint32_t start_disk, mt_end; } F[] = {
        { "aga", 0x28964, 0x280F2 }, { "aga_cc", 0x289CA, 0x28158 },
    };
    for (int i = 0; i < 2; i++) {
        if (!g_amiga_codice || strcmp(F[i].v, g_amiga_codice->nome) || pc != F[i].start_disk) continue;
        if (!(m68k_read8(0x31020) & 0x80)) return;          /* MUSIC_ON: not fading */
        uint32_t d[8], a[8];
        memcpy(d, g_cpu.D, sizeof d);
        memcpy(a, g_cpu.A, sizeof a);
        m68k_write8(0x31020, 0);
        m68k_write32(0x78, 0x110F2);                       /* NULL_IRQ */
        g_cpu.A[7] -= 4;
        m68k_write32(g_cpu.A[7], 0);
        uint32_t slot = g_cpu.A[7];
        g_amiga_codice->call_by_address(F[i].mt_end);
        if (g_cpu.A[7] == slot) g_cpu.A[7] += 4;
        memcpy(g_cpu.D, d, sizeof d);
        memcpy(g_cpu.A, a, sizeof a);
        if (getenv("Z2_LOG_MUSIC")) fprintf(stderr, "[music] fading music stopped before a load\n");
        return;
    }
}

int z2_sound_hook(uint32_t pc) {
    stop_fading_music(pc);
    const sound_t *s = S();
    const z2_vars_t *v = z2_vars();
    if (!s || !v) return 0;
    if (pc == s->text_bsr && m68k_read8(s->sound) == 2) g_cpu.A[0] = s->text_at;
    else if (pc == s->draw_opts && s_music_fx) {        /* the options: the value chosen before the game */
        if (m68k_read8(s->sound) == 0xFF) m68k_write8(s->sound, 2);
        s_music_fx = 0;
    } else if (pc == s->ecs_fx_load && s->ecs_fx_load && s_music_fx) {
        ecs_load_module();
        s_level = -1;
    } else if (pc == v->after_level_select && m68k_read8(s->sound) == 2) {   /* a new game */
        m68k_write8(s->sound, 0xFF);
        s_music_fx = 1;
        s_level = -1;
    }
    return 0;
}

/* every frame: the module of the level, held outside the levels */
void z2_sound_frame(void) {
    const sound_t *s = S();
    const z2_vars_t *v = z2_vars();
    if (!s || !v) return;
    if (!s_music_fx) { if (z2_music_active()) z2_music_stop(); return; }
    if (!z2_in_level()) { z2_music_pause(1); return; }
    int level = m68k_read8(v->level_num) << 8 | m68k_read8(v->level_num + 1);
    if (level != s_level || !z2_music_active()) {      /* a new stage: its tune from the start */
        s_level = level;
        play_module();
    }
    z2_music_pause(0);
}

/* savestates: the mode; the module starts again from the beginning after a load (the C player's state holds
 * pointers) - the ECS one is read again from the disk */
void z2_sound_state(amiga_stato_t *st) {
    AMIGA_STATO_VAR(st, s_music_fx);
    if (!st->carica) return;
    z2_music_stop();
    s_level = -1;
    s_playing = 0;
    const sound_t *s = S();
    if (s && s->ecs_mus_tab && s_music_fx) ecs_load_module();
}

void z2_sound_start(void) {
    const sound_t *s = S();
    if (!s) return;
    static const char text[] = "MUSIC AND FX";
    for (unsigned i = 0; i < sizeof text - 1; i++) m68k_write8(s->text_at + i, (uint8_t)text[i]);
    m68k_write8(s->text_at + sizeof text - 1, 0xFF);   /* WRITE_TEXT's end */
    extern void (*g_amiga_audio_extra)(int16_t *buf, int n, int volume);
    g_amiga_audio_extra = z2_music_mix;
}
