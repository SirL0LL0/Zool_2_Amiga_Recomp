/* z2_wide.c - real 16:9 for Zool 2: 48 more pixels of the level on each side (416 x 256 instead of 320 x 256).
 *
 * The scroll engine (CD32 symbols: SCROLL_BUFF, SCRO, DUMP_ROW, DUMP_COL, SCRO_NOW, CALC_SPR...):
 *   - three buffers (A and B shown in turn, C the clean background that UNDRAW copies back under the objects), each
 *     4 interleaved bitplanes: a line is 4 plane-lines of 48 bytes ($C0), 272 lines in a ring ($CC00 bytes; YSCRO
 *     is the ring offset of the top line, the copper re-points the planes at the wrap: RESET_PTRS / RESET_POS);
 *   - horizontally the buffer slides in memory: BUFF_TOP moves 2 bytes every 16 pixels, so map column m always
 *     lives at word m of a line; the three buffers are $CC10 apart and slide together;
 *   - a line holds columns 0..20 (DUMP_ROW, 21 tiles) and 3 spare words, which are also the 48-pixel clip margin of
 *     the objects (drawn from BUFF_PTR - 6); tiles are 16 x 16, 4 planes, 128 bytes, blitted one word wide.
 * In 16:9 a plane-line is 60 bytes ($F0 a line, $FF00 a buffer, $FF10 apart): columns -3..23 are drawn (the
 * columns left of 0 fall in the tail of the plane-line before), the display fetches from 6 bytes before the plane
 * pointers (runner: g_amiga_largo, g_amiga_riga_larga) and the objects start from BUFF_PTR - 12.
 *
 * The width constants are immediates of the game's instructions, read from memory by the generated C (listed in
 * game/immediates_<v>.txt) and rewritten here; DUMP_ROW and DUMP_COL are done in C in 16:9 (27 tiles, the side
 * columns, the map edges repeating the border column).  The layout changes (both ways, also while playing) only at
 * the start of SCROLL_BUFF (to 16:9) or of SCROLL_BUFF / UNDRAW / DUMPSPRITE (back to 4:3, when the game list is not
 * on screen): the buffers are moved to their new places, redrawn whole from the map, and the objects' restore lists
 * are dropped (the objects are drawn again by the game). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "genesis_runtime.h"
#include "amiga_codice.h"
#include "amiga_hw.h"
#include "amiga_stato.h"

#define WIDE_PX 48                       /* more pixels on each side */
extern uint64_t g_os_quadri;

extern int g_amiga_largo;
extern int (*g_amiga_riga_larga)(int riga);
extern int g_amiga_mod_largo[2];
extern int g_amiga_formato_largo, g_amiga_formato_possibile;
uint16_t amiga_hw_registro(uint32_t off);

typedef struct { uint32_t a; uint8_t n; uint32_t narrow, wide; } wconst_t;

typedef struct {
    const wconst_t *consts; int n_consts;
    uint32_t game_list, cop_loc;          /* the game's copper list, COP_LOC (the list installed at each VBlank; 0 = the
                                             game writes COP1LC itself) */
    int first_line;                       /* first display line of the playfield (under the top panel) */
    /* variables */
    uint32_t v_tiles, v_current_map, v_map_width, v_para_width, v_andyframe, v_spr_cnt[2];   /* para 0: single playfield */
    uint32_t v_mainguy;                   /* MAINGUY_ON: Zool is in the level (not on title screens using the game list) */
    uint32_t v_work;                      /* BUFF_TOP: the working copy (5 longs: TOP, PTR, MAP_PTR, MAP_LINE, YSCRO..) */
    uint32_t v_buf[3];                    /* BUFF_TOP_A/B/C (same layout) */
    uint32_t start[2][3];                 /* buffer starts, 4:3 and 16:9 */
    /* routines */
    uint32_t r_dump_row, r_dump_col, r_scroll_buff, r_undraw, r_dumpsprite;
    uint32_t h_origin[7];                 /* instructions after the objects' "-6": one more -6 in 16:9 */
    uint8_t h_origin_reg[7];              /* register: 8 + n = An */
    struct { uint32_t pc; uint8_t reg; int32_t delta; } h_extra[4];   /* other register fixes in 16:9 (pc 0 = none) */
} wide_version_t;

/* AGA, original release */
static const wconst_t CONSTS_AGA[] = {
    /* a line of the buffer: 4 x 48 = $C0 -> 4 x 60 = $F0 (mulu/muls #$C0) */
    { 0x1B620, 2, 0xC0, 0xF0 }, { 0x1B68E, 2, 0xC0, 0xF0 }, { 0x1B6C8, 2, 0xC0, 0xF0 }, { 0x1B72A, 2, 0xC0, 0xF0 },
    { 0x1B794, 2, 0xC0, 0xF0 }, { 0x1B802, 2, 0xC0, 0xF0 }, { 0x1C2E4, 2, 0xC0, 0xF0 }, { 0x1C3C2, 2, 0xC0, 0xF0 },
    { 0x1C4C8, 2, 0xC0, 0xF0 }, { 0x1C54C, 2, 0xC0, 0xF0 }, { 0x1366E, 2, 0xC0, 0xF0 },
    /* a buffer: 272 lines, $CC00 -> $FF00 (adda/suba/addi/subi) */
    { 0x1B426, 4, 0xCC00, 0xFF00 }, { 0x1B5D0, 4, 0xCC00, 0xFF00 }, { 0x1C3E6, 4, 0xCC00, 0xFF00 },
    { 0x1B634, 4, 0xCC00, 0xFF00 }, { 0x1B6DC, 4, 0xCC00, 0xFF00 },
    /* the next plane in the copper pointers and the ring reset pointers (SCRO_NOW, SCRO_NOW3): $30 -> $3C */
    { 0x1B82C, 4, 0x30, 0x3C }, { 0x1B854, 4, 0x30, 0x3C }, { 0x1B8D6, 4, 0x30, 0x3C }, { 0x1B8FE, 4, 0x30, 0x3C },
    /* tile blits, destination modulo 48 - 2 -> 60 - 2 (DUMP_ROW, DUMP_COL, DUMP_FTILE) */
    { 0x1B4A0, 2, 0x2E, 0x3A }, { 0x1B568, 2, 0x2E, 0x3A }, { 0x13754, 2, 0x2E, 0x3A },
    /* objects: modulos from the plane-line ($30 - width), origin 48 px further left (x + $40 -> + $70) and the
     * right limit of the start (24 words -> 30) */
    { 0x1C2FA, 2, 0x30, 0x3C }, { 0x1C3EC, 2, 0x30, 0x3C }, { 0x1C0AE, 2, 0x40, 0x70 }, { 0x1C0BC, 2, 0x180, 0x1E0 },
    /* objects drawn only when on screen (screen x = x - XPOS, 0..320 in 4:3): 48 px more on each side.  Hearts
     * (DRAW_HEART), tokens (DRAW_TOKENS), Zool's shots (DRAW_SHOTS, which also end off screen), PRO_BADETS; the
     * animated tiles (DRAW_FTILE) only on the right (their address is computed from x - 16 >= 0) */
    { 0x12A0A, 2, 0xFFF0, 0xFFC0 }, { 0x12A12, 2, 0x140, 0x170 }, { 0x1326A, 2, 0xFFD0, 0xFFA0 },
    { 0x13272, 2, 0x170, 0x1A0 }, { 0x15556, 2, 0xFFF0, 0xFFC0 }, { 0x1555E, 2, 0x140, 0x170 },
    { 0x21888, 2, 0xFFF0, 0xFFC0 }, { 0x21890, 2, 0x140, 0x170 }, { 0x13650, 2, 0x150, 0x180 },
    /* buffer starts (INIT_SCRO, INIT_SCRNS): B and C $FF10 apart instead of $CC10 */
    { 0x1F292, 4, 0x169540, 0x16C840 }, { 0x1F29C, 4, 0x169540, 0x16C840 }, { 0x1F3BA, 4, 0x169540, 0x16C840 },
    { 0x1F2C4, 4, 0x176150, 0x17C750 }, { 0x1F2CE, 4, 0x176150, 0x17C750 },
};

static const wide_version_t WIDE_AGA = {
    CONSTS_AGA, (int)(sizeof CONSTS_AGA / sizeof CONSTS_AGA[0]),
    0x5F17A, 0x1F478, 0x3A,
    0x37C28, 0x37C2C, 0x37C54, 0x60D18, 0x37C64, { 0x35D64, 0x35D66 },
    0x3637D, 0x37C66, { 0x37C7A, 0x37C8E, 0x37CA2 },
    { { 0x15C930, 0x169540, 0x176150 }, { 0x15C930, 0x16C840, 0x17C750 } },
    0x1B458, 0x1B516, 0x1B2EC, 0x1C628, 0x1C096,
    { 0x1C2E2, 0x1C3C0, 0x1C3DE, 0x1C4C2, 0x1C4DC, 0x1C546, 0x1C560 },
    { 8 + 0, 8 + 0, 8 + 5, 8 + 3, 8 + 0, 8 + 3, 8 + 0 },
};


/* CD32: the same constants (tools/find_equivalent.py from the AGA listing; PCALC_BOT/CALC_BOT by hand).  The 16:9
 * buffers do not fit after the 4:3 ones (the CD32's last hunk is at $180000): all three go to $1B0010 (the AllocMem
 * area, where the game takes only a few small blocks at start-up), so buffer A's start changes too. */
static const wconst_t CONSTS_CD32[] = {
    { 0x1BF6A, 2, 0xC0, 0xF0 }, { 0x1BFD8, 2, 0xC0, 0xF0 }, { 0x1C012, 2, 0xC0, 0xF0 }, { 0x1C074, 2, 0xC0, 0xF0 },
    { 0x1C0DE, 2, 0xC0, 0xF0 }, { 0x1C14C, 2, 0xC0, 0xF0 }, { 0x1CC2E, 2, 0xC0, 0xF0 }, { 0x1CD0C, 2, 0xC0, 0xF0 },
    { 0x1CE10, 2, 0xC0, 0xF0 }, { 0x1CE90, 2, 0xC0, 0xF0 }, { 0x13E94, 2, 0xC0, 0xF0 },
    { 0x1BD70, 4, 0xCC00, 0xFF00 }, { 0x1BF1A, 4, 0xCC00, 0xFF00 }, { 0x1CD30, 4, 0xCC00, 0xFF00 },
    { 0x1BF7E, 4, 0xCC00, 0xFF00 }, { 0x1C026, 4, 0xCC00, 0xFF00 },
    { 0x1C176, 4, 0x30, 0x3C }, { 0x1C19E, 4, 0x30, 0x3C }, { 0x1C220, 4, 0x30, 0x3C }, { 0x1C248, 4, 0x30, 0x3C },
    { 0x1BDEA, 2, 0x2E, 0x3A }, { 0x1BEB2, 2, 0x2E, 0x3A }, { 0x13F7A, 2, 0x2E, 0x3A },
    { 0x1CC44, 2, 0x30, 0x3C }, { 0x1CD36, 2, 0x30, 0x3C }, { 0x1C9F8, 2, 0x40, 0x70 }, { 0x1CA06, 2, 0x180, 0x1E0 },
    { 0x1322C, 2, 0xFFF0, 0xFFC0 }, { 0x13234, 2, 0x140, 0x170 }, { 0x13A8E, 2, 0xFFD0, 0xFFA0 },
    { 0x13A96, 2, 0x170, 0x1A0 }, { 0x15D7C, 2, 0xFFF0, 0xFFC0 }, { 0x15D84, 2, 0x140, 0x170 },
    { 0x22678, 2, 0xFFF0, 0xFFC0 }, { 0x22680, 2, 0x140, 0x170 }, { 0x13E76, 2, 0x150, 0x180 },
    /* buffer starts: INIT_SCRO, INIT_SCRNS, and the cheat that resets the working copy to buffer A */
    { 0x1FFBE, 4, 0x158930, 0x1B0010 }, { 0x1FFC8, 4, 0x158930, 0x1B0010 }, { 0x2012E, 4, 0x158930, 0x1B0010 },
    { 0x116D2, 4, 0x158930, 0x1B0010 }, { 0x116DC, 4, 0x158930, 0x1B0010 },
    { 0x20008, 4, 0x165540, 0x1BFF20 }, { 0x20012, 4, 0x165540, 0x1BFF20 }, { 0x20138, 4, 0x165540, 0x1BFF20 },
    { 0x2003A, 4, 0x172150, 0x1CFE30 }, { 0x20044, 4, 0x172150, 0x1CFE30 },
};

static const wide_version_t WIDE_CD32 = {
    CONSTS_CD32, (int)(sizeof CONSTS_CD32 / sizeof CONSTS_CD32[0]),
    0x59062, 0x201F4, 0x3A,
    0x31000, 0x31004, 0x3102C, 0x5AC64, 0x3103C, { 0x2F0EC, 0x2F0EE },
    0x2F755, 0x3103E, { 0x31052, 0x31066, 0x3107A },
    { { 0x158930, 0x165540, 0x172150 }, { 0x1B0010, 0x1BFF20, 0x1CFE30 } },
    0x1BDA2, 0x1BE60, 0x1BC36, 0x1CF6A, 0x1C9E0,
    { 0x1CC2C, 0x1CD0A, 0x1CD28, 0x1CE0A, 0x1CE22, 0x1CE8A, 0x1CEA2 },
    { 8 + 0, 8 + 0, 8 + 5, 8 + 3, 8 + 0, 8 + 3, 8 + 0 },
};

/* ECS (1 MB image): the same engine at other addresses (tools/find_equivalent.py, CALC_BOT/PCALC_BOT by hand); a
 * single playfield of 4 planes (both modulos are the playfield's), the game list at $800 written straight into
 * COP1LC (no COP_LOC).  The 4:3 buffers are under the game ($58B40...); in 16:9 they go above 1 MB (the program gives
 * the ECS version 2 MB of memory; the game itself only knows 1 MB). */
static const wconst_t CONSTS_ECS[] = {
    { 0x8A938, 2, 0xC0, 0xF0 }, { 0x8A9A6, 2, 0xC0, 0xF0 }, { 0x8A9E2, 2, 0xC0, 0xF0 }, { 0x8AA44, 2, 0xC0, 0xF0 },
    { 0x8AAB0, 2, 0xC0, 0xF0 }, { 0x8AB20, 2, 0xC0, 0xF0 }, { 0x8B7F0, 2, 0xC0, 0xF0 }, { 0x8B8C4, 2, 0xC0, 0xF0 },
    { 0x8B9B6, 2, 0xC0, 0xF0 }, { 0x8BA36, 2, 0xC0, 0xF0 }, { 0x82B5C, 2, 0xC0, 0xF0 },
    { 0x8A7B0, 4, 0xCC00, 0xFF00 }, { 0x8A8E6, 4, 0xCC00, 0xFF00 }, { 0x8B8E8, 4, 0xCC00, 0xFF00 },
    { 0x8A94C, 4, 0xCC00, 0xFF00 }, { 0x8A9F6, 4, 0xCC00, 0xFF00 },
    { 0x8AB54, 4, 0x30, 0x3C }, { 0x8AB86, 4, 0x30, 0x3C },
    { 0x8A7F4, 2, 0x2E, 0x3A }, { 0x8A882, 2, 0x2E, 0x3A }, { 0x82C0C, 2, 0x2E, 0x3A },
    { 0x8B806, 2, 0x30, 0x3C }, { 0x8B8EE, 2, 0x30, 0x3C }, { 0x8B5F4, 2, 0x40, 0x70 }, { 0x8B602, 2, 0x180, 0x1E0 },
    { 0x81EB2, 2, 0xFFF0, 0xFFC0 }, { 0x81EBA, 2, 0x140, 0x170 }, { 0x82744, 2, 0xFFD0, 0xFFA0 },
    { 0x8274C, 2, 0x170, 0x1A0 }, { 0x84998, 2, 0xFFF0, 0xFFC0 }, { 0x849A0, 2, 0x140, 0x170 },
    { 0x908FC, 2, 0xFFF0, 0xFFC0 }, { 0x90904, 2, 0x140, 0x170 }, { 0x82B3E, 2, 0x150, 0x180 },
    { 0x8E390, 4, 0x58B40, 0x100010 }, { 0x8E39A, 4, 0x58B40, 0x100010 }, { 0x8E4EE, 4, 0x58B40, 0x100010 },
    { 0x8037C, 4, 0x58B40, 0x100010 }, { 0x80386, 4, 0x58B40, 0x100010 },
    { 0x8E3DA, 4, 0x65748, 0x10FF20 }, { 0x8E3E4, 4, 0x65748, 0x10FF20 }, { 0x8E4F8, 4, 0x65748, 0x10FF20 },
    { 0x8E40C, 4, 0x72350, 0x11FE30 }, { 0x8E416, 4, 0x72350, 0x11FE30 },
    /* the objects are blitted one plane at a time: modulo = D5 + ($C0 - $30) */
    { 0x8BC44, 2, 0x90, 0xB4 },
};

static const wide_version_t WIDE_ECS = {
    CONSTS_ECS, (int)(sizeof CONSTS_ECS / sizeof CONSTS_ECS[0]),
    0x800, 0, 0x2C,
    0x9F0CE, 0x9F0D2, 0x9F0E6, 0, 0x9F0F6, { 0x9D20A, 0x9D20C },
    0x9D823, 0x9F0F8, { 0x9F10C, 0x9F120, 0x9F134 },
    { { 0x58B40, 0x65748, 0x72350 }, { 0x100010, 0x10FF20, 0x11FE30 } },
    0x8A7E2, 0x8A866, 0x8A676, 0x8BB10, 0x8B5DC,
    { 0x8B7EE, 0x8B8C2, 0x8B8E0, 0x8B9B0, 0x8B9CA, 0x8BA30, 0x8BA4A },
    { 8 + 0, 8 + 0, 8 + 5, 8 + 3, 8 + 0, 8 + 3, 8 + 0 },
    /* the next plane: lea ($30,A0),A0 (3 times), back to the first: lea (-$90,A0),A0 */
    { { 0x8BC96, 8 + 0, 12 }, { 0x8BCE4, 8 + 0, 12 }, { 0x8BD32, 8 + 0, 12 }, { 0x8BD80, 8 + 0, -36 } },
};

static const wide_version_t *WV(void) {
    /* the Commodore Combat release: the engine and the data are at the same addresses (its changes are further on) */
    if (g_amiga_codice && (!strcmp(g_amiga_codice->nome, "aga") || !strcmp(g_amiga_codice->nome, "aga_cc"))) return &WIDE_AGA;
    if (g_amiga_codice && !strcmp(g_amiga_codice->nome, "cd32")) return &WIDE_CD32;
    if (g_amiga_codice && !strcmp(g_amiga_codice->nome, "ecs")) return &WIDE_ECS;
    return NULL;
}

static int s_wide;                        /* the layout of the buffers now */
static int s_log = -1;

/* buffer geometry of a layout */
static uint32_t plane_line(int wide) { return wide ? 60u : 48u; }
static uint32_t line_size(int wide) { return 4u * plane_line(wide); }
#define RING_LINES 272u

static void write_n(uint32_t a, int n, uint32_t v) {
    if (n == 2) m68k_write16(a, (uint16_t)v); else m68k_write32(a, v);
}
static uint32_t read_n(uint32_t a, int n) { return n == 2 ? m68k_read16(a) : m68k_read32(a); }

/* checks that the image has the 4:3 values (the addresses are right) */
int z2_wide_check(void) {
    const wide_version_t *V = WV();
    if (!V) return 0;
    for (int i = 0; i < V->n_consts; i++)
        if (read_n(V->consts[i].a, V->consts[i].n) != V->consts[i].narrow) {
            fprintf(stderr, "[wide] $%06X is %X, not %X: no 16:9\n", V->consts[i].a, read_n(V->consts[i].a, V->consts[i].n),
                    V->consts[i].narrow);
            return 0;
        }
    return 1;
}

/* ------------------------------------------------------------ tiles */

/* the map: words of tile numbers, MAP_WIDTH per row, from CURRENT_MAP + 8 */
static uint32_t map_base(void) { return m68k_read32(WV()->v_current_map) + 8u; }
static uint32_t map_width(void) { return m68k_read16(WV()->v_map_width); }

/* a tile at a map pointer, with column c of the screen (relative to the column of `p`) clamped to the map */
static uint32_t map_tile(uint32_t p, long c) {
    uint32_t w = map_width();
    if (!w) return 0;
    long off = (long)(p - map_base()) / 2, col = off % (long)w, row = off / (long)w;
    long mc = col + c;
    if (mc < 0) mc = 0;
    if (mc >= (long)w) mc = (long)w - 1;
    return m68k_read16(map_base() + (uint32_t)((row * (long)w + mc) * 2));
}

/* a 16 x 16 tile (4 interleaved planes) at dst, plane-line pl */
static void draw_tile(uint32_t dst, uint32_t tile, uint32_t pl) {
    uint32_t src = m68k_read32(WV()->v_tiles) + (tile << 7);
    for (uint32_t k = 0; k < 64; k++) m68k_write16(dst + k * pl, m68k_read16(src + 2 * k));
}

/* DUMP_ROW in 16:9: A0 = map pointer of column 0, A1 = buffer at column 0 of the row's first line */
static void dump_row(void) {
    uint32_t a0 = g_cpu.A[0], a1 = g_cpu.A[1];
    for (long c = -3; c <= 23; c++) draw_tile(a1 + (uint32_t)(c * 2), map_tile(a0, c), plane_line(1));
    g_cpu.A[0] = a0 + 42; g_cpu.A[1] = a1 + 42;
    g_cpu.D[7] = (g_cpu.D[7] & 0xFFFF0000u) | 0xFFFFu;
}

/* DUMP_COL in 16:9: A0 = map pointer, A1 = buffer at the top tile of the column (column 0: the game scrolled
 * right, the new column is -3; column 20: it scrolled left, the new one is 23).  The ring wraps every 272 lines. */
static void dump_col(void) {
    const wide_version_t *V = WV();
    uint32_t top = m68k_read32(V->v_work), ls = line_size(1);
    uint32_t a0 = g_cpu.A[0], off = g_cpu.A[1] - top;
    uint32_t line = off / ls, col = (off % ls) / 2;
    long c = col == 0 ? -3 : (long)col + 3;
    long dm = c - (long)col;                              /* map columns from a0 */
    for (uint32_t r = 0; r < 17; r++) {
        uint32_t l = (line + 16u * r) % RING_LINES;
        draw_tile(top + l * ls + (uint32_t)(c * 2), map_tile(a0 + r * 2u * map_width(), dm), plane_line(1));
    }
    g_cpu.A[0] = a0 + 17u * 2u * map_width();
    g_cpu.D[7] = (g_cpu.D[7] & 0xFFFF0000u) | 0xFFFFu;
}

/* the whole screen of one buffer (5 longs at v: TOP, PTR, MAP_PTR, MAP_LINE, YSCRO.w...) in a layout */
static void redraw_buffer(uint32_t v, int wide) {
    uint32_t top = m68k_read32(v), p = m68k_read32(v + 8);
    uint32_t y = m68k_read16(v + 14) & 0xFFF0u, ls = line_size(wide);
    long c0 = wide ? -3 : 0, c1 = wide ? 23 : 20;
    for (uint32_t r = 0; r < 17; r++) {
        uint32_t l = (y + 16u * r) % RING_LINES;
        for (long c = c0; c <= c1; c++)
            draw_tile(top + l * ls + (uint32_t)(c * 2), map_tile(p + r * 2u * map_width(), c), plane_line(wide));
    }
}

/* ------------------------------------------------------------ changing layout */

static void write_consts(int wide) {
    const wide_version_t *V = WV();
    for (int i = 0; i < V->n_consts; i++) write_n(V->consts[i].a, V->consts[i].n, wide ? V->consts[i].wide : V->consts[i].narrow);
}

/* a buffer's 5 longs moved to the layout `wide`: TOP by the start difference, PTR = TOP + YSCRO lines */
static void move_buffer(uint32_t v, int i, int wide) {
    const wide_version_t *V = WV();
    uint32_t top = m68k_read32(v) - V->start[!wide][i] + V->start[wide][i];
    uint32_t y = m68k_read16(v + 14);
    m68k_write32(v, top);
    m68k_write32(v + 4, top + y * line_size(wide));
}

static void change_layout(int wide) {
    const wide_version_t *V = WV();
    if (s_log < 0) s_log = getenv("Z2_LOG_WIDE") != NULL;
    /* which buffer the working copy is: SCROLL_x copies it back to its buffer */
    uint32_t work_top = m68k_read32(V->v_work);
    int work = -1;
    for (int i = 0; i < 3 && work < 0; i++) if (m68k_read32(V->v_buf[i]) == work_top) work = i;
    write_consts(wide);
    for (int i = 0; i < 3; i++) move_buffer(V->v_buf[i], i, wide);
    if (work >= 0) move_buffer(V->v_work, work, wide);
    s_wide = wide;
    for (int i = 0; i < 3; i++) redraw_buffer(V->v_buf[i], wide);
    m68k_write16(V->v_spr_cnt[0], 0);                    /* the objects' restores have the old layout */
    m68k_write16(V->v_spr_cnt[1], 0);
    if (s_log) fprintf(stderr, "[wide] f%llu layout %s (working copy = buffer %d)\n", (unsigned long long)g_os_quadri,
                       wide ? "16:9" : "4:3", work);
}

static uint32_t cop1lc(void) { return (uint32_t)amiga_hw_registro(0x80) << 16 | amiga_hw_registro(0x82); }

static int game_list_on(void) {
    const wide_version_t *V = WV();
    return (V->cop_loc ? m68k_read32(V->cop_loc) : cop1lc()) == V->game_list;
}

/* The bonus stage (the brick game): a fixed screen whose own routines draw and hit the bricks with the 4:3 layout,
 * so it stays 4:3 (in 16:9 the bricks broke half on one side, half on the other).  BONUS_CS (CD32 symbols, set by
 * INIT_BONUS, cleared when the bonus ends): AGA/aga_cc $22820, CD32 $2363E; the ECS has none: its bonus loop is
 * hooked (MAIN_BON's call $91A5A sets s_ecs_bonus, the end $91AA6 clears it). */
static int s_ecs_bonus;
static int on_bonus(void) {
    const char *v = g_amiga_codice ? g_amiga_codice->nome : "";
    if (!strcmp(v, "aga") || !strcmp(v, "aga_cc")) return m68k_read8(0x22820) != 0;
    if (!strcmp(v, "cd32")) return m68k_read8(0x2363E) != 0;
    if (!strcmp(v, "ecs")) return s_ecs_bonus;
    return 0;
}

int z2_in_bonus(void) { return on_bonus(); }

/* END_SEQ (the game is finished, CD32 symbols): MAINGUY_ON stays set through the end picture into the title screen,
 * which uses the game's copper list too (ECS: the title went 16:9, garbage); 4:3 from there until the next stage.
 * AGA/aga_cc $23A94, CD32 $2492C, ECS $92C66. */
static int s_ended;
static uint32_t end_seq_pc(void) {
    const char *v = g_amiga_codice ? g_amiga_codice->nome : "";
    if (!strcmp(v, "aga") || !strcmp(v, "aga_cc")) return 0x23A94;
    if (!strcmp(v, "cd32")) return 0x2492C;
    if (!strcmp(v, "ecs")) return 0x92C66;
    return 0;
}

static int wanted(void) {
    return g_amiga_formato_possibile && g_amiga_formato_largo && game_list_on() && !on_bonus() && !s_ended;
}

/* ------------------------------------------------------------ hooks */

/* NEXT_STAGE (the stage screen before every stage: it clears the screens, sets them up again with INIT_SCRNS and
 * draws the picture in them): back to 4:3 first, or the picture is drawn with the 16:9 constants into the moved
 * buffers and then overwritten by the level redrawn from the map at the next layout change */
static uint32_t next_stage_pc(void) {
    const char *v = g_amiga_codice ? g_amiga_codice->nome : "";
    if (!strcmp(v, "aga") || !strcmp(v, "aga_cc")) return 0x24294;
    if (!strcmp(v, "cd32")) return 0x251D6;
    if (!strcmp(v, "ecs")) return 0x934C2;
    return 0;
}

int z2_wide_hook(uint32_t pc) {
    const wide_version_t *V = WV();
    if (!V || !g_amiga_formato_possibile) return 0;
    if (pc == V->r_scroll_buff) {
        /* 16:9 only once Zool is in the level (the ECS title screen uses the game's copper list too); back to 4:3
         * when the list changes, not when Zool dies (MAINGUY_ON is cleared then) */
        if (!s_wide && wanted() && m68k_read8(V->v_mainguy)) change_layout(1);
        else if (s_wide && !wanted()) change_layout(0);
        return 0;
    }
    if (pc == 0x91A5Au || pc == 0x91AA6u) {
        if (g_amiga_codice && !strcmp(g_amiga_codice->nome, "ecs")) {
            s_ecs_bonus = pc == 0x91A5Au;
            if (s_wide && s_ecs_bonus) change_layout(0);
        }
        return 0;
    }
    if (pc == end_seq_pc()) {
        s_ended = 1;
        if (s_wide) change_layout(0);
        return 0;
    }
    if (pc == next_stage_pc()) {
        s_ecs_bonus = 0;
        s_ended = 0;
        if (s_wide) change_layout(0);
        return 0;
    }
    if (pc == V->r_undraw || pc == V->r_dumpsprite) {
        if (s_wide && !wanted()) change_layout(0);
        return 0;
    }
    if (!s_wide) return 0;
    if (pc == V->r_dump_row) { dump_row(); return 1; }
    if (pc == V->r_dump_col) { dump_col(); return 1; }
    for (int i = 0; i < 7; i++)
        if (pc == V->h_origin[i]) {
            int r = V->h_origin_reg[i];
            if (r >= 8) g_cpu.A[r - 8] -= 6; else g_cpu.D[r] -= 6;
            return 0;
        }
    for (int i = 0; i < 4 && V->h_extra[i].pc; i++)
        if (pc == V->h_extra[i].pc) {
            int r = V->h_extra[i].reg;
            if (r >= 8) g_cpu.A[r - 8] += (uint32_t)V->h_extra[i].delta; else g_cpu.D[r] += (uint32_t)V->h_extra[i].delta;
            return 0;
        }
    return 0;
}

/* savestates: the layout of the buffers (the constants and buffers themselves are in memory) */
void z2_wide_state(amiga_stato_t *st) { AMIGA_STATO_VAR(st, s_wide); s_ended = 0; }   /* saved only in a level */

/* ------------------------------------------------------------ the runner */

static int wide_line(int line) { return line >= WV()->first_line; }

/* every frame: what the display does with the current layout */
void z2_wide_frame(void) {
    const wide_version_t *V = WV();
    if (!V || !g_amiga_formato_possibile) return;
    {   /* Z2_TOGGLE_FORMAT=f1,f2,...: the format setting flips at those frames (tests) */
        static char list[256] = "-";
        if (list[0] == '-') snprintf(list, sizeof list, "%s", getenv("Z2_TOGGLE_FORMAT") ? getenv("Z2_TOGGLE_FORMAT") : "");
        for (const char *q = list; *q;) {
            if (strtoull(q, NULL, 10) == g_os_quadri) g_amiga_formato_largo = !g_amiga_formato_largo;
            q = strchr(q, ',');
            if (!q) break;
            q++;
        }
    }
    if (s_log < 0) s_log = getenv("Z2_LOG_WIDE") != NULL;
    if (s_log > 0) {
        static int pm = -1, pl = -1;
        int m = m68k_read8(V->v_mainguy) != 0, l = game_list_on();
        if (m != pm || l != pl) fprintf(stderr, "[wide] f%llu mainguy %d list %d\n", (unsigned long long)g_os_quadri, m, l);
        pm = m; pl = l;
    }
    int on = s_wide && amiga_hw_cop1lc_quadro() == V->game_list;   /* the list this frame shows */
    g_amiga_largo = on ? WIDE_PX : 0;
    g_amiga_riga_larga = wide_line;
    g_amiga_mod_largo[0] = on ? (int)(line_size(1) - 56u) : -32768;   /* 4 x 60 - the 56 bytes fetched */
    g_amiga_mod_largo[1] = !on ? -32768 : V->v_para_width ? (int)m68k_read16(V->v_para_width) - 56   /* the parallax */
                                                       : (int)(line_size(1) - 56u);   /* single playfield: planes 2, 4 */
}

/* After the frame is drawn: the top panel (bitplanes 320 pixels wide, a magenta texture) widened to the 16:9 picture
 * by mirroring its 8 outer columns on each side (the score sprites start right after), on the panel's lines only (first display line $2C to the game area). */
const uint32_t *amiga_hw_framebuffer(void);
static void wide_panel(void) {
    int L = g_amiga_largo;
    const wide_version_t *V = WV();
    if (!V || L <= 0) return;
    uint32_t *fb = (uint32_t *)amiga_hw_framebuffer();
    for (int y = 0; y < V->first_line - 0x2C; y++) {
        uint32_t *r = fb + (size_t)y * AMIGA_LARGHEZZA;
        if (r[0] != 0xFF000000u || r[L] == 0xFF000000u || r[L + 319] == 0xFF000000u) continue;
        for (int x = 0; x < L; x++) {
            int k = (L - 1 - x) % 16, i = k < 8 ? k : 15 - k;
            r[x] = r[L + i];
            r[L + 320 + x] = r[L + 319 - ((x % 16) < 8 ? x % 16 : 15 - x % 16)];
        }
    }
}

void z2_wide_start(void) {
    extern void (*g_amiga_dopo_il_disegno)(void);
    g_amiga_formato_possibile = z2_wide_check();
    s_wide = 0;
    if (g_amiga_formato_possibile && !getenv("Z2_NO_WIDE_PANEL")) g_amiga_dopo_il_disegno = wide_panel;
}
