/* z2_controls.c - the Jump button and the "no inertia" option.
 *
 * Zool 2 reads one joystick: up jumps (held: the game jumps again at every landing), and on a wall (ZOOL_MOVE = 3,
 * gripping; ZOOL_FACE != 0 = wall on the right) up and down climb, away or down-away lets go, up-away jumps off.
 * Here only down-away lets go (away alone does nothing, up-away climbs) and the Jump button jumps off
 * (GRIP_ACT: INIT_JUMP; the rise lasts while up is held, a tap gives the short jump).
 *
 * The Jump button (the runner's action, amiga_ingressi.c), as in Zool 1:
 *   - a press is one jump: "up" is held while the button is (and until the jump starts, at most 20 frames: the
 *     slippery slopes want up held for a while), and once Zool, after rising in the air, starts to fall or lands
 *     (a platform reached at the top of the rise) it is switched off until the button is released (no jumping
 *     again at the landing);
 *   - on a wall a press jumps off: "up" plus the direction away from the wall until Zool is 16 pixels away (or 12
 *     frames), then the player steers again; a press in the air shortly before gripping (20 frames) jumps off as
 *     soon as Zool is on the wall;
 *   - in the level the d-pad's up does not jump when the button is on the pad (runner), except on a wall, where it
 *     climbs; in the game's menus and screens outside the levels the Jump button does nothing (the d-pad moves).
 *
 * No inertia (the game's OPTIONS screen, game/z2_options.c; config/controls.ini): with no direction held Zool stops at once instead
 * of skidding (X_FORCE cleared), on the ground and in a jump or fall that started from the ground; never in the
 * energy ball (TUMBLE: it moves only by X_FORCE/Y_FORCE, clearing them stopped it at its first bend), flips,
 * walls or the game's launches.
 *
 * Zool's variables sit at fixed offsets from ZOOL_MOVE in every version (CD32 symbols): X_FORCE +$60, ZOOL_X +$74,
 * ZOOL_Y +$76, JOYPOS +$90 (bit 2 left, bit 3 right). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "genesis_runtime.h"
#include "z2_vars.h"
#include "amiga_codice.h"
#include "amiga_files.h"

extern int (*g_amiga_filtro_salto)(int pressed, int up, int *dir);
extern int (*g_amiga_in_gioco)(void);
extern int g_amiga_giu_premuto;
extern int g_amiga_inglese;
extern uint64_t g_os_quadri;
#define T(it, en) (g_amiga_inglese ? (en) : (it))

enum { MOVE_STAND = 0, MOVE_RUN = 1, MOVE_AIR = 2, MOVE_GRIP = 3, MOVE_SKID = 7, MOVE_TUMBLE = 11, MOVE_FLIP = 12 };
#define X_FORCE(v) ((v)->zool_move + 0x60)
#define ZOOL_X(v)  ((v)->zool_move + 0x74)
#define ZOOL_Y(v)  ((v)->zool_move + 0x76)
#define JOYPOS(v)  ((v)->zool_move + 0x90)

static int s_no_inertia;

static int move_of(const z2_vars_t *v) { return m68k_read16(v->zool_move); }
static int gripping(const z2_vars_t *v) { return move_of(v) == MOVE_GRIP; }
/* in the air by a jump or a fall (11 TUMBLE = the energy ball, 12 FLIP: moved by the game's own forces, not air) */
static int in_air(const z2_vars_t *v) { return move_of(v) == MOVE_AIR; }
static int away(const z2_vars_t *v) { return m68k_read8(v->zool_face) ? -1 : 1; }

/* 0 free, 1 jumping, 2 waiting for the release, 3 pressed in the air: waiting for a wall */
static int s_state;
static int risen;                           /* the jump of this press has started (Zool rose) */
/* the push away from a wall (-1 left, 1 right): also after a short press, until Zool is 16 pixels away or 12
 * frames have passed; s_wall_jump: a jump off a wall is in the air (no inertia leaves its momentum alone) */
static int s_via, s_via_x0, s_via_frames, s_wall_jump;

static int jump_filter_(int pressed, int up, int *dir) {
    static int y_prev, wait, latch;
    const z2_vars_t *v = z2_vars();
    if (!v || !z2_in_level()) { s_state = 0; s_via = 0; s_wall_jump = 0; return 0; }   /* menus: d-pad only */
    int grip = gripping(v);
    int y = (int16_t)m68k_read16(ZOOL_Y(v)), x = (int16_t)m68k_read16(ZOOL_X(v));
    if (s_wall_jump && !in_air(v) && !(grip && s_via)) s_wall_jump = 0;   /* landed or gripping again */
    if (s_via && (abs(x - s_via_x0) >= 16 || ++s_via_frames > 12)) s_via = 0;   /* off the wall: the player steers */
    if (s_via) *dir = s_via;
    /* on a wall only the down-away diagonal lets go: away alone does nothing and the up-away diagonal climbs
     * (the runner drops the away direction: 2 = wall on the right, left removed; -2 = on the left, right removed);
     * jumping off is the Jump button's */
    else if (grip && (up || !g_amiga_giu_premuto)) *dir = -2 * away(v);
    if (!pressed) {
        /* a press stays held until its jump starts (at most 20 frames): on a slippery slope the game jumps only
         * after up has been held for a while (ZOOL_SLIDE, SLIPPY_CNT), a short tap did nothing; once Zool rises
         * the button decides again (a tap still gives the short jump).  Not on a wall, where up climbs. */
        if (!(s_state == 1 && !risen && !grip && ++latch <= 20)) { s_state = 0; return 0; }
    }
    if (s_state == 3) {                                 /* pressed shortly before gripping a wall */
        if (!in_air(v) && !grip) { s_state = 2; return 0; }   /* landed: it does not count */
        if (!grip) { if (++wait > 20) s_state = 2; return 0; }
        s_state = 0;
    }
    if (s_state == 0) {
        if (in_air(v) && !grip) { s_state = 3; wait = 0; return 0; }   /* in the air: only for a wall */
        s_state = 1; risen = 0; y_prev = y; latch = 0;
        if (grip) { s_via = away(v); s_via_x0 = x; s_via_frames = 0; s_wall_jump = 1; *dir = s_via; }
    }
    if (s_state == 1) {
        if (y < y_prev && in_air(v)) risen = 1;         /* rising in the air: the jump has started (sliding up a
                                                           slope on the ground does not count) */
        int falling = y > y_prev;
        y_prev = y;
        if (risen && falling) { s_state = 2; return 0; }   /* falling: no repeated jump at the landing */
        /* landed (on a platform at the top of the rise, before falling): the game would jump again at its next
         * turn (READ_JOY, then ZOOL_STAND/RUN) - landing is at the end of a turn, so switching up off here is in
         * time */
        if (risen && !in_air(v)) { s_state = 2; return 0; }
        return 1;
    }
    return 0;                                           /* 2: until released */
}

/* Z2_LOG_JUMP=1: every frame in a level, on stderr */
static int jump_filter(int pressed, int up, int *dir) {
    int r = jump_filter_(pressed, up, dir);
    static int log = -1;
    if (log < 0) log = getenv("Z2_LOG_JUMP") != NULL;
    const z2_vars_t *v = z2_vars();
    if (log && v && z2_in_level())
        fprintf(stderr, "[jump] press %d up %d -> %d dir %d state %d move %d x %d y %d xf %d f%llu\n", pressed, up, r, *dir,
                s_state, move_of(v), (int16_t)m68k_read16(ZOOL_X(v)), (int16_t)m68k_read16(ZOOL_Y(v)),
                (int16_t)m68k_read16(X_FORCE(v)), (unsigned long long)g_os_quadri);
    return r;
}

/* INIT_JUMP (AGA/aga_cc $14DF2, ECS $8421A, CD32 $15602), as Zool 1's fix: landing (ZOOL_COL, on the map or on a
 * platform object like the paper planes) with up held starts a new jump in the same turn, before the filter can
 * see Zool on the ground.  Called from ZOOL_COL (return address col_ret) while the Jump button's press has already
 * jumped: no jump (the hook's return is the routine's rts), and up stays off until the button is released.
 * Z2_LOG_JUMP=1 logs the calls. */
int z2_controls_hook(uint32_t pc) {
    static const struct { const char *v; uint32_t init_jump, col_ret; } J[] = {
        { "aga", 0x14DF2, 0x10DAA }, { "aga_cc", 0x14DF2, 0x10DAA }, { "ecs", 0x8421A, 0x8023E }, { "cd32", 0x15602, 0x1157C },
    };
    for (int i = 0; i < 4; i++) {
        if (!g_amiga_codice || strcmp(J[i].v, g_amiga_codice->nome) || pc != J[i].init_jump) continue;
        const z2_vars_t *v = z2_vars();
        uint32_t ret = m68k_read32(g_cpu.A[7]) & 0xFFFFFFu;
        int cancel = v && ret == J[i].col_ret && s_state == 1 && risen;
        if (getenv("Z2_LOG_JUMP") && v)
            fprintf(stderr, "[jump] INIT_JUMP ret $%06X move %d y %d state %d%s\n", ret, move_of(v),
                    (int16_t)m68k_read16(ZOOL_Y(v)), s_state, cancel ? " -> cancelled" : "");
        if (!cancel) return 0;
        s_state = 2;
        return 1;
    }
    return 0;
}

/* "in the level" for the runner: the d-pad's up is off (it would jump) - but not on a wall, where it climbs */
static int up_is_jump(void) {
    const z2_vars_t *v = z2_vars();
    return v && z2_in_level() && !gripping(v);
}

/* after every frame: no inertia */
void z2_controls_frame(void) {
    const z2_vars_t *v = z2_vars();
    if (!s_no_inertia || !v || !z2_in_level()) return;
    static int prev = -1, air_own;
    int m = move_of(v);
    /* the air counts only when Zool left the ground himself (standing, running, skidding): flips, the energy ball,
     * walls and the game's launches keep their forces */
    if (m == MOVE_AIR && prev != MOVE_AIR) air_own = prev == MOVE_STAND || prev == MOVE_RUN || prev == MOVE_SKID;
    prev = m;
    if (m != MOVE_STAND && m != MOVE_RUN && m != MOVE_SKID && !(m == MOVE_AIR && air_own)) return;
    if (s_wall_jump && in_air(v)) return;               /* a jump off a wall keeps its push */
    if (m68k_read8(JOYPOS(v)) & 0x0C) return;           /* left or right held */
    m68k_write16(X_FORCE(v), 0);
}

/* ------------------------------------------------------------ option */

static void load(void) {
    FILE *f = fopen(amiga_file("config", "controls.ini"), "r");
    if (!f) return;
    char r[128];
    int x;
    while (fgets(r, sizeof r, f))
        if (sscanf(r, "no_inertia=%d", &x) == 1) s_no_inertia = x != 0;
    fclose(f);
}
static void save(void) {
    FILE *f = fopen(amiga_file("config", "controls.ini"), "w");
    if (!f) return;
    fprintf(f, "no_inertia=%d\n", s_no_inertia);
    fclose(f);
}
/* the INERTIA row of the game's OPTIONS screen (game/z2_options.c) */
int z2_inertia_on(void) { return !s_no_inertia; }
void z2_inertia_toggle(void) { s_no_inertia = !s_no_inertia; save(); }

void z2_controls_start(void) {
    g_amiga_filtro_salto = jump_filter;
    g_amiga_in_gioco = up_is_jump;
    load();
    if (getenv("Z2_NO_INERTIA")) s_no_inertia = atoi(getenv("Z2_NO_INERTIA")) != 0;
}
