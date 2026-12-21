/* z2_sky.c - smooth sky: the colours the game's copper changes in bands (the sky gradient and the background hills,
 * a step every 16 lines in 12 bits) drawn as a 24-bit gradient, one step per line (the idea of the WHDLoad slave's
 * "Enhanced sky"; here it costs nothing: the picture is drawn in 24 bits anyway, so it works on every version).
 *
 * At the start of each picture (runner g_amiga_colori_inizio) the copper list it runs is read: every colour MOVE
 * with the line of its WAIT (COPJMP1/2 followed, AGA banks and LOCT kept).  Two successive values of one colour
 * make a gradient segment when they are 4..40 lines apart and close (each channel within 3 steps of 12 bits): the
 * lines between get the colour interpolated in 24 bits (runner g_amiga_colori_riga, for that line only).  Big
 * changes (palette splits, flashes) stay as they are.  Only in a level; option in the pause menu, saved in
 * config/graphics.ini (Z2_SKY=0/1 in tests). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "genesis_runtime.h"
#include "amiga_hw.h"
#include "amiga_menu.h"
#include "amiga_files.h"
#include "z2_vars.h"

extern void (*g_amiga_colori_inizio)(uint32_t cop1lc);
extern int (*g_amiga_colori_riga)(int riga, int *indice, uint32_t *valore, int max);
extern int g_amiga_aga;
extern int g_amiga_inglese;
#define T(it, en) (g_amiga_inglese ? (en) : (it))

static int s_on;
static uint32_t s_frame;   /* pictures read (seen[] marks the colours already set in this one) */

#define MAX_EV 2048
static struct { int line, idx; uint32_t c; } s_ev[MAX_EV];
static int s_n_ev;
#define MAX_SEG 1024
static struct { int from, to, idx; uint32_t a, b; } s_seg[MAX_SEG];
static int s_n_seg;

static int close_colour(uint32_t a, uint32_t b) {
    for (int sh = 0; sh <= 16; sh += 8) {
        int d = (int)((a >> sh) & 255) - (int)((b >> sh) & 255);
        if (d < -51 || d > 51) return 0;
    }
    return a != b;
}

static void picture_start(uint32_t pc) {
    s_n_ev = s_n_seg = 0;
    if (!s_on || !z2_in_level()) return;
    uint32_t cop1 = pc, cop2 = (uint32_t)amiga_hw_registro(0x84) << 16 | amiga_hw_registro(0x86);
    uint16_t con3 = amiga_hw_registro(0x106);
    static uint32_t pal[256], seen[256];
    s_frame++;
    int line = 0;
    for (int i = 0; i < 6000 && s_n_ev < MAX_EV; i++) {
        uint16_t w1 = m68k_read16(pc), w2 = m68k_read16(pc + 2);
        pc += 4;
        if (w1 & 1) {
            if (w1 == 0xFFFF && w2 == 0xFFFE) break;      /* end of the list */
            if (w2 & 1) continue;                         /* SKIP */
            /* the line it waits for, as the runner's copper does it (amiga_hw.c disegna): past line 255 a small
             * vertical position is in the next 256; a horizontal position from $D4 counts from the next line; a WAIT
             * for a line already passed does not move back */
            int v = w1 >> 8;
            if (line > 255 && v < 0x80) v += 256;
            if ((w1 & 0xFE) >= 0xD4) v++;
            if (v > line) line = v;
            if (line > 312) break;
            continue;
        }
        uint16_t reg = w1 & 0x1FE;
        if (reg == 0x080) cop1 = (cop1 & 0xFFFF) | (uint32_t)w2 << 16;
        else if (reg == 0x082) cop1 = (cop1 & 0xFFFF0000u) | w2;
        else if (reg == 0x084) cop2 = (cop2 & 0xFFFF) | (uint32_t)w2 << 16;
        else if (reg == 0x086) cop2 = (cop2 & 0xFFFF0000u) | w2;
        else if (reg == 0x088) pc = cop1;
        else if (reg == 0x08A) pc = cop2;
        else if (reg == 0x106) con3 = w2;
        else if (reg >= 0x180 && reg < 0x1C0) {
            int n = (reg - 0x180) / 2;
            int idx = g_amiga_aga ? ((con3 >> 13) & 7) * 32 + n : n;
            uint32_t r = (w2 >> 8) & 15, g = (w2 >> 4) & 15, b = w2 & 15, c = pal[idx];
            if (g_amiga_aga && (con3 & 0x0200)) c = (c & 0xF0F0F0u) | r << 16 | g << 8 | b;
            else c = (r * 17) << 16 | (g * 17) << 8 | (b * 17);
            /* the same value written again (the list sets the colours again after line 255): no change, and it would
             * cut the gradient in two at a place that moves with the scroll (one half flat) */
            if (seen[idx] == s_frame && pal[idx] == c) continue;
            seen[idx] = s_frame;
            pal[idx] = c;
            s_ev[s_n_ev].line = line; s_ev[s_n_ev].idx = idx; s_ev[s_n_ev].c = c; s_n_ev++;
        }
    }
    /* segments: successive values of one colour, close and a few lines apart */
    for (int i = 0; i < s_n_ev && s_n_seg < MAX_SEG; i++) {
        for (int j = i + 1; j < s_n_ev; j++) {
            if (s_ev[j].idx != s_ev[i].idx) continue;
            int gap = s_ev[j].line - s_ev[i].line;
            if (gap >= 4 && gap <= 40 && close_colour(s_ev[i].c, s_ev[j].c)) {
                s_seg[s_n_seg].from = s_ev[i].line; s_seg[s_n_seg].to = s_ev[j].line;
                s_seg[s_n_seg].idx = s_ev[i].idx; s_seg[s_n_seg].a = s_ev[i].c; s_seg[s_n_seg].b = s_ev[j].c;
                s_n_seg++;
            }
            break;                                        /* only the next value of this colour */
        }
    }
}

static int line_colours(int riga, int *idx, uint32_t *val, int max) {
    int n = 0;
    {   /* Z2_SKY_CHECK=1 (tests): the colour the copper left on this line must be the segment's start (inside it)
         * or its end (on its last line), else the list was read with other lines than the runner runs it */
        static int chk = -1;
        if (chk < 0) chk = getenv("Z2_SKY_CHECK") != NULL;
        for (int i = 0; chk && i < s_n_seg; i++) {
            if (riga <= s_seg[i].from || riga > s_seg[i].to) continue;
            uint32_t now = amiga_hw_tavolozza(s_seg[i].idx) & 0xFFFFFFu, want = riga < s_seg[i].to ? s_seg[i].a : s_seg[i].b;
            if (now != (want & 0xFFFFFFu))
                fprintf(stderr, "[sky] line %d colour %d: copper %06X, segment %d-%d expects %06X\n", riga, s_seg[i].idx,
                        now, s_seg[i].from, s_seg[i].to, want & 0xFFFFFFu);
        }
    }
    for (int i = 0; i < s_n_seg && n < max; i++) {
        if (riga <= s_seg[i].from || riga > s_seg[i].to) continue;
        /* only where the copper did what the list says (it always should: the list is read as the runner runs it):
         * inside the segment the colour is still its start; on its last line, if the change came later, the end */
        uint32_t now = amiga_hw_tavolozza(s_seg[i].idx) & 0xFFFFFFu;
        if (riga == s_seg[i].to) {
            if (now == (s_seg[i].a & 0xFFFFFFu)) { idx[n] = s_seg[i].idx; val[n] = 0xFF000000u | s_seg[i].b; n++; }
            continue;
        }
        if (now != (s_seg[i].a & 0xFFFFFFu)) continue;
        int t = riga - s_seg[i].from, len = s_seg[i].to - s_seg[i].from;
        uint32_t c = 0xFF000000u;
        for (int sh = 0; sh <= 16; sh += 8) {
            int a = (int)((s_seg[i].a >> sh) & 255), b = (int)((s_seg[i].b >> sh) & 255);
            c |= (uint32_t)(a + (b - a) * t / len) << sh;
        }
        idx[n] = s_seg[i].idx;
        val[n] = c;
        n++;
    }
    return n;
}

/* ------------------------------------------------------------ option */

static void save(void) {
    FILE *f = fopen(amiga_file("config", "graphics.ini"), "w");
    if (f) { fprintf(f, "smooth_sky=%d\n", s_on); fclose(f); }
}
static void l_sky(char *b, size_t n) {
    snprintf(b, n, T("Cielo: %s", "Sky: %s"), s_on ? T("sfumato a 24 bit", "24-bit gradient") : T("originale", "original"));
}
static void a_sky(int d) { (void)d; s_on = !s_on; save(); }
static const amiga_voce_menu_t s_items[] = { { l_sky, a_sky, NULL } };

void z2_sky_start(void) {
    FILE *f = fopen(amiga_file("config", "graphics.ini"), "r");
    if (f) {
        char r[64];
        int x;
        while (fgets(r, sizeof r, f)) if (sscanf(r, "smooth_sky=%d", &x) == 1) s_on = x != 0;
        fclose(f);
    }
    if (getenv("Z2_SKY")) s_on = atoi(getenv("Z2_SKY")) != 0;
    g_amiga_colori_inizio = picture_start;
    g_amiga_colori_riga = line_colours;
    amiga_menu_registra(2, s_items, 1);                  /* with the video options */
}
