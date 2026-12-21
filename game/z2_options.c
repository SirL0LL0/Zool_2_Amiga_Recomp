/* z2_options.c - an INERTIA row in the game's own OPTIONS screen (as Zool 1 has), below the game's rows.
 *
 * OPTIONS_SCR (CD32 symbols): PRO_PNTR moves MARKER_Y with the joystick (up/down wrap) and acts on fire (the last
 * value = START); DRAW_PNTR puts the pointer at row MARKER_Y (START: row 5), y = $50 + 24 x row; DRAW_OPTS writes the
 * values with WRITE_TEXT (A0 = text ending with a negative byte, at XCOORD/YCOORD, 8 pixels a letter); the labels are
 * part of the screen's picture.  The floppy versions have 3 rows (SOUNDS, DIFFICULTY, PLAYERS), the CD32 4 (+ MUSIC
 * TEST); row 3 (row 4 on the CD32) is free, START stays at row 5.  Hooks:
 *   up / down (the subq / addq on MARKER_Y): the new marker with one more row, applied at the fire test that both
 *     reach; fire (the dispatch on MARKER_Y): the new row toggles the inertia (then rts), START is the last value;
 *   DRAW_PNTR (lsl #3,D1): D1 = the row of the marker; DRAW_OPTS (its rts): the label and the value of the new row.
 * The inertia itself: game/z2_controls.c (also in the pause menu). */
#include <stdio.h>
#include <string.h>
#include "genesis_runtime.h"
#include "amiga_codice.h"

int z2_inertia_on(void);
void z2_inertia_toggle(void);

typedef struct {
    const char *version;
    uint32_t up, down, join, fire, pntr_lsl, opts_rts, write_text;
    uint32_t marker, xcoord, ycoord, text;
    int rows;                                   /* the game's rows (START = rows, here rows + 1) */
} opt_version_t;

static const opt_version_t OPTS[] = {
    { "aga",    0x26512, 0x26564, 0x26592, 0x265BC, 0x26652, 0x26734, 0x2675E, 0x311E8, 0x35D68, 0x35D6A, 0x1A1F40, 3 },
    { "aga_cc", 0x26578, 0x265CA, 0x265F8, 0x26622, 0x266B8, 0x2679A, 0x267C4, 0x311E8, 0x35D68, 0x35D6A, 0x1A1F40, 3 },
    { "ecs",    0x95718, 0x9576C, 0x9579C, 0x957C6, 0x9585E, 0x95940, 0x9596A, 0x98724, 0x9D20E, 0x9D210, 0x1FF040, 3 },
    { "cd32",   0x276BE, 0x27710, 0x2773E, 0x27788, 0x27842, 0x2796A, 0x27A50, 0x2A0EE, 0x2F0F0, 0x2F0F2, 0x1A1F40, 4 },
};

static const opt_version_t *OV(void) {
    static const opt_version_t *v;
    static const void *for_code;
    if (for_code != g_amiga_codice) {
        for_code = g_amiga_codice;
        v = NULL;
        for (int i = 0; g_amiga_codice && i < (int)(sizeof OPTS / sizeof OPTS[0]); i++)
            if (!strcmp(OPTS[i].version, g_amiga_codice->nome)) v = &OPTS[i];
    }
    return v;
}

static int s_want = -1;                          /* the marker after up/down, applied at the join */

/* WRITE_TEXT(text) at x, y; the registers are the caller's again afterwards */
static void write_text(const opt_version_t *v, int x, int y, const char *t) {
    uint32_t d[8], a[8];
    memcpy(d, g_cpu.D, sizeof d);
    memcpy(a, g_cpu.A, sizeof a);
    uint16_t sr = g_cpu.SR;
    size_t n = strlen(t);
    for (size_t i = 0; i < n; i++) m68k_write8(v->text + (uint32_t)i, (uint8_t)t[i]);
    m68k_write8(v->text + (uint32_t)n, 0xFF);
    m68k_write16(v->xcoord, (uint16_t)x);
    m68k_write16(v->ycoord, (uint16_t)y);
    g_cpu.A[0] = v->text;
    g_cpu.A[7] -= 4;
    m68k_write32(g_cpu.A[7], 0);
    uint32_t slot = g_cpu.A[7];
    g_amiga_codice->call_by_address(v->write_text);
    if (g_cpu.A[7] == slot) g_cpu.A[7] += 4;
    memcpy(g_cpu.D, d, sizeof d);
    memcpy(g_cpu.A, a, sizeof a);
    g_cpu.SR = sr;
}

int z2_options_hook(uint32_t pc) {
    const opt_version_t *v = OV();
    if (!v) return 0;
    int n = v->rows, start = n + 1;
    int m = (int16_t)m68k_read16(v->marker);
    if (pc == v->up) { s_want = m <= 0 ? start : m - 1; return 0; }
    if (pc == v->down) { s_want = m >= start ? 0 : m + 1; return 0; }
    if (pc == v->join) {
        if (s_want >= 0) m68k_write16(v->marker, (uint16_t)s_want);
        s_want = -1;
        return 0;
    }
    if (pc == v->fire) {
        if (m == n) { z2_inertia_toggle(); return 1; }   /* the new row; rts */
        return 0;                                        /* START (start >= the game's START value) and the others */
    }
    if (pc == v->pntr_lsl) {
        g_cpu.D[1] = (g_cpu.D[1] & 0xFFFF0000u) | (uint16_t)(m == start ? 5 : m);
        return 0;
    }
    if (pc == v->opts_rts) {
        int y = 0x50 + 24 * n;
        write_text(v, 0x30, y, "INERTIA .......");
        write_text(v, 0xC0, y, z2_inertia_on() ? "ON" : "OFF");
        return 0;
    }
    return 0;
}
