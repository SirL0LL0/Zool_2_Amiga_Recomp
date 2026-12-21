/* z2_spec.c - Zool 2 for the runner: start-up, hooks into the recompiled code, untranslated code, frame work.
 *
 * Versions (amigarecomp/runner/amiga_codice.h): "aga" (A1200 floppies), "aga_cc" (the Commodore Combat release),
 * "ecs" (A500 floppies) and "cd32".  The AGA and CD32 executables are AmigaDOS programs run on the fake AmigaOS of
 * game/z2_os.c. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game_spec.h"
#include "genesis_runtime.h"
#include "amiga_codice.h"
#include "amiga_hw.h"
#include "amiga_stato.h"
#include "z2_vars.h"
#include "amiga_ingressi.h"
#include "z2_media.h"

extern uint64_t g_os_quadri;
extern int g_amiga_aga;

int z2_os_call(uint32_t addr);
void z2_os_start(void);
void z2_cd32_intro(void);
int z2_cd32(void);
void z2_interpret_until_return(uint32_t pc);
void z2_discovered(uint32_t pc, int function);
void z2_print_interpreter(void);

/* ------------------------------------------------------------ untranslated code */

#define MAX_MISSES 2048
static uint32_t s_misses[MAX_MISSES];
static int s_n_misses;

static int record_miss(uint32_t a) {
    for (int i = 0; i < s_n_misses; i++) if (s_misses[i] == a) return 0;
    if (s_n_misses < MAX_MISSES) s_misses[s_n_misses++] = a;
    return 1;
}

static int on_miss(uint32_t addr) {
    addr &= 0xFFFFFFu;
    if (z2_os_call(addr)) return 1;                       /* the fake OS */
    if (record_miss(addr))
        fprintf(stderr, "[miss $%06X] frame %llu, return $%06X, D0=%08X A0=%06X\n", addr,
                (unsigned long long)g_os_quadri, (uint32_t)m68k_read32(g_cpu.A[7]) & 0xFFFFFFu,
                g_cpu.D[0], g_cpu.A[0] & 0xFFFFFFu);
    z2_discovered(addr, 1);
    z2_interpret_until_return(addr);
    return 1;
}

/* the runner prints the misses at the end of a test (AMIGA_QUADRI) */
void game_print_misses(void) {
    for (int i = 0; i < s_n_misses; i++) fprintf(stderr, "[miss %3d] $%06X\n", i, s_misses[i]);
    fprintf(stderr, "total misses: %d\n", s_n_misses);
    z2_print_interpreter();
}

/* ------------------------------------------------------------ ECS: the trackloader
 * The game reads disk sectors with one routine ($97BEC: D0 first sector, D1 last, A0 buffer; 12 sectors of 512 bytes
 * per track, the bootblock's format).  Here it copies from the decoded tracks of the mounted disks.  Disk swaps: the
 * game checks the disk in the drive by reading sector $18 alone ($0100 at its start on disk 2, $7FEB on disk 1) until
 * the right one is there; the caller says which one it wants (return $92A66: disk 2, $92B18: disk 1), so that disk
 * is "inserted". */
void amiga_glue_salta_al_quadro(void);
static int z2_ecs(void) { return g_amiga_codice && !strcmp(g_amiga_codice->nome, "ecs"); }
static int s_ecs_disk = 1;

int z2_ecs_disk(void) { return s_ecs_disk; }

static void ecs_read_sectors(void) {
    uint32_t first = g_cpu.D[0] & 0xFFFFu, last = g_cpu.D[1] & 0xFFFFu, a = g_cpu.A[0];
    uint32_t ret = m68k_read32(g_cpu.A[7]) & 0xFFFFFFu;
    if (first == 0x18 && last == 0x18) {
        /* GET_DISK's waits for a disk ID in sector $18: return $92B18 waits for $7FEB (disk 2), $92A66 for
         * $100 (disk 1) */
        if (ret == 0x92B18u) s_ecs_disk = 2;
        else if (ret == 0x92A66u) s_ecs_disk = 1;
    }
    const uint8_t *trk = z2_media_tracks(s_ecs_disk);
    if (getenv("Z2_LOG_DISK"))
        fprintf(stderr, "[disk] f%llu disk %d sectors $%X-$%X to $%06X (return $%06X)\n", (unsigned long long)g_os_quadri,
                s_ecs_disk, first, last, a, ret);
    for (uint32_t sct = first; trk && sct <= last && sct < 160u * 12u; sct++, a += 512)
        for (uint32_t i = 0; i < 512; i++) m68k_write8(a + i, trk[(sct / 12) * 0x1800u + (sct % 12) * 512u + i]);
    /* the time a load takes, about 7 times faster than the floppy (8 sectors a frame): the game shows its
     * "LOADING..." screen meanwhile, and right after a load it fades the text's colours out (Z2_FAST_DISK=1: none) */
    static int fast = -1;
    if (fast < 0) fast = getenv("Z2_FAST_DISK") != NULL;
    if (!fast) for (uint32_t f = (last - first + 1) / 8; f > 0; f--) amiga_glue_salta_al_quadro();
}

/* ------------------------------------------------------------ hooks */

int z2_wide_hook(uint32_t pc);
int z2_options_hook(uint32_t pc);
int z2_controls_hook(uint32_t pc);
int z2_cheats_hook(uint32_t pc);
void z2_cheats_frame(void);
void z2_cheats_start(void);
void z2_controls_start(void);
void z2_controls_frame(void);
void z2_hiscore_frame(void);
void z2_sky_start(void);
int z2_sound_hook(uint32_t pc);
void z2_sound_frame(void);
void z2_sound_start(void);
struct RecompLauncherCModProvider;
const struct RecompLauncherCModProvider *z2_cheats_mods(const struct RecompLauncherCModProvider *base);
void z2_wide_frame(void);
void z2_wide_start(void);

/* ------------------------------------------------------------ the game loop's pace
 * SYNCRO (CD32 symbol), at the end of every turn of the game loop, does not wait for a VBlank: it clears the VBlank
 * counter SWITCH_CNT and waits until the beam reaches line $122 (or, with 2+ VBlanks gone, "too slow", only line $20).
 * On the Amiga a turn's work takes long enough to end in the next frame; the recompiled code ends it in the same frame,
 * still past line $122, and the game ran several turns per frame.  Here a turn with no VBlank since the last one
 * waits for the next frame first. */
/* main: the return address of the SYNCRO call in MAIN_RTN (the level's MLOOP): the savestate point, where the C
 * stack is always the same (MLOOP -> MAIN_RTN -> SYNCRO) */
static const struct { const char *version; uint32_t syncro, switch_cnt, main; } SYNCRO[] = {
    { "aga", 0x0110A8, 0x035D46, 0x010D4E }, { "aga_cc", 0x0110A8, 0x035D46, 0x010D4E },
    { "cd32", 0x01189A, 0x02F0CE, 0x011520 }, { "ecs", 0x080580, 0x09D1EC, 0x0801E2 },
};
void amiga_glue_salta_al_quadro(void);
static int game_loop_pace(uint32_t pc) {
    for (size_t i = 0; i < sizeof SYNCRO / sizeof SYNCRO[0]; i++)
        if (pc == SYNCRO[i].syncro && g_amiga_codice && !strcmp(g_amiga_codice->nome, SYNCRO[i].version)) {
            if (!getenv("Z2_FREE_LOOP") && m68k_read16(SYNCRO[i].switch_cnt) == 0) amiga_glue_salta_al_quadro();
            /* savestates (F5/F9, the menu): only here, in a level's main loop */
            if (amiga_stato_in_attesa() && (m68k_read32(g_cpu.A[7]) & 0xFFFFFFu) == SYNCRO[i].main && z2_in_level())
                amiga_stato_esegui();
            return 1;
        }
    return 0;
}

/* ECS, after loading a stage: the game shows the LOADING screen's copper list, clears the palette (CLRPALET $9102C,
 * called at $93718) and waits a second (WAIT_SECS at $9377A): the copper's red bars stay, the text goes black.  On a
 * real floppy the text was seen white during the long load; here the palette is cleared after the wait instead
 * ($93780), the same state for what comes next. */
static int ecs_loading_text(uint32_t pc) {
    if (pc == 0x09102Cu && (m68k_read32(g_cpu.A[7]) & 0xFFFFFFu) == 0x09371Eu) return 1;   /* not now */
    if (pc == 0x093780u) {
        uint32_t d[8], a[8];
        memcpy(d, g_cpu.D, sizeof d); memcpy(a, g_cpu.A, sizeof a);
        g_cpu.A[7] -= 4; m68k_write32(g_cpu.A[7], 0);
        uint32_t slot = g_cpu.A[7];
        call_by_address(0x09102Cu);                   /* CLRPALET, after the wait */
        if (g_cpu.A[7] == slot) g_cpu.A[7] += 4;
        memcpy(g_cpu.D, d, sizeof d); memcpy(g_cpu.A, a, sizeof a);
    }
    return 0;
}

/* "PLAYER n GET READY": GET_READY shows it and returns, then the game loads the level - from a floppy it stayed on
 * screen for that time, here the load is instant (AGA, aga_cc, CD32; the ECS reader keeps the disk's pace) and it
 * flashed for 4 frames.  At GET_READY's rts it stays 2 seconds, fire skips it (as the WHDLoad slave 1.19+).  Not in
 * the headless tests (AMIGA_QUADRI) unless Z2_READY_WAIT=1, to keep their frames. */
static int get_ready_wait(uint32_t pc) {
    static const struct { const char *v; uint32_t rts; } R[] = { { "aga", 0x24A76 }, { "aga_cc", 0x24A76 }, { "cd32", 0x25A58 } };
    for (int i = 0; i < 3; i++) {
        if (!g_amiga_codice || strcmp(R[i].v, g_amiga_codice->nome) || pc != R[i].rts) continue;
        if (getenv("AMIGA_QUADRI") && !getenv("Z2_READY_WAIT")) return 0;
        int held = 1;                                     /* the fire that started the game must be let go first */
        for (int f = 0; f < 100; f++) {
            amiga_glue_salta_al_quadro();
            int fire = g_amiga_azione[AZ_FUOCO] || !(m68k_read8(0xBFE001u) & 0x80);
            if (!fire) held = 0;
            else if (!held) break;
        }
        return 0;
    }
    return 0;
}

int z2_hook(uint32_t pc) {
    if (get_ready_wait(pc)) return 1;
    if (z2_ecs() && ecs_loading_text(pc)) return 1;
    if (game_loop_pace(pc)) return 0;                     /* then SYNCRO itself */
    z2_sound_hook(pc);                                    /* MUSIC AND FX (game/z2_sound.c) */
    if (z2_cheats_hook(pc)) return 1;                     /* the new game's world (game/z2_cheats.c) */
    if (z2_controls_hook(pc)) return 1;                   /* INIT_JUMP (game/z2_controls.c) */
    if (z2_options_hook(pc)) return 1;                    /* the INERTIA row (game/z2_options.c) */
    if (z2_wide_hook(pc)) return 1;                       /* 16:9 (game/z2_wide.c) */
    if (z2_ecs()) {
        switch (pc) {
        case 0x097BECu: ecs_read_sectors(); return 1;     /* replaces the routine */
        }
    }
    return 0;
}

static int before_instruction(uint32_t pc) {
    return z2_hook(pc);
}

/* ------------------------------------------------------------ frame */

uint16_t amiga_hw_registro(uint32_t off);

/* ECS top panel: the score and high score digits are manual sprites placed by the copper, two digits a sprite, at
 * $53, $5A, $62 and $C1, $C8, $D0 (SPRxPOS): the first pair 14 pixels before the next one, so its digits sat 2 pixels
 * under the others.  Moved to $52 and $C0 (16 pixels, like the AGA panel's $50, $58, $60).  The bottom panel's timer
 * has the same gap ($8E, $95): moved to $8D.  The panels' per-line copper blocks are in $A00-$1840 (SPR1POS moves; the next list starts at $1854). */
static void ecs_panel_digits(void) {
    if (!z2_ecs() || getenv("Z2_ORIGINAL_PANEL")) return;
    for (uint32_t a = 0xA00; a < 0x1840; a += 4) {
        if (m68k_read16(a) != 0x0148) continue;
        uint16_t v = m68k_read16(a + 2);
        if (v == 0x8053) m68k_write16(a + 2, 0x8052);
        else if (v == 0x80C1) m68k_write16(a + 2, 0x80C0);
        else if (v == 0x808E) m68k_write16(a + 2, 0x808D);   /* bottom panel: the timer, $8E, $95 */
    }
}

/* Z2_COPPER=frame: the active copper list (COP1LC) decoded at that frame, on stderr */
static void after_frame(uint64_t frame) {
    z2_wide_frame();
    z2_cheats_frame();
    z2_sound_frame();
    z2_controls_frame();
    z2_hiscore_frame();                                   /* game/z2_hiscore.c */
    ecs_panel_digits();
    static long q = -2;
    if (q == -2) q = getenv("Z2_COPPER") ? atol(getenv("Z2_COPPER")) : -1;
    if (q < 0 || (long)frame != q) return;
    uint32_t pc = (uint32_t)amiga_hw_registro(0x80) << 16 | amiga_hw_registro(0x82);
    fprintf(stderr, "[copper] f%llu COP1LC $%06X DMACON %04X BPLCON0 %04X\n", (unsigned long long)frame, pc,
            amiga_hw_registro(0x02), amiga_hw_registro(0x100));
    for (int i = 0; i < 1000; i++, pc += 4) {
        uint16_t a = m68k_read16(pc), b = m68k_read16(pc + 2);
        fprintf(stderr, "[copper]   $%06X %04X %04X%s\n", pc, a, b, a & 1 ? (b & 1 ? "  SKIP" : "  WAIT") : "");
        if (a == 0xFFFF && b == 0xFFFE) break;
    }
}

/* ------------------------------------------------------------ start-up */

/* ------------------------------------------------------------ savestates */

void z2_wide_state(amiga_stato_t *st);
void z2_sound_state(amiga_stato_t *st);
void z2_cheats_state(amiga_stato_t *st);
void z2_os_state(amiga_stato_t *st);
/* the C side of the game (the runner saves memory, CPU, chips, CIAs, Paula): taken at the savestate point in
 * game_loop_pace */
static void z2_state(amiga_stato_t *st) {
    AMIGA_STATO_VAR(st, s_ecs_disk);
    z2_os_state(st);
    z2_wide_state(st);
    z2_sound_state(st);
    z2_cheats_state(st);
}

/* savestates only where their point is reached: a level's MLOOP, not the bonus stage (its own loop) - there F5 now
 * says so instead of waiting for ever */
int z2_in_bonus(void);
static int state_possible(void) { return z2_in_level() && !z2_in_bonus(); }

static void start_game(void) {
    g_amiga_stato_gioco = z2_state;
    g_amiga_stato_possibile = state_possible;
    uint32_t entry = m68k_read32(4);                      /* the image's PC vector */
    z2_sky_start();                                       /* smooth sky option (game/z2_sky.c) */
    z2_controls_start();                                  /* the Jump button (game/z2_controls.c) */
    z2_cheats_start();                                    /* cheats.ini, in-game menu */
    if (z2_ecs()) {                                       /* A500: no operating system, the loader's state */
        g_amiga_aga = 0;
        /* 2 MB of memory: the game knows 1 MB, the 16:9 buffers go above (game/z2_wide.c) */
        extern uint8_t *g_amiga_mem;
        extern uint32_t g_amiga_mem_size;
        if (g_amiga_mem_size < 0x200000u) {
            uint8_t *m = realloc(g_amiga_mem, 0x200000u + 16u);
            if (m) {
                memset(m + g_amiga_mem_size, 0, 0x200000u + 16u - g_amiga_mem_size);
                g_amiga_mem = m;
                g_amiga_mem_size = 0x200000u;
            }
        }
        z2_wide_start();
        z2_sound_start();
        g_cpu.A[7] = m68k_read32(0);
        g_cpu.SR = 0x2700;
        m68k_write32(4, 0);
        if (getenv("Z2_INTERPRET")) {
            extern int g_z2_pure_interpreter;
            extern void (*g_amiga_esegui)(uint32_t pc);
            g_z2_pure_interpreter = 1;
            g_amiga_esegui = z2_interpret_until_return;
            g_cpu.A[7] -= 4; m68k_write32(g_cpu.A[7], 0);
            z2_interpret_until_return(entry);
        } else {
            call_by_address(entry);
        }
        fprintf(stderr, "[z2] the game returned\n");
        return;
    }
    g_amiga_aga = 1;                                      /* A1200 / CD32: Alice and Lisa */
    z2_wide_start();
    z2_os_start();
    if (!z2_cd32()) z2_sound_start();                     /* the CD32 has its music on the CD */
    extern int g_amiga_salta_intro;
    if (z2_cd32() && !g_amiga_salta_intro) z2_cd32_intro();   /* cdgsxl anims/z2ham.xl, before the game */
    g_cpu.A[7] = Z2_STACK;
    g_cpu.SR = 0x0000;                                    /* an AmigaDOS program: user mode */
    g_cpu.A[7] -= 4;
    m68k_write32(g_cpu.A[7], 0);                          /* the program returns to "the CLI" */
    /* Z2_INTERPRET=1: everything with Musashi (calls into the fake OS stay in C): is a bug in the translated C
     * or in the runner? */
    if (getenv("Z2_INTERPRET")) {
        extern int g_z2_pure_interpreter;
        extern void (*g_amiga_esegui)(uint32_t pc);
        g_z2_pure_interpreter = 1;
        g_amiga_esegui = z2_interpret_until_return;
        z2_interpret_until_return(entry);
    } else {
        call_by_address(entry);
    }
    fprintf(stderr, "[z2] the program returned (D0=%d)\n", (int)g_cpu.D[0]);
}

const GameSpec g_game_spec = {
    .display_name      = "Zool 2",
    .short_name        = "Zool2",
    .call_entry_point  = start_game,
    .instruction_hook  = before_instruction,
    .dispatch_override = on_miss,
    .on_frame_post     = after_frame,
    .mods              = z2_cheats_mods,
};
