/* amiga_hw.c - custom chips, CIA-A and video of an Amiga (OCS/ECS/AGA), as much as the
 * games that take over the machine need.
 *
 * Video: at the frame's end the copper (MOVE and WAIT) is run line by line
 * and the bitplanes produce the pixels in the display window
 * DIWSTRT/DIWSTOP, with the DDFSTRT/DDFSTOP fetch, BPLCON1 scroll and the
 * EHB and HAM modes.
 * Blitter: instant on the write of BLTSIZE (area, fill, lines).
 * Keyboard: one code per frame in CIA-A's serial register, as the
 * Amiga's keyboard controller does, with the PORTS interrupt.
 */
#include "amiga_hw.h"
#include "amiga_debug.h"
#include "amiga_paula.h"
#include "amiga_cia.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "genesis_runtime.h"     /* g_cycle_accumulator: the beam's position */

uint8_t *g_amiga_mem;
uint32_t g_amiga_mem_size;
uint64_t g_amiga_letture_vhpos;     /* diagnostics: reads of VHPOSR */

static uint16_t s_custom[0x100];
static void scrivi_colore(int n, uint16_t v);
/* the copper list of the frame being drawn: COP1LC at the last vertical blank (or at a COPJMP1 from the CPU) */
static uint32_t s_cop1_quadro;
static int s_cop1_valido, s_nel_disegno;
static int cop1_subito(void) {   /* AMIGA_COP1_SUBITO=1 (tests): COP1LC used in the frame it is written, as before */
    static int v = -1;
    if (v < 0) v = getenv("AMIGA_COP1_SUBITO") != NULL;
    return v;
}
uint32_t amiga_hw_cop1lc_quadro(void) {
    return s_cop1_valido && !cop1_subito() ? s_cop1_quadro : (uint32_t)s_custom[0x80 / 2] << 16 | s_custom[0x82 / 2];
}
static void sprite_puntatore(uint32_t reg);
static void sprite_registro(uint32_t off, uint16_t v);
extern int g_amiga_aga;
static uint16_t s_dmacon, s_intena, s_intreq;
static uint32_t s_quadro[AMIGA_LARGHEZZA * AMIGA_ALTEZZA];
uint32_t *g_amiga_marchi, g_amiga_marchio_ora;
int (*g_amiga_osserva_scrittura)(uint32_t a, int blitter);
void (*g_amiga_osserva_blit)(void);
static uint32_t s_marchi_quadro[AMIGA_LARGHEZZA * AMIGA_ALTEZZA];
static uint32_t s_riga_piano0[AMIGA_ALTEZZA];          /* address of the first bitplane at every shown row */
static int s_altezza_visibile = AMIGA_ALTEZZA_GIOCO;   /* rows of the video window (DIWSTRT-DIWSTOP) */
static int s_larghezza_visibile = AMIGA_LARGHEZZA_GIOCO;
static int s_blit_zero = 1;                            /* DMACONR's BZERO */
static unsigned long s_quadri;

static uint8_t s_tasti[64];
static int s_n_tasti;

static int s_fuoco1, s_fuoco2, s_su, s_giu, s_sx, s_dx, s_mx, s_my, s_destro;
static int s_pot_x = 128, s_pot_y = 128;       /* analogue joystick, 0-255 */

static uint16_t leggi_mem16(uint32_t a) {
    a &= 0xFFFFFEu;
    return a + 1 < g_amiga_mem_size ? (uint16_t)(g_amiga_mem[a] << 8 | g_amiga_mem[a + 1]) : 0;
}

/* the current moment in CPU cycles since start: completed frames + position in the frame */
static uint64_t adesso(void) {
    return (uint64_t)s_quadri * AMIGA_CICLI_QUADRO + g_cycle_accumulator / g_amiga_cpu_x;
}

/* ------------------------------------------------------------ blitter */

static uint32_t reg_pt(uint32_t off) {
    return ((uint32_t)s_custom[off / 2] << 16 | s_custom[off / 2 + 1]) & 0xFFFFFEu;
}
static void metti_pt(uint32_t off, uint32_t v) {
    s_custom[off / 2] = (uint16_t)(v >> 16);
    s_custom[off / 2 + 1] = (uint16_t)v;
}
static void scrivi_mem16(uint32_t a, uint16_t v) {
    a &= 0xFFFFFEu;
    if (a + 1 < g_amiga_mem_size) {
        if (g_amiga_osserva_scrittura && g_amiga_osserva_scrittura(a, 1)) return;
        g_amiga_mem[a] = (uint8_t)(v >> 8); g_amiga_mem[a + 1] = (uint8_t)v;
        if (g_amiga_marchi) g_amiga_marchi[a] = g_amiga_marchi[a + 1] = g_amiga_marchio_ora;
    }
}
static uint16_t minterm(uint8_t lf, uint16_t a, uint16_t b, uint16_t c) {
    uint16_t r = 0;
    if (lf & 0x80) r |= a & b & c;
    if (lf & 0x40) r |= a & b & ~c;
    if (lf & 0x20) r |= a & ~b & c;
    if (lf & 0x10) r |= a & ~b & ~c;
    if (lf & 0x08) r |= ~a & b & c;
    if (lf & 0x04) r |= ~a & b & ~c;
    if (lf & 0x02) r |= ~a & ~b & c;
    if (lf & 0x01) r |= ~a & ~b & ~c;
    return r;
}

static void blit_area(uint16_t size) {
    uint16_t con0 = s_custom[0x40 / 2], con1 = s_custom[0x42 / 2];
    uint32_t pa = reg_pt(0x50), pb = reg_pt(0x4C), pc = reg_pt(0x48), pd = reg_pt(0x54);
    int16_t ma = (int16_t)(s_custom[0x64 / 2] & 0xFFFE), mb = (int16_t)(s_custom[0x62 / 2] & 0xFFFE);
    int16_t mc = (int16_t)(s_custom[0x60 / 2] & 0xFFFE), md = (int16_t)(s_custom[0x66 / 2] & 0xFFFE);
    int alto = size >> 6, largo = size & 63;
    int discesa = (con1 & 2) != 0, usa_a = con0 & 0x800, usa_b = con0 & 0x400, usa_c = con0 & 0x200, usa_d = con0 & 0x100;
    int sa = con0 >> 12, sb = con1 >> 12, passo = discesa ? -2 : 2;
    int riempi = discesa && (con1 & 0x18), esclusivo = (con1 & 0x10) != 0;
    uint16_t ad = s_custom[0x74 / 2], bd = s_custom[0x72 / 2], cd = s_custom[0x70 / 2];
    uint16_t a_prima = 0, b_prima = 0;
    uint8_t lf = (uint8_t)con0;
    if (!alto) alto = 1024;
    if (!largo) largo = 64;
    s_blit_zero = 1;
    for (int y = 0; y < alto; y++) {
        int riporto = (con1 & 4) != 0;     /* FCI */
        for (int x = 0; x < largo; x++) {
            if (usa_a) { ad = leggi_mem16(pa); pa += (uint32_t)passo; }
            if (usa_b) { bd = leggi_mem16(pb); pb += (uint32_t)passo; }
            if (usa_c) { cd = leggi_mem16(pc); pc += (uint32_t)passo; }
            uint16_t am = ad;
            if (x == 0) am &= s_custom[0x44 / 2];
            if (x == largo - 1) am &= s_custom[0x46 / 2];
            uint16_t as, bs;
            if (discesa) {
                as = (uint16_t)(((uint32_t)am << 16 | a_prima) >> (16 - sa));
                bs = (uint16_t)(((uint32_t)bd << 16 | b_prima) >> (16 - sb));
            } else {
                as = (uint16_t)(((uint32_t)a_prima << 16 | am) >> sa);
                bs = (uint16_t)(((uint32_t)b_prima << 16 | bd) >> sb);
            }
            a_prima = am;
            b_prima = bd;
            uint16_t d = minterm(lf, as, bs, cd);
            if (riempi) {
                uint16_t f = 0;
                for (int b = 0; b < 16; b++) {
                    int pieno = (d >> b) & 1, esce;
                    if (esclusivo) { riporto ^= pieno; esce = riporto; }
                    else { esce = pieno | riporto; riporto ^= pieno; }
                    f |= (uint16_t)(esce << b);
                }
                d = f;
            }
            if (d) s_blit_zero = 0;
            if (usa_d) { scrivi_mem16(pd, d); pd += (uint32_t)passo; }
        }
        if (discesa) {
            pa -= (uint32_t)(int32_t)ma; pb -= (uint32_t)(int32_t)mb;
            pc -= (uint32_t)(int32_t)mc; pd -= (uint32_t)(int32_t)md;
        } else {
            pa += (uint32_t)(int32_t)ma; pb += (uint32_t)(int32_t)mb;
            pc += (uint32_t)(int32_t)mc; pd += (uint32_t)(int32_t)md;
        }
    }
    metti_pt(0x50, pa); metti_pt(0x4C, pb); metti_pt(0x48, pc); metti_pt(0x54, pd);
}

static void blit_linea(uint16_t size) {
    uint16_t con0 = s_custom[0x40 / 2], con1 = s_custom[0x42 / 2];
    uint32_t pc = reg_pt(0x48);
    int32_t pa = (int16_t)s_custom[0x52 / 2];   /* Bresenham's error is in BLTAPTL */
    int16_t ma = (int16_t)s_custom[0x64 / 2], mb = (int16_t)s_custom[0x62 / 2], mc = (int16_t)s_custom[0x60 / 2];
    int alto = size >> 6, sh = con0 >> 12, sb = con1 >> 12;
    int segno = (con1 & 0x40) != 0, singolo = (con1 & 2) != 0, punto_fatto = 0;
    uint16_t adat = s_custom[0x74 / 2] & s_custom[0x44 / 2], bdat = s_custom[0x72 / 2];
    uint8_t lf = (uint8_t)con0;
    if (!alto) alto = 1024;
    s_blit_zero = 1;
    for (int i = 0; i < alto; i++) {
        uint16_t c = leggi_mem16(pc), b = (bdat >> sb) & 1 ? 0xFFFF : 0;
        uint16_t d = minterm(lf, (uint16_t)(adat >> sh), b, c);
        if (d) s_blit_zero = 0;
        if (!singolo || !punto_fatto) scrivi_mem16(pc, d);
        punto_fatto = 1;
        sb = (sb - 1) & 15;
#define PIU_X() do { if (++sh == 16) { sh = 0; pc += 2; } } while (0)
#define MENO_X() do { if (sh-- == 0) { sh = 15; pc -= 2; } } while (0)
#define PIU_Y() do { pc += (uint32_t)(int32_t)mc; punto_fatto = 0; } while (0)
#define MENO_Y() do { pc -= (uint32_t)(int32_t)mc; punto_fatto = 0; } while (0)
        pa = (int16_t)(pa + (segno ? mb : ma));
        if (!segno) {
            if (con1 & 0x10) { if (con1 & 8) MENO_X(); else PIU_X(); }
            else { if (con1 & 8) MENO_Y(); else PIU_Y(); }
        }
        if (con1 & 0x10) { if (con1 & 4) MENO_Y(); else PIU_Y(); }
        else { if (con1 & 4) MENO_X(); else PIU_X(); }
        segno = pa < 0;
    }
    s_custom[0x52 / 2] = (uint16_t)pa;
    metti_pt(0x48, pc);
    metti_pt(0x54, pc);
    s_custom[0x40 / 2] = (uint16_t)((con0 & 0x0FFF) | sh << 12);
}

/* AMIGA_CONTA_REG=frame: the writes to every custom register in that frame (CPU and copper),
 * printed at the start of the next frame */
static uint32_t s_conta_reg[0x100];
static long s_conta_quadro = -2;

/* the next write to register off takes the value v: for self-modifying code
 * that writes the immediate of a `move.w #imm,$DFFxxx` */
static uint32_t s_sost_off = 0xFFFF;
static uint16_t s_sost_v;
void amiga_hw_sostituisci_scrittura(uint32_t off, uint16_t v) { s_sost_off = off & 0x1FE; s_sost_v = v; }

static void scrivi_custom(uint32_t off, uint16_t v) {
    g_dstat.custom_s++;
    off &= 0x1FE;
    if (off == s_sost_off) { v = s_sost_v; s_sost_off = 0xFFFF; }
    if (s_conta_quadro == -2) s_conta_quadro = getenv("AMIGA_CONTA_REG") ? atol(getenv("AMIGA_CONTA_REG")) : -1;
    if ((long)s_quadri == s_conta_quadro) s_conta_reg[off / 2]++;
    if (off == 0x058 && g_amiga_osserva_blit) { s_custom[0x58 / 2] = v; g_amiga_osserva_blit(); }
    if (off == 0x058) {                               /* BLTSIZE: starts and ends at once */
        static long log_da = -2, log_a;               /* AMIGA_LOG_BLIT=frame[:to]: the blits of those frames */
        if (log_da == -2) {
            const char *e = getenv("AMIGA_LOG_BLIT");
            char *fine = NULL;
            log_da = e ? strtol(e, &fine, 10) : -1;
            log_a = fine && *fine == ':' ? strtol(fine + 1, NULL, 10) : log_da;
        }
        if (log_da >= 0 && (long)s_quadri >= log_da && (long)s_quadri <= log_a)
            fprintf(stderr, "[blit] f%lu con %04X %04X A %06X B %06X C %06X D %06X mod %d %d %d %d height %d width %d first %04X last %04X data %04X %04X ret %06X\n",
                    s_quadri, s_custom[0x40 / 2], s_custom[0x42 / 2], reg_pt(0x50), reg_pt(0x4C), reg_pt(0x48), reg_pt(0x54),
                    (int16_t)s_custom[0x64 / 2], (int16_t)s_custom[0x62 / 2], (int16_t)s_custom[0x60 / 2], (int16_t)s_custom[0x66 / 2],
                    v >> 6 ? v >> 6 : 1024, v & 63 ? v & 63 : 64, s_custom[0x44 / 2], s_custom[0x46 / 2],
                    s_custom[0x74 / 2], s_custom[0x72 / 2], g_amiga_ultimo_ritorno);
        if (s_custom[0x42 / 2] & 1) blit_linea(v); else blit_area(v);
        s_intreq |= 0x0040;                           /* BLIT */
        amiga_interrupt_presto();
        return;
    }
    if (off >= 0x0A0 && off < 0x0E0) {                /* audio: first generate up to here */
        amiga_paula_avanza(adesso());
        amiga_paula_registro(off, v);
    }
    switch (off) {
    case 0x096: {
        uint16_t prima = s_dmacon;
        s_dmacon = (v & 0x8000) ? (uint16_t)(s_dmacon | (v & 0x7FFF)) : (uint16_t)(s_dmacon & ~v);
        if ((prima ^ s_dmacon) & 0x020F) {
            amiga_paula_avanza(adesso());
            amiga_paula_dmacon(prima, s_dmacon);
        }
        return;
    }
    case 0x09A:
        {   /* AMIGA_LOG_INTENA=1: every write, with the return of the last call */
            static int log = -1;
            extern uint32_t g_amiga_ultimo_ritorno;
            if (log < 0) log = getenv("AMIGA_LOG_INTENA") != NULL;
            if (log) fprintf(stderr, "[intena] f%lu writes %04X (was %04X) ret $%06X\n", s_quadri, v, s_intena,
                             g_amiga_ultimo_ritorno);
        }
        s_intena = (v & 0x8000) ? (uint16_t)(s_intena | (v & 0x7FFF)) : (uint16_t)(s_intena & ~v);
        amiga_interrupt_presto();
        return;
    case 0x09C:
        s_intreq = (v & 0x8000) ? (uint16_t)(s_intreq | (v & 0x7FFF)) : (uint16_t)(s_intreq & ~v);
        amiga_interrupt_presto();
        return;
    case 0x088:                          /* COPJMP1 from the CPU: the copper restarts at COP1LC now */
        s_cop1_quadro = (uint32_t)s_custom[0x80 / 2] << 16 | s_custom[0x82 / 2];
        return;
    }
    s_custom[off / 2] = v;
    /* COP1LC written by an interrupt handler (the VBlank servers that install the next list at the frame's start):
     * this frame shows it already.  On the hardware it would wait for the next blank, but then the colours the
     * game sets right after (GET READY's, the stage screen's black) were overwritten by one more frame of the old
     * list: the text went black, a dark stage picture flashed.  Written by the main program (Zool 2 ECS before
     * CLRPALET's wait), it waits for the blank, as on the hardware. */
    if ((off == 0x80 || off == 0x82) && !s_nel_disegno && ((g_cpu.SR >> 8) & 7) >= 3)
        s_cop1_quadro = (uint32_t)s_custom[0x80 / 2] << 16 | s_custom[0x82 / 2];
    if (off >= 0x180 && off < 0x1C0) scrivi_colore((int)(off - 0x180) / 2, v);
    else if (off >= 0x120 && off < 0x140) sprite_puntatore(off & ~2u);
    else if (off >= 0x140 && off < 0x180) sprite_registro(off, v);
}

static uint16_t joydat(int su, int giu, int sx, int dx) {
    int b1 = dx, b9 = sx, b0 = giu ^ dx, b8 = su ^ sx;
    return (uint16_t)(b9 << 9 | b8 << 8 | b1 << 1 | b0);
}

static uint16_t leggi_custom(uint32_t off) {
    off &= 0x1FE;
    g_dstat.custom_l++;
    uint32_t t = g_cycle_accumulator / g_amiga_cpu_x;      /* chip time, not CPU time */
    uint32_t riga = t / AMIGA_CICLI_RIGA, h = (t % AMIGA_CICLI_RIGA) / 2;
    switch (off) {
    case 0x002: return (uint16_t)(s_dmacon | (s_blit_zero ? 0x2000 : 0));
    /* VPOSR: long frame, PAL Agnus id (Alice AGA $23, ECS 8372 $20) */
    case 0x004: return (uint16_t)(0x8000u | (g_amiga_aga ? 0x2300u : 0x2000u) | ((riga >> 8) & 1));
    case 0x07C: return g_amiga_aga ? 0x00F8 : 0x00FC;            /* DENISEID: Lisa or ECS Denise */
    case 0x006: g_amiga_letture_vhpos++; return (uint16_t)((riga & 0xFF) << 8 | (h & 0xFF));
    case 0x00A: return (uint16_t)((s_my & 0xFF) << 8 | (s_mx & 0xFF));
    case 0x00C: return joydat(s_su, s_giu, s_sx, s_dx);
    case 0x014: return (uint16_t)(s_pot_x << 8 | s_pot_y);   /* POT1DAT */
    case 0x016: return (uint16_t)(0xFF00 & ~(s_destro ? 0x0400 : 0));   /* POTGOR: DATLY = right button port 0 */
    case 0x01C: return s_intena;
    case 0x01E: return s_intreq;
    }
    return s_custom[off / 2];
}

/* AMIGA_LOG_LETTURE=from:to  the reads of custom chips and CIAs between those frames (with the return
 * of the last call), to see what a game loop waits for */
static void log_lettura(uint32_t a, int largo) {
    static long da = -2, fino;
    if (da == -2) {
        const char *e = getenv("AMIGA_LOG_LETTURE");
        char *f = NULL;
        da = e ? strtol(e, &f, 10) : -1;
        fino = f && *f == ':' ? strtol(f + 1, NULL, 10) : da;
    }
    if (da >= 0 && (long)s_quadri >= da && (long)s_quadri <= fino)
        fprintf(stderr, "[read] f%lu %s $%06X ret $%06X\n", s_quadri, largo ? "w" : "b", a, g_amiga_ultimo_ritorno);
}

uint8_t amiga_hw_read8(uint32_t a) {
    log_lettura(a, 0);
    if (a >= 0xBF0000 && a < 0xC00000) g_dstat.cia++;
    if (a >= 0xDFF000 && a < 0xDFF200) {
        uint16_t v = leggi_custom(a & ~1u);
        return (a & 1) ? (uint8_t)v : (uint8_t)(v >> 8);
    }
    if ((a & 0xFFF000) == 0xBFE000 && (a & 1)) {           /* CIA-A, odd registers */
        int reg = (a >> 8) & 15;
        uint8_t v = amiga_cia_leggi(0, reg, adesso(), (uint32_t)s_quadri);
        /* PRA: OVL and LED as written; the drive (active low): /CHNG 1 = disk in,
         * /WPRO 0 = protected, /TK0 0 = head on track 0, /RDY 0 = ready (the real disk
         * is the trackloader hook's job, game/z2_spec.c); fire of the two joysticks */
        if (reg == 0) return (uint8_t)((v & 0x03) | 0x04 | (s_fuoco1 ? 0 : 0x40) | (s_fuoco2 ? 0 : 0x80));
        return v;
    }
    if ((a & 0xFFF000) == 0xBFD000 && !(a & 1)) {          /* CIA-B, even registers */
        uint32_t riga = (uint32_t)(adesso() / AMIGA_CICLI_RIGA);
        return amiga_cia_leggi(1, (a >> 8) & 15, adesso(), riga);
    }
    return 0xFF;
}
uint16_t amiga_hw_read16(uint32_t a) {
    if (a >= 0xDFF000 && a < 0xDFF200) { log_lettura(a, 1); return leggi_custom(a); }
    return (uint16_t)(amiga_hw_read8(a) << 8 | amiga_hw_read8(a + 1));
}

void amiga_hw_write8(uint32_t a, uint8_t v) {
    if (a >= 0xDFF000 && a < 0xDFF200) { scrivi_custom(a & ~1u, (uint16_t)(v << 8 | v)); return; }
    if ((a & 0xFFF000) == 0xBFE000 && (a & 1)) amiga_cia_scrivi(0, (a >> 8) & 15, v, adesso());
    else if ((a & 0xFFF000) == 0xBFD000 && !(a & 1)) amiga_cia_scrivi(1, (a >> 8) & 15, v, adesso());
}
void amiga_hw_write16(uint32_t a, uint16_t v) {
    if (a >= 0xDFF000 && a < 0xDFF200) { scrivi_custom(a, v); return; }
    amiga_hw_write8(a, (uint8_t)(v >> 8));
    amiga_hw_write8(a + 1, (uint8_t)v);
}

int amiga_hw_livello_interrupt(void) {
    if (!(s_intena & 0x4000)) return 0;
    uint16_t att = s_intena & s_intreq & 0x3FFF;
    if (att & 0x2000) return 6;
    if (att & 0x1800) return 5;
    if (att & 0x0780) return 4;
    if (att & 0x0070) return 3;
    if (att & 0x0008) return 2;
    if (att & 0x0007) return 1;
    return 0;
}

static uint32_t rgb(uint16_t c) {
    uint32_t r = (c >> 8) & 15, g = (c >> 4) & 15, b = c & 15;
    return 0xFF000000u | (r * 17) << 16 | (g * 17) << 8 | (b * 17);
}

/* ------------------------------------------------------------ palette
 * AGA (Lisa): 256 24-bit colours.  Register COLORnn writes colour bank*32 + nn
 * (bank = BPLCON3 bits 15-13); with LOCT (bit 9) at 0 it writes the high 4 bits of R, G and B and
 * copies them into the low ones, with LOCT at 1 only the low ones.  ECS: 32 12-bit colours. */
static uint32_t s_tavolozza[256];
/* per-line colour overrides (the game's 24-bit sky): called at the start of the picture with the copper list it
 * runs, then before drawing each line; it fills up to max (colour index, ARGB) pairs used for that line only */
void (*g_amiga_colori_inizio)(uint32_t cop1lc);
int (*g_amiga_colori_riga)(int riga, int *indice, uint32_t *valore, int max);
int g_amiga_aga = 1;                 /* AGA: Alice and Lisa; AMIGA_ECS=1 for the A500 */

static void scrivi_colore(int n, uint16_t v) {
    uint16_t con3 = s_custom[0x106 / 2];
    int i = g_amiga_aga ? ((con3 >> 13) & 7) * 32 + n : n;
    uint32_t r = (v >> 8) & 15, g = (v >> 4) & 15, b = v & 15, c = s_tavolozza[i];
    if (g_amiga_aga && (con3 & 0x0200))
        c = (c & 0xFFF0F0F0u) | r << 16 | g << 8 | b;
    else
        c = 0xFF000000u | (r * 17) << 16 | (g * 17) << 8 | (b * 17);
    s_tavolozza[i] = c;
}

static uint32_t mezza_luce(uint32_t c) { return 0xFF000000u | ((c >> 1) & 0x7F7F7F); }

/* ------------------------------------------------------------ sprites
 * 8 channels of 16 lowres pixels.  Each channel reads from SPRxPT two control words (POS,
 * CTL), then DATA/DATB for every line up to VSTOP, then the next control words
 * (reuse of the channel lower down) until POS and CTL are 0.  They are read line by line
 * while the copper goes on, so pointers and colours changed mid-screen count.
 * An odd channel with the ATTACH bit (CTL bit 7) joins the even one: 15 colours.
 * "Manual" sprites (without DMA: Zool 2 ECS draws its panels this way): the copper or the CPU write SPRxPOS/CTL/DATA/DATB.
 * DATA arms the channel, CTL switches it off; armed, it repeats DATA/DATB at HSTART on every line.  Reused in the
 * same line (POS again after DATA): each POS+DATA pair is a copy at another point of the line. */
#define SPRITE_COPIE 12
typedef struct {
    uint32_t pt;
    int ha_ctl, fine;
    int vstart, vstop, hstart, attaccato;
    int attivo;                     /* this line: data read */
    uint16_t a, b;
    int man, man_dati, man_h, n_copie;              /* manual: armed, DATA written after POS, HSTART */
    uint16_t man_a, man_b;
    uint32_t man_col[3];            /* colours 1-3 when DATA was written (the point of the line) */
    int man_tardi;                  /* written when the beam had already passed HSTART: from the next line */
    struct { int h, tardi; uint16_t a, b; uint32_t col[3]; } copie[SPRITE_COPIE];
} canale_sprite_t;
static canale_sprite_t s_spr[8];
/* where the beam is in this line, in lores pixels (2 per HP unit), from the copper's last WAIT
 * plus 8 for every MOVE after it:
 * a manual sprite armed to the left of here is seen only from the next line (Zool 2 ECS: at the line's end the
 * copper prepares the score's first digits for the following line) */
static int s_pennello;

static void sprite_inizio_quadro(void) {
    for (int n = 0; n < 8; n++) {
        memset(&s_spr[n], 0, sizeof s_spr[n]);
        s_spr[n].pt = ((uint32_t)s_custom[(0x120 + n * 4) / 2] << 16 | s_custom[(0x122 + n * 4) / 2]) & 0xFFFFFEu;
    }
}

/* Colours 1-3 of a manual sprite now: the copper often changes them further on in the same line,
 * after the sprite has passed (Zool 2 ECS: the score digits, then the game's colours at the line's end).
 * They are taken when DATA is written and, for the sprite that stays armed, at the start of every line. */
static void sprite_colori_attuali(canale_sprite_t *s, int n) {
    uint16_t con4 = g_amiga_aga ? s_custom[0x10C / 2] : 0x0011;
    int base = (n & 1) ? (con4 & 15) * 16 : ((con4 >> 4) & 15) * 16;
    for (int c = 0; c < 3; c++) s->man_col[c] = s_tavolozza[(base + (n / 2) * 4 + c + 1) & 255];
}

/* the copper or the CPU wrote SPRxPOS/CTL/DATA/DATB (manual sprites) */
static void sprite_registro(uint32_t off, uint16_t v) {
    canale_sprite_t *s = &s_spr[(off - 0x140) / 8];
    switch (off & 7) {
    case 4:
        /* DATA when the beam has already passed the armed sprite: what was there has been seen */
        if (s->man && !s->man_tardi && s_pennello > s->man_h + 16 && s->n_copie < SPRITE_COPIE) {
            s->copie[s->n_copie].h = s->man_h;
            s->copie[s->n_copie].a = s->man_a;
            s->copie[s->n_copie].b = s->man_b;
            s->copie[s->n_copie].tardi = 0;
            memcpy(s->copie[s->n_copie].col, s->man_col, sizeof s->man_col);
            s->n_copie++;
        }
        s->man_a = v; s->man = 1; s->man_dati = 1;
        s->man_tardi = s_pennello > s->man_h;
        sprite_colori_attuali(s, (int)(off - 0x140) / 8);
        break;
    case 0:                                          /* POS: the earlier copy stays in this line */
        if (s->man && s->man_dati && s->n_copie < SPRITE_COPIE) {
            s->copie[s->n_copie].h = s->man_h;
            s->copie[s->n_copie].a = s->man_a;
            s->copie[s->n_copie].b = s->man_b;
            s->copie[s->n_copie].tardi = s->man_tardi;
            memcpy(s->copie[s->n_copie].col, s->man_col, sizeof s->man_col);
            s->n_copie++;
        }
        s->man_dati = 0;
        s->man_h = ((v & 0xFF) << 1) | (s->man_h & 1);
        s->man_tardi = s_pennello > s->man_h;
        break;
    case 2: s->man_h = (s->man_h & ~1) | (v & 1); s->man = 0; s->man_dati = 0; break;   /* CTL: off */
    case 6: s->man_b = v; break;
    }
}

/* a new line: the copies of the line before are already drawn */
static void sprite_nuova_riga(void) {
    for (int n = 0; n < 8; n++) {
        /* armed too late in the line before: in this one it is seen, and it is a copy if the copper moves it */
        s_spr[n].n_copie = 0;
        s_spr[n].man_dati = s_spr[n].man && s_spr[n].man_tardi;
        s_spr[n].man_tardi = 0;
        if (s_spr[n].man) sprite_colori_attuali(&s_spr[n], n);
    }
}

/* the copper or the CPU wrote SPRxPTH/L: the channel restarts from there */
static void sprite_puntatore(uint32_t reg) {
    int n = (int)(reg - 0x120) / 4;
    s_spr[n].pt = ((uint32_t)s_custom[(0x120 + n * 4) / 2] << 16 | s_custom[(0x122 + n * 4) / 2]) & 0xFFFFFEu;
    s_spr[n].ha_ctl = 0;
    s_spr[n].fine = 0;
}

static void sprite_riga(int riga) {
    int dma = (s_dmacon & 0x0220) == 0x0220;
    for (int n = 0; n < 8; n++) {
        canale_sprite_t *s = &s_spr[n];
        s->attivo = 0;
        if (!dma || s->fine || !s->pt) continue;
        if (!s->ha_ctl) {
            uint16_t pos = leggi_mem16(s->pt), ctl = leggi_mem16(s->pt + 2);
            s->pt += 4;
            if (pos == 0 && ctl == 0) { s->fine = 1; continue; }
            s->vstart = (pos >> 8) | ((ctl & 4) << 6);
            s->vstop = (ctl >> 8) | ((ctl & 2) << 7);
            s->hstart = ((pos & 0xFF) << 1) | (ctl & 1);
            s->attaccato = (ctl & 0x80) != 0;
            s->ha_ctl = 1;
        }
        if (riga >= s->vstart && riga < s->vstop) {
            s->a = leggi_mem16(s->pt);
            s->b = leggi_mem16(s->pt + 2);
            s->pt += 4;
            s->attivo = 1;
            if (riga + 1 >= s->vstop) s->ha_ctl = 0;      /* after the last line: the next control */
        } else if (riga >= s->vstop && s->vstop > s->vstart) {
            s->ha_ctl = 0;
        }
    }
}

/* layer of each pixel of the line: 0 background, 1 PF1, 2 PF2 in front */
static uint8_t s_strato_mem[AMIGA_LARGHEZZA];
static uint8_t *s_strato = s_strato_mem;   /* shifted by g_amiga_largo: index = the game's x */

/* ------------------------------------------------------------ wide screen (16:9)
 * g_amiga_largo = extra pixels per side (0 = off).  All the rows move right by
 * g_amiga_largo in the framebuffer (the normal screens stay centred); on the rows for which
 * g_amiga_riga_larga() says 1 the bitplanes are read from g_amiga_largo/16 words before the
 * pointer and for as many words more after it, and the window widens on both sides.
 * The game must have prepared the data (longer row, right modulo).  PF2 with
 * g_amiga_pf2_riga > 0: the even planes wrap inside their row (a background repeating
 * every g_amiga_pf2_periodo bytes; the rows are aligned to g_amiga_pf2_riga from address 0). */
int g_amiga_largo;
int (*g_amiga_riga_larga)(int riga);
int g_amiga_pf2_riga, g_amiga_pf2_periodo;
int g_amiga_mod_largo[2] = { -32768, -32768 };   /* modulos of the wide lines (odd, even planes), -32768 = registers */
static int s_solo_pf;                /* AMIGA_SOLO_PF=1 or 2: only one playfield is shown */

static void sprite_disegna(uint32_t *out, int h0, int dbl) {
    uint16_t con2 = s_custom[0x104 / 2], con4 = g_amiga_aga ? s_custom[0x10C / 2] : 0x0011;
    int pf1p = con2 & 7, pf2p = (con2 >> 3) & 7;
    int base_pari = ((con4 >> 4) & 15) * 16, base_dispari = (con4 & 15) * 16;
    for (int coppia = 3; coppia >= 0; coppia--) {
        canale_sprite_t *p = &s_spr[coppia * 2], *d = &s_spr[coppia * 2 + 1];
        int unito = d->attaccato && d->attivo && p->attivo;
        for (int lato = 1; lato >= 0; lato--) {
            canale_sprite_t *s = lato ? d : p;
            if (!s->attivo || (unito && lato == 0)) continue;
            for (int i = 0; i < 16; i++) {
                int x = s->hstart + i - h0;
                if (x < -g_amiga_largo || x >= AMIGA_LARGHEZZA - g_amiga_largo) continue;
                int c, indice;
                if (unito) {
                    c = ((p->a >> (15 - i)) & 1) | ((p->b >> (15 - i)) & 1) << 1;
                    int xd = x + h0 - d->hstart;
                    if (xd >= 0 && xd < 16)
                        c |= ((d->a >> (15 - xd)) & 1) << 2 | ((d->b >> (15 - xd)) & 1) << 3;
                    if (!c) continue;
                    indice = base_dispari + c;
                } else {
                    c = ((s->a >> (15 - i)) & 1) | ((s->b >> (15 - i)) & 1) << 1;
                    if (!c) continue;
                    indice = (lato ? base_dispari : base_pari) + coppia * 4 + c;
                }
                int strato = s_strato[x];
                if (strato == 1 && coppia >= (dbl ? pf1p : pf2p)) continue;
                if (strato == 2 && coppia >= pf2p) continue;
                out[x] = s_tavolozza[indice & 255];
            }
        }
    }
    /* the manual sprites (not attached): the line's copies and the current state */
    for (int n = 7; n >= 0; n--) {
        canale_sprite_t *s = &s_spr[n];
        if (s->attivo || (!s->man && !s->n_copie)) continue;
        int coppia = n / 2;
        for (int k = 0; k <= s->n_copie; k++) {
            int h; uint16_t a, b;
            const uint32_t *col;
            if (k < s->n_copie) {
                if (s->copie[k].tardi) continue;
                h = s->copie[k].h; a = s->copie[k].a; b = s->copie[k].b; col = s->copie[k].col;
            } else if (s->man && !s->man_tardi) { h = s->man_h; a = s->man_a; b = s->man_b; col = s->man_col; }
            else break;
            for (int i = 0; i < 16; i++) {
                int x = h + i - h0;
                if (x < -g_amiga_largo || x >= AMIGA_LARGHEZZA - g_amiga_largo) continue;
                int c = ((a >> (15 - i)) & 1) | ((b >> (15 - i)) & 1) << 1;
                if (!c) continue;
                int strato = s_strato[x];
                if (strato == 1 && coppia >= (dbl ? pf1p : pf2p)) continue;
                if (strato == 2 && coppia >= pf2p) continue;
                out[x] = col[c - 1];
            }
        }
    }
}

/* ------------------------------------------------------------ bitplanes and copper */

/* AMIGA_LOG_COPPER=frame: every copper MOVE of that frame with its line */
static int s_log_copper;

static void disegna(void) {
    if (!s_cop1_valido) { s_cop1_valido = 1; s_cop1_quadro = (uint32_t)s_custom[0x80 / 2] << 16 | s_custom[0x82 / 2]; }
    { static long q = -2; if (q == -2) q = getenv("AMIGA_LOG_COPPER") ? atol(getenv("AMIGA_LOG_COPPER")) : -1; s_log_copper = (long)s_quadri == q; }
    if (cop1_subito()) s_cop1_quadro = (uint32_t)s_custom[0x80 / 2] << 16 | s_custom[0x82 / 2];
    uint32_t pc = s_cop1_quadro;
    if (g_amiga_colori_inizio) g_amiga_colori_inizio(pc);
    /* the rows outside the video window stay black (border) */
    for (int i = 0; i < AMIGA_LARGHEZZA * AMIGA_ALTEZZA; i++) s_quadro[i] = 0xFF000000u;
    int attesa = -1, fermo = 0, salti = 0, dma_tardi = 0;
    uint32_t pt[8] = {0};
    sprite_inizio_quadro();
    /* The pixels' origin is the window of the first shown row: DIWSTRT changed mid-screen only acts
     * as a mask (as on the hardware: the position is decided by fetch and scroll) */
    int v0_rif = -1, h0_rif = 0;
    for (int riga = 0; riga < (int)AMIGA_RIGHE_QUADRO; riga++) {
        sprite_nuova_riga();
        s_pennello = 0;
        dma_tardi = 0;
        while (!fermo) {
            if (attesa >= 0) { if (riga < attesa) break; attesa = -1; }
            uint16_t i1 = leggi_mem16(pc), i2 = leggi_mem16(pc + 2);
            pc += 4;
            if (!(i1 & 1)) {                                   /* MOVE */
                uint32_t reg = i1 & 0x1FE;
                if (s_log_copper) fprintf(stderr, "[cop] f%lu line %d $%06X %03X=%04X\n", s_quadri, riga, pc - 4, reg, i2);
                uint16_t dma_prima = s_dmacon;
                scrivi_custom(reg, i2);
                /* bitplane DMA switched on by the copper after DDFSTRT: Agnus does not fetch this line (Zool 2: the
                 * game area's first line, $3A, stays empty and its planes start on $3B) */
                if (reg == 0x96 && (dma_prima & 0x0300) != 0x0300 && (s_dmacon & 0x0300) == 0x0300 &&
                    s_pennello > (s_custom[0x92 / 2] & 0xFC) * 2)
                    dma_tardi = 1;
                s_pennello += 8;                                   /* one MOVE: 4 colour clocks */
                /* COPJMP1/COPJMP2 strobed by the copper itself: it continues at COP1LC/COP2LC (Zool 2 ECS calls
                 * copper "subroutines" this way: COP2LC = snippet, COPJMP2; the snippet returns the same way) */
                if (reg == 0x88 || reg == 0x8A) {
                    if (++salti > 4096) { fermo = 1; break; }      /* a list that jumps forever without WAIT */
                    pc = reg == 0x88 ? (uint32_t)s_custom[0x80 / 2] << 16 | s_custom[0x82 / 2]
                                     : (uint32_t)s_custom[0x84 / 2] << 16 | s_custom[0x86 / 2];
                }
                if (reg >= 0xE0 && reg < 0x100) {
                    int p = (int)(reg - 0xE0) / 4;
                    pt[p] = (uint32_t)s_custom[(0xE0 + p * 4) / 2] << 16 | s_custom[(0xE2 + p * 4) / 2];
                }
            } else if (!(i2 & 1)) {                            /* WAIT */
                if (i1 == 0xFFFF && i2 == 0xFFFE) { fermo = 1; break; }
                int v = i1 >> 8;
                if (riga > 255 && v < 0x80) v += 256;
                /* the copper here works in whole lines: a WAIT at a horizontal position past the
                 * end of the line (from $D4: the line ends at $E2, and HP's bit 0 does not count) changes
                 * the registers after that line's pixels: it counts from the next line (`WAIT $3AD7`,
                 * `WAIT $FFD7` before the lines past 255) */
                if ((i1 & 0xFE) >= 0xD4) v++;
                attesa = v;
                if (riga < attesa) break;
                attesa = -1;
                /* the WAIT of this line is passed (a WAIT for a position already gone does not move the pen back) */
                if (v == riga && (i1 & 0xFE) * 2 > s_pennello) s_pennello = (i1 & 0xFE) * 2;
            }
        }
        sprite_riga(riga);
        uint16_t diw = s_custom[0x8E / 2], diwstop = s_custom[0x90 / 2];
        int v0 = diw >> 8, v1 = (diwstop >> 8) | ((diwstop & 0x8000) ? 0 : 0x100);
        int h0 = diw & 0xFF, h1 = (diwstop & 0xFF) | 0x100;
        if (v1 - v0 >= 64) s_altezza_visibile = v1 - v0 < AMIGA_ALTEZZA ? v1 - v0 : AMIGA_ALTEZZA;
        if (h1 - h0 >= 64) s_larghezza_visibile = h1 - h0 < AMIGA_LARGHEZZA - 2 * g_amiga_largo ? h1 - h0 : AMIGA_LARGHEZZA - 2 * g_amiga_largo;
        if (riga < v0 || riga >= v1) continue;
        if (v0_rif < 0) { v0_rif = v0; h0_rif = h0; }
        /* this line's window: a start before sync ($18) never opens the window
         * (DIWSTRT $3001 / $3081 make a title flash on some games) */
        int apre = h0 < 0x18 ? 0x7FFF : h0 - h0_rif;
        h0 = h0_rif;
        int y = riga - v0_rif;
        uint16_t con0 = s_custom[0x100 / 2], con1 = s_custom[0x102 / 2], con2 = s_custom[0x104 / 2];
        uint16_t con3 = s_custom[0x106 / 2];
        int piani = (con0 >> 12) & 7;
        int hires = (con0 & 0x8000) != 0, ham = (con0 & 0x0800) != 0;
        int dbl = (con0 & 0x0400) != 0, pf2pri = (con2 & 0x40) != 0;
        int piani_dma = piani;
        uint16_t dat_fisso[2] = { s_custom[0x118 / 2], s_custom[0x11A / 2] };
        if (g_amiga_aga) {
            if (con0 & 0x0010) piani = piani_dma = 8;          /* BPU3: 8 planes */
        } else if (piani == 7) {
            /* BPU = 7 on OCS/ECS: Agnus reads 4 planes, Denise shows 6 and planes 5 and 6
             * are the fixed value of BPL5DAT/BPL6DAT */
            piani = 6; piani_dma = 4;
        }
        if ((s_dmacon & 0x0300) != 0x0300 || dma_tardi) piani = piani_dma = 0;
        int ehb = piani == 6 && !ham && !dbl && !(g_amiga_aga && (con2 & 0x0200));   /* KILLEHB */
        static const int offset_pf2[8] = { 0, 2, 4, 8, 16, 32, 64, 128 };
        int pf2_base = g_amiga_aga ? offset_pf2[(con3 >> 10) & 7] : 8;
        int16_t mod1 = (int16_t)s_custom[0x108 / 2], mod2 = (int16_t)s_custom[0x10A / 2];
        /* how many bytes the fetch reads per line, and from which column */
        int ds = s_custom[0x92 / 2] & 0xFC, de = s_custom[0x94 / 2] & 0xFC;
        if (de <= ds) { ds = 0x38; de = 0xD0; }
        int parole = hires ? (de - ds) / 4 + 2 : (de - ds) / 8 + 1;
        int bit_riga = parole * 16;
        int primo = ds * 2 + 17 - h0;      /* framebuffer column of the first pixel read */
        if (y >= 0 && y < AMIGA_ALTEZZA) {
            s_riga_piano0[y] = pt[0];
            uint32_t *out = &s_quadro[y * AMIGA_LARGHEZZA];
            int largo = h1 - h0 < AMIGA_LARGHEZZA - 2 * g_amiga_largo ? h1 - h0 : AMIGA_LARGHEZZA - 2 * g_amiga_largo;
            /* wide screen: this row's extra columns and the bytes read before the pointer */
            int lr = g_amiga_largo && g_amiga_riga_larga && g_amiga_riga_larga(riga) ? g_amiga_largo : 0;
            int extra_byte = lr / 8, extra_bit = extra_byte * 8;
            int bit_riga_l = bit_riga + 2 * extra_bit;
            out += g_amiga_largo;
            uint16_t tenuto = s_custom[0x180 / 2];
            uint32_t *marchi = &s_marchi_quadro[y * AMIGA_LARGHEZZA];
            memset(s_strato_mem, 0, sizeof s_strato_mem);
            s_strato = s_strato_mem + g_amiga_largo;
            marchi += g_amiga_largo;
            int n_sost = 0, sost_i[32];
            uint32_t sost_v[32], sost_prima[32];
            if (g_amiga_colori_riga) {
                n_sost = g_amiga_colori_riga(riga, sost_i, sost_v, 32);
                for (int k = 0; k < n_sost; k++) { sost_prima[k] = s_tavolozza[sost_i[k] & 255]; s_tavolozza[sost_i[k] & 255] = sost_v[k]; }
            }
            for (int x = -lr; x < largo + lr; x++) {
                int col = 0;
                uint32_t marchio = 0;
                for (int p = 0; p < piani; p++) {
                    int scroll = (p & 1) ? (con1 >> 4) & 15 : con1 & 15;
                    int i = (hires ? (x - primo) * 2 - scroll : x - primo - scroll) + extra_bit;
                    if (i < 0 || i >= bit_riga_l) continue;
                    if (p >= piani_dma) {                    /* plane without DMA: BPLxDAT */
                        col |= ((dat_fisso[p - 4] >> (15 - (i & 15))) & 1) << p;
                        continue;
                    }
                    uint32_t a = (pt[p] & ~1u) - (uint32_t)extra_byte + (uint32_t)(i >> 3);   /* the pointers are word-aligned */
                    if (lr && dbl && (p & 1) && g_amiga_pf2_riga > 0) {   /* PF2 wrapping in its row */
                        uint32_t base = ((pt[p] & ~1u) / (uint32_t)g_amiga_pf2_riga) * (uint32_t)g_amiga_pf2_riga;
                        int o = (int)((pt[p] & ~1u) - base) - extra_byte + (i >> 3);
                        while (o < 0) o += g_amiga_pf2_periodo;
                        while (o >= g_amiga_pf2_riga) o -= g_amiga_pf2_periodo;
                        a = base + (uint32_t)o;
                    }
                    uint8_t b = a < g_amiga_mem_size ? g_amiga_mem[a] : 0;
                    col |= ((b >> (7 - (i & 7))) & 1) << p;
                    if (g_amiga_marchi && a < g_amiga_mem_size && g_amiga_marchi[a] > marchio) marchio = g_amiga_marchi[a];
                }
                marchi[x] = marchio;
                if (dbl) {
                    /* dual playfield: PF1 = odd planes 1, 3, 5, 7, PF2 = even 2, 4, 6, 8 (colours from
                     * pf2_base: 8 on ECS, PF2OF on AGA); 0 is transparent, PF2PRI puts PF2 in front */
                    int c1 = (col & 1) | (col >> 1 & 2) | (col >> 2 & 4) | (col >> 3 & 8);
                    int c2 = (col >> 1 & 1) | (col >> 2 & 2) | (col >> 3 & 4) | (col >> 4 & 8);
                    if (s_solo_pf == 1) c2 = 0; else if (s_solo_pf == 2) c1 = 0;   /* AMIGA_SOLO_PF: diagnostics */
                    int c;
                    if (pf2pri) { if (c2) { c = pf2_base + c2; s_strato[x] = 2; } else { c = c1; s_strato[x] = c1 ? 1 : 0; } }
                    else { if (c1) { c = c1; s_strato[x] = 1; } else if (c2) { c = pf2_base + c2; s_strato[x] = 2; } else c = 0; }
                    out[x] = s_tavolozza[c & 255];
                } else if (ham) {
                    switch (col >> 4) {
                    case 0: tenuto = s_custom[0x180 / 2 + (col & 15)]; break;
                    case 1: tenuto = (uint16_t)((tenuto & 0xFF0) | (col & 15)); break;
                    case 2: tenuto = (uint16_t)((tenuto & 0x0FF) | (col & 15) << 8); break;
                    default: tenuto = (uint16_t)((tenuto & 0xF0F) | (col & 15) << 4); break;
                    }
                    out[x] = rgb(tenuto);
                    s_strato[x] = col ? 1 : 0;
                } else if (ehb && col >= 32) {     /* Extra Half-Brite */
                    out[x] = mezza_luce(s_tavolozza[col - 32]);
                    s_strato[x] = 1;
                } else {
                    out[x] = s_tavolozza[col & 255];
                    s_strato[x] = col ? 1 : 0;
                }
            }
            sprite_disegna(out, h0, dbl);
            if (apre > 0)                                  /* window opened further right or closed */
                for (int x = -lr; x < largo + lr && x < apre; x++) out[x] = s_tavolozza[0];
            for (int k = n_sost - 1; k >= 0; k--) s_tavolozza[sost_i[k] & 255] = sost_prima[k];
        }
        {   /* on wide rows the fetch is 2*extra words longer (the game has the right modulo) */
            int extra_parole = g_amiga_largo && g_amiga_riga_larga && riga >= v0 && riga < v1 && g_amiga_riga_larga(riga) ? g_amiga_largo / 16 * 2 : 0;
            /* wide lines of a game whose rows are longer: the modulos it would need (g_amiga_mod_largo, -32768 =
             * the registers), when the copper keeps the 4:3 ones (Zool 2: one BPL1MOD for panel and game area) */
            int m1 = mod1, m2 = mod2;
            if (extra_parole) {
                if (g_amiga_mod_largo[0] != -32768) m1 = g_amiga_mod_largo[0];
                if (g_amiga_mod_largo[1] != -32768) m2 = g_amiga_mod_largo[1];
            }
            for (int p = 0; p < piani_dma; p++) pt[p] += (uint32_t)((parole + extra_parole) * 2 + ((p & 1) ? m2 : m1));
        }
    }
}

uint64_t g_amiga_cambi_schermo;

int g_amiga_ritmo_pal;

uint16_t amiga_hw_colore(int i) { return s_custom[0x180 / 2 + (i & 31)]; }
uint32_t amiga_hw_tavolozza(int i) { return s_tavolozza[i & 255]; }   /* the 24-bit palette as the copper left it */

void amiga_hw_init(void) {
    if (getenv("AMIGA_ECS")) g_amiga_aga = 0;
    if (getenv("AMIGA_SOLO_PF")) s_solo_pf = atoi(getenv("AMIGA_SOLO_PF"));
    s_custom[0x10C / 2] = 0x0011;                  /* BPLCON4 after reset: sprites from colour 16 */
    for (int i = 0; i < 256; i++) s_tavolozza[i] = 0xFF000000u;
    amiga_paula_init(&s_intreq);
    amiga_cia_init(&s_intreq, amiga_interrupt_presto);
}

/* the CIAs' timers up to now; the cycles (CPU's, as g_cycle_accumulator) to the next one */
uint64_t amiga_hw_eventi(void) {
    uint64_t ora = adesso();
    amiga_cia_avanza(ora);
    uint64_t p = amiga_cia_prossimo(ora);
    return p == UINT64_MAX ? p : p * g_amiga_cpu_x;
}

int amiga_hw_audio(int16_t **campioni) { return amiga_paula_prendi(campioni); }

void amiga_hw_fine_quadro(void) {
    amiga_paula_avanza((uint64_t)(s_quadri + 1) * AMIGA_CICLI_QUADRO);   /* audio of the finished frame */
    s_quadri++;
    if ((long)s_quadri == s_conta_quadro + 1)
        for (int r = 0; r < 0x100; r++)
            if (s_conta_reg[r]) fprintf(stderr, "[registers] f%ld $%03X: %u writes\n", s_conta_quadro, r * 2, s_conta_reg[r]);
    s_nel_disegno = 1;
    disegna();
    s_nel_disegno = 0;
    /* the vertical blank: the copper restarts at COP1LC as it is now; a COP1LC written during the next frame is
     * used from the blank after it (Zool 2 ECS: the level's list written before CLRPALET waits for the blank showed
     * for one frame with the stage screen's colours, a flash of garbage between stage screen and GET READY) */
    s_cop1_quadro = (uint32_t)s_custom[0x80 / 2] << 16 | s_custom[0x82 / 2];

    {   /* the game's real frames: how many times the shown screen changes */
        static uint32_t prima;
        uint32_t ora = (uint32_t)s_custom[0xE0 / 2] << 16 | s_custom[0xE2 / 2];
        if (ora != prima) { prima = ora; g_amiga_cambi_schermo++; }
    }
    if (s_n_tasti && amiga_cia_seriale_abilitata()) {      /* one keyboard code per frame */
        uint8_t k = s_tasti[0];
        memmove(s_tasti, s_tasti + 1, (size_t)--s_n_tasti);
        amiga_cia_seriale((uint8_t)~((k << 1) | (k >> 7)));
    }
    /* intros and menus are written for 50 Hz and count the VBlanks (music, cursor, animations):
     * there at 60 Hz 5 out of 6 are delivered */
    static unsigned turno_pal;
    if (!g_amiga_ritmo_pal || ++turno_pal % 6) s_intreq |= 0x0020;   /* vertical blank */
}

const uint32_t *amiga_hw_framebuffer(void) { return s_quadro; }
uint16_t amiga_hw_registro(uint32_t off) { return s_custom[(off & 0x1FEu) / 2]; }
uint32_t amiga_hw_piano0(int y) { return y >= 0 && y < AMIGA_ALTEZZA ? s_riga_piano0[y] : 0; }

/* the shown row that starts at address a of the first bitplane, -1 if none */
int amiga_hw_riga_di(uint32_t a) {
    for (int y = 0; y < s_altezza_visibile && y < AMIGA_ALTEZZA; y++) if ((s_riga_piano0[y] & 0xFFFFFEu) == (a & 0xFFFFFEu)) return y;
    return -1;
}

const uint32_t *amiga_hw_marchi_quadro(void) { return g_amiga_marchi ? s_marchi_quadro : NULL; }
int amiga_hw_altezza_visibile(void) { return s_altezza_visibile; }
int amiga_hw_larghezza_visibile(void) { return s_larghezza_visibile + 2 * g_amiga_largo; }

void amiga_hw_tasto(uint8_t raw, int rilasciato) {
    if (s_n_tasti < (int)sizeof s_tasti) s_tasti[s_n_tasti++] = (uint8_t)(raw | (rilasciato ? 0x80 : 0));
}

void amiga_hw_pot(int x, int y) { s_pot_x = x; s_pot_y = y; }

void amiga_hw_joystick(int su, int giu, int sx, int dx, int fuoco) {
    s_su = su; s_giu = giu; s_sx = sx; s_dx = dx; s_fuoco2 = fuoco;
}

void amiga_hw_mouse(int dx, int dy, int sinistro, int destro) {
    s_mx += dx; s_my += dy; s_fuoco1 = sinistro; s_destro = destro;
}

/* for the debug window */
void amiga_hw_stato(uint16_t *dmacon, uint16_t *intena, uint16_t *intreq, uint8_t *icr) {
    *dmacon = s_dmacon; *intena = s_intena; *intreq = s_intreq;
    uint8_t m, cra, crb; uint16_t ta, tb;
    amiga_cia_stato(0, &m, icr, &cra, &crb, &ta, &tb);
}

/* ------------------------------------------------------------ savestate */
#include "amiga_stato.h"
void amiga_hw_stato_dati(amiga_stato_t *s) {
    AMIGA_STATO_VAR(s, s_custom);
    AMIGA_STATO_VAR(s, s_dmacon); AMIGA_STATO_VAR(s, s_intena); AMIGA_STATO_VAR(s, s_intreq);
    AMIGA_STATO_VAR(s, s_quadri);
    AMIGA_STATO_VAR(s, s_blit_zero);
    AMIGA_STATO_VAR(s, s_altezza_visibile); AMIGA_STATO_VAR(s, s_larghezza_visibile);
    AMIGA_STATO_VAR(s, s_tavolozza);
    AMIGA_STATO_VAR(s, s_spr);
    AMIGA_STATO_VAR(s, g_amiga_largo);
    AMIGA_STATO_VAR(s, g_amiga_pf2_riga); AMIGA_STATO_VAR(s, g_amiga_pf2_periodo);
    if (s->carica) { s_n_tasti = 0; s_cop1_valido = 0; }
}
