/* z2_cheats.c - cheats: in the launcher (Mods section, package "Cheats") and in the in-game menu; saved in config/cheats.ini
 * next to the executable.
 *
 * They use the game's own mechanisms (game/z2_vars.c for the addresses):
 *   - infinite time: bit 5 of CHEAT (the low byte), which stops the level timer (PRINT_TIME);
 *   - infinite energy: ENERGY kept at the highest value seen in the level;
 *   - infinite lives: LIVES never below 4;
 *   - skip the stage: what SKIP_STG does (END_OF_STG = -1, FADECOL_ON off, FADE_CNT $20, ENDICON_ON off);
 *   - start from another world: LEVEL_NUM written right after the new game's own world choice (the routine that
 *     reads the level cheat bits). */
#include "amiga_files.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "genesis_runtime.h"
#include "amiga_menu.h"
#include "recomp_launcher.h"
#include "amiga_codice.h"
#include "z2_vars.h"
#include "amiga_stato.h"

extern uint64_t g_os_quadri;
extern int g_amiga_inglese;                       /* the launcher's language (runner) */
#define T(it, en) (g_amiga_inglese ? (en) : (it))

static int s_energy, s_lives, s_time, s_world;          /* s_world: 0 = normal, else the game's index + 1 */
static int s_skip;                                      /* request from the menu */
static int s_time_bit;                                  /* we set bit 5 of CHEAT */
static uint16_t s_energy_max;

/* the worlds a new game can start from, per version (the game's LEVEL_NUM values) */
static const uint8_t WORLDS_FLOPPY[] = { 0, 1, 2, 3, 4, 5 };
static const uint8_t WORLDS_CD32[] = { 7, 0, 1, 2, 3, 4, 5 };
static int is_cd32(void) { return g_amiga_codice && !strcmp(g_amiga_codice->nome, "cd32"); }
static const uint8_t *worlds(int *n) {
    if (is_cd32()) { *n = (int)sizeof WORLDS_CD32; return WORLDS_CD32; }
    *n = (int)sizeof WORLDS_FLOPPY;
    return WORLDS_FLOPPY;
}
#define MAX_WORLDS 8

static void load(void) {
    if (getenv("Z2_WORLD")) s_world = atoi(getenv("Z2_WORLD"));   /* tests: start world, whatever cheats.ini says */
    if (getenv("Z2_NO_CHEATS")) return;
    FILE *f = fopen(amiga_file("config", "cheats.ini"), "r");
    if (!f) f = fopen(amiga_file(NULL, "cheats.ini"), "r");    /* the old place, read once (then config/) */
    if (!f) return;
    char r[128];
    while (fgets(r, sizeof r, f)) {
        int v;
        if (sscanf(r, "energy=%d", &v) == 1) s_energy = v != 0;
        else if (sscanf(r, "lives=%d", &v) == 1) s_lives = v != 0;
        else if (sscanf(r, "time=%d", &v) == 1) s_time = v != 0;
        else if (sscanf(r, "world=%d", &v) == 1) s_world = v >= 2 && v <= MAX_WORLDS ? v : 0;
    }
    fclose(f);
}

static void save(void) {
    FILE *f = fopen(amiga_file("config", "cheats.ini"), "w");
    if (!f) return;
    fprintf(f, "energy=%d\nlives=%d\ntime=%d\nworld=%d\n", s_energy, s_lives, s_time, s_world);
    fclose(f);
}

/* ------------------------------------------------------------ in the game */

/* every frame */
void z2_cheats_frame(void) {
    const z2_vars_t *v = z2_vars();
    if (!v) return;
    /* Z2_SKIP=f1,f2...: "skip the stage" at those frames (tests) */
    const char *e = getenv("Z2_SKIP");
    for (const char *c = e; c && *c; c += strcspn(c, ",") + (c[strcspn(c, ",")] ? 1 : 0))
        if ((uint64_t)atol(c) == g_os_quadri) s_skip = 1;
    {   /* Z2_GAME_CHEAT=hex (tests): bits ORed into the game's own CHEAT word every frame (8 = bonus every stage) */
        static long g = -2;
        if (g == -2) g = getenv("Z2_GAME_CHEAT") ? strtol(getenv("Z2_GAME_CHEAT"), NULL, 16) : -1;
        if (g > 0) m68k_write16(v->cheat, (uint16_t)(m68k_read16(v->cheat) | g));
    }
    /* the time bit follows the setting (the player's own typed cheats are left alone) */
    uint8_t lo = m68k_read8(v->cheat + 1);
    if (s_time && !(lo & 0x20)) { m68k_write8(v->cheat + 1, (uint8_t)(lo | 0x20)); s_time_bit = 1; }
    else if (!s_time && s_time_bit) { m68k_write8(v->cheat + 1, (uint8_t)(lo & ~0x20)); s_time_bit = 0; }
    if (!z2_in_level()) { s_energy_max = 0; s_skip = 0; return; }
    uint16_t energy = m68k_read16(v->energy);
    if (energy > s_energy_max && energy < 100) s_energy_max = energy;
    if (s_energy && energy < s_energy_max) m68k_write16(v->energy, s_energy_max);
    if (s_lives && (int16_t)m68k_read16(v->lives) < 4) m68k_write16(v->lives, 4);
    if (s_skip) {
        s_skip = 0;
        if ((int16_t)m68k_read16(v->end_of_stg) <= 0) {
            m68k_write16(v->end_of_stg, 0xFFFF);
            m68k_write8(v->fadecol_on, 0);
            m68k_write16(v->fade_cnt, 0x20);
            m68k_write8(v->endicon_on, 0);
        }
    }
}

/* hook right after the new game's world choice */
int z2_cheats_hook(uint32_t pc) {
    const z2_vars_t *v = z2_vars();
    if (!v || pc != v->after_level_select || !s_world) return 0;
    int n;
    const uint8_t *w = worlds(&n);
    if (s_world - 1 < n) {
        m68k_write8(v->level_num, w[s_world - 1]);
        m68k_write8(v->level_num + 1, 0);
    }
    return 0;
}

/* ------------------------------------------------------------ in-game menu */

static void l_energy(char *b, size_t n) { snprintf(b, n, T("Energia infinita: %s", "Infinite energy: %s"), s_energy ? T("si'", "on") : T("no", "off")); }
static void a_energy(int d) { (void)d; s_energy = !s_energy; save(); }
static void l_lives(char *b, size_t n) { snprintf(b, n, T("Vite infinite: %s", "Infinite lives: %s"), s_lives ? T("si'", "on") : T("no", "off")); }
static void a_lives(int d) { (void)d; s_lives = !s_lives; save(); }
static void l_time(char *b, size_t n) { snprintf(b, n, T("Tempo infinito: %s", "Infinite time: %s"), s_time ? T("si'", "on") : T("no", "off")); }
static void a_time(int d) { (void)d; s_time = !s_time; save(); }
static void l_world(char *b, size_t n) {
    if (!s_world) snprintf(b, n, "%s", T("Nuova partita dal: primo mondo  < >", "New game from: the first world  < >"));
    else snprintf(b, n, T("Nuova partita dal mondo %d  < >", "New game from: world %d  < >"), s_world);
}
static void a_world(int d) {
    int n;
    worlds(&n);
    /* off, 2..n: world 1 is where a new game starts anyway */
    do s_world = (s_world + (d < 0 ? n : 1)) % (n + 1); while (s_world == 1);
    save();
}
static void l_skip(char *b, size_t n) { snprintf(b, n, "%s", T("Salta questo livello", "Skip this stage")); }
static void a_skip(int d) { if (d == 0) { s_skip = 1; amiga_menu_chiudi(); } }
static int ok_skip(void) { return z2_in_level(); }

static const amiga_voce_menu_t s_items[] = {
    { l_energy, a_energy, NULL },
    { l_lives, a_lives, NULL },
    { l_time, a_time, NULL },
    { l_world, a_world, NULL },
    { l_skip, a_skip, ok_skip },
};

void z2_cheats_start(void) {
    load();
    amiga_menu_registra(0, s_items, (int)(sizeof s_items / sizeof s_items[0]));
}

/* ------------------------------------------------------------ launcher (Mods section) */

#define PACKAGE "zool2-cheats"
static const struct { const char *id, *name, *description; } s_features[] = {
    { "energy", "Infinite energy", "Zool's energy never drops (falling into a pit still costs a life)." },
    { "lives", "Infinite lives", "The lives never drop below 4." },
    { "time", "Infinite time", "The level timer stops." },
    { "world", "Start from another world", "A new game starts from the chosen world (stage 1)." },
};
#define N_FEATURES ((int)(sizeof s_features / sizeof s_features[0]))

static int *flag(int i) {
    switch (i) { case 0: return &s_energy; case 1: return &s_lives; case 2: return &s_time; }
    return NULL;
}
static int index_of(const char *pkg, const char *id) {
    if (!pkg || strcmp(pkg, PACKAGE)) return -1;
    for (int i = 0; i < N_FEATURES; i++) if (!strcmp(s_features[i].id, id)) return i;
    return -1;
}
static int s_world_chosen = 2;                          /* the option's world, also with the feature off */

static int p_package_count(void *c) { (void)c; return 1; }
static int p_package_get(void *c, int i, RecompLauncherCModPackage *o) {
    (void)c;
    if (i != 0) return 0;
    memset(o, 0, sizeof *o);
    snprintf(o->id, sizeof o->id, PACKAGE);
    snprintf(o->version, sizeof o->version, "1.0");
    snprintf(o->name, sizeof o->name, "Cheats");
    snprintf(o->author, sizeof o->author, "SirL0LL0");
    snprintf(o->description, sizeof o->description,
             "Cheats for Zool 2. They can also be changed in game (Esc or Start), where there is \"Skip this stage\" too.");
    o->enabled = 1;
    return 1;
}
static int p_feature_count(void *c) { (void)c; return N_FEATURES; }
static int p_feature_get(void *c, int i, RecompLauncherCModFeature *o) {
    (void)c;
    if (i < 0 || i >= N_FEATURES) return 0;
    memset(o, 0, sizeof *o);
    snprintf(o->id, sizeof o->id, "%s", s_features[i].id);
    snprintf(o->package_id, sizeof o->package_id, PACKAGE);
    snprintf(o->package_version, sizeof o->package_version, "1.0");
    snprintf(o->package_name, sizeof o->package_name, "Cheats");
    snprintf(o->name, sizeof o->name, "%s", s_features[i].name);
    snprintf(o->author, sizeof o->author, "SirL0LL0");
    snprintf(o->description, sizeof o->description, "%s", s_features[i].description);
    snprintf(o->group, sizeof o->group, "Cheats");
    o->enabled = flag(i) ? *flag(i) : s_world != 0;
    o->option_count = i == 3 ? 1 : 0;
    return 1;
}
static int p_feature_option_get(void *c, const char *pkg, const char *f, int i, RecompLauncherCModOption *o) {
    (void)c;
    if (index_of(pkg, f) != 3 || i != 0) return 0;
    memset(o, 0, sizeof *o);
    snprintf(o->id, sizeof o->id, "world");
    snprintf(o->label, sizeof o->label, "World");
    snprintf(o->value, sizeof o->value, "%d", s_world ? s_world : s_world_chosen);
    snprintf(o->default_value, sizeof o->default_value, "2");
    o->type = RECOMP_MOD_OPTION_CHOICE;
    o->choice_count = MAX_WORLDS - 2;                   /* worlds 2..7 (7: on the CD32 only) */
    return 1;
}
static int p_feature_choice_get(void *c, const char *pkg, const char *f, const char *opt, int i,
                                RecompLauncherCModChoice *o) {
    (void)c;
    if (index_of(pkg, f) != 3 || strcmp(opt, "world") || i < 0 || i >= MAX_WORLDS - 2) return 0;
    memset(o, 0, sizeof *o);
    snprintf(o->value, sizeof o->value, "%d", i + 2);
    if (i == 5) snprintf(o->label, sizeof o->label, "7 (CD32 only: its world 1 is the extra world)");
    else snprintf(o->label, sizeof o->label, "%d", i + 2);
    return 1;
}
static int p_feature_enable(void *c, const char *pkg, const char *f, int on) {
    (void)c;
    int i = index_of(pkg, f);
    if (i < 0) return 0;
    if (flag(i)) *flag(i) = on != 0;
    else s_world = on ? s_world_chosen : 0;
    return 1;
}
static int p_feature_set_option(void *c, const char *pkg, const char *f, const char *opt, const char *val) {
    (void)c;
    if (index_of(pkg, f) != 3 || strcmp(opt, "world")) return 0;
    int w = atoi(val);
    if (w < 2 || w > MAX_WORLDS - 1) return 0;
    s_world_chosen = w;
    if (s_world) s_world = w;
    return 1;
}
static int p_commit(void *c, const char *img) { (void)c; (void)img; save(); return 1; }
static const char *p_last_error(void *c) { (void)c; return ""; }
static int p_zero(void *c, const char *a, const char *b) { (void)c; (void)a; (void)b; return 0; }

static RecompLauncherCModProvider s_provider;

const RecompLauncherCModProvider *z2_cheats_mods(const RecompLauncherCModProvider *base) {
    (void)base;
    load();
    if (s_world) s_world_chosen = s_world;
    memset(&s_provider, 0, sizeof s_provider);
    s_provider.package_count = p_package_count;
    s_provider.package_get = p_package_get;
    s_provider.feature_count = p_feature_count;
    s_provider.feature_get = p_feature_get;
    s_provider.feature_option_get = p_feature_option_get;
    s_provider.feature_choice_get = p_feature_choice_get;
    s_provider.feature_enable = p_feature_enable;
    s_provider.feature_set_option = p_feature_set_option;
    s_provider.remove_package = p_zero;
    s_provider.commit = p_commit;
    s_provider.last_error = p_last_error;
    s_provider.archive_extension = ".zool2mod";
    s_provider.archive_description = "Zool 2 mod package (.zool2mod)";
    return &s_provider;
}

/* savestates: what the cheats keep of the level */
void z2_cheats_state(amiga_stato_t *st) {
    AMIGA_STATO_VAR(st, s_time_bit);
    AMIGA_STATO_VAR(st, s_energy_max);
    if (st->carica) s_skip = 0;
}

/* any cheat on in this game: ours, or the game's own CHEAT word (its start-world bits, high byte, do not count) -
 * the high scores are not saved then (game/z2_hiscore.c) */
int z2_cheats_on(void) {
    const z2_vars_t *v = z2_vars();
    return s_energy || s_lives || s_time || (v && (m68k_read16(v->cheat) & 0x00FF));
}
