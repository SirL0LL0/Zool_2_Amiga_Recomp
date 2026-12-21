/* amiga_paula.c - the Amiga's audio: Paula, 4 DMA channels of 8-bit samples.
 *
 * Per channel: AUDxLC (pointer), AUDxLEN (length in words), AUDxPER
 * (period in cycles of the audio clock, 3,546,895 Hz PAL), AUDxVOL (0-64).
 * When the channel's DMA is switched on, Paula copies LC and LEN into its internal
 * counters and reads the sample byte by byte at the period's pace; at the end of the
 * length it reloads LC/LEN (that is how loops are made) and raises the channel's
 * interrupt (INTREQ bit 7+x). Channels 0 and 3 on the left, 1 and 2 on the right.
 *
 * The time is the game's: at every write to an audio register the samples
 * up to the current cycle are generated first, then the write is applied;
 * at the frame's end the frame is completed. Output at 48 kHz stereo.
 */
#include "amiga_paula.h"
#include "amiga_hw.h"
#include <string.h>

#define CLOCK_AUDIO   3546895.0           /* PAL */
#define CLOCK_CPU     ((double)AMIGA_CLOCK_CPU)

typedef struct {
    uint32_t lc, ptr;        /* register and internal counter */
    uint16_t len, resto;     /* words: register and remaining */
    uint16_t per, vol;
    int dma;                 /* DMA on */
    double fase;             /* fraction of a sample already passed */
    int byte;                /* 0/1: which byte of the current word */
    int8_t campione;
} canale_t;

static canale_t s_c[4];
static uint64_t s_cicli_fatti;          /* game time already turned into audio */
static double s_resto_campioni;
static int16_t s_buf[48000 * 2];        /* up to one second of stereo */
static int s_n;                          /* stereo samples ready */
static int s_volume = 100;               /* percent */
static uint16_t *s_intreq;

void amiga_paula_init(uint16_t *intreq) { s_intreq = intreq; memset(s_c, 0, sizeof s_c); }
void amiga_paula_volume(int percento) { s_volume = percento; }

static int8_t leggi(uint32_t a) {
    return a < g_amiga_mem_size ? (int8_t)g_amiga_mem[a] : 0;
}

static void avvia(canale_t *c) {
    c->ptr = c->lc & 0x1FFFFE;
    c->resto = c->len ? c->len : 0xFFFF;
    c->byte = 0;
    c->fase = 0;
    c->campione = leggi(c->ptr);
}

/* moves to the next byte; at the end of a block reloads and requests the interrupt */
static void prossimo(canale_t *c, int n) {
    if (c->byte == 0) { c->byte = 1; c->campione = leggi(c->ptr + 1); return; }
    c->byte = 0;
    c->ptr += 2;
    if (--c->resto == 0) {
        c->ptr = c->lc & 0x1FFFFE;
        c->resto = c->len ? c->len : 0xFFFF;
        if (s_intreq) *s_intreq |= (uint16_t)(0x0080 << n);
    }
    c->campione = leggi(c->ptr);
}

static void genera(int quanti) {
    for (int k = 0; k < quanti && s_n < 48000; k++) {
        int sx = 0, dx = 0;
        for (int n = 0; n < 4; n++) {
            canale_t *c = &s_c[n];
            if (!c->dma || c->per < 64) continue;
            int v = c->campione * (c->vol > 64 ? 64 : c->vol);      /* -8192..8128 */
            if (n == 0 || n == 3) sx += v; else dx += v;
            c->fase += CLOCK_AUDIO / c->per / 48000.0;
            while (c->fase >= 1.0) { c->fase -= 1.0; prossimo(c, n); }
        }
        s_buf[s_n * 2]     = (int16_t)(sx * 2 * s_volume / 100);
        s_buf[s_n * 2 + 1] = (int16_t)(dx * 2 * s_volume / 100);
        s_n++;
    }
}

void amiga_paula_avanza(uint64_t cicli) {
    if (cicli <= s_cicli_fatti) return;
    double campioni = (double)(cicli - s_cicli_fatti) * 48000.0 / CLOCK_CPU + s_resto_campioni;
    int n = (int)campioni;
    s_resto_campioni = campioni - n;
    s_cicli_fatti = cicli;
    genera(n);
}

void amiga_paula_registro(uint32_t off, uint16_t v) {
    int n = (int)((off - 0xA0) >> 4);
    if (n < 0 || n > 3) return;
    canale_t *c = &s_c[n];
    switch (off & 0x0F) {
    case 0x0: c->lc = (c->lc & 0x0000FFFF) | (uint32_t)v << 16; break;
    case 0x2: c->lc = (c->lc & 0xFFFF0000) | (v & 0xFFFE); break;
    case 0x4: c->len = v; break;
    case 0x6: c->per = v; break;
    case 0x8: c->vol = v & 0x7F; break;
    }
}

/* AMIGA_AUDIO_LOG=file: every note start (diagnostics) */
#include <stdio.h>
#include <stdlib.h>
static FILE *s_log;
static int s_log_pronto;

void amiga_paula_dmacon(uint16_t prima, uint16_t dopo) {
    if (!s_log_pronto) { s_log_pronto = 1; if (getenv("AMIGA_AUDIO_LOG")) s_log = fopen(getenv("AMIGA_AUDIO_LOG"), "w"); }
    if (!(dopo & 0x0200)) dopo = 0;                   /* without DMAEN everything stops */
    if (!(prima & 0x0200)) prima = 0;
    for (int n = 0; n < 4; n++) {
        int era = (prima >> n) & 1, ora = (dopo >> n) & 1;
        if (ora && !era) {
            s_c[n].dma = 1; avvia(&s_c[n]);
            if (s_log) fprintf(s_log, "%llu %d %06X %u %u %u\n", (unsigned long long)s_cicli_fatti, n,
                               s_c[n].lc, s_c[n].len, s_c[n].per, s_c[n].vol);
        }
        else if (!ora && era) s_c[n].dma = 0;
    }
}

void (*g_amiga_audio_extra)(int16_t *buf, int n, int volume);

int amiga_paula_prendi(int16_t **campioni) {
    *campioni = s_buf;
    int n = s_n;
    if (g_amiga_audio_extra && n) g_amiga_audio_extra(s_buf, n, s_volume);
    s_n = 0;
    return n;
}

/* for the debug window */
void amiga_paula_stato(int n, uint32_t *lc, uint16_t *len, uint16_t *per, uint16_t *vol) {
    *lc = s_c[n].lc; *len = s_c[n].len; *per = s_c[n].per; *vol = s_c[n].vol;
}
int amiga_paula_acceso(int n) { return s_c[n].dma; }

/* ------------------------------------------------------------ savestate */
#include "amiga_stato.h"
void amiga_paula_stato_dati(amiga_stato_t *s) {
    AMIGA_STATO_VAR(s, s_c);
    AMIGA_STATO_VAR(s, s_cicli_fatti);
    AMIGA_STATO_VAR(s, s_resto_campioni);
    if (s->carica) s_n = 0;                  /* the audio already ready belongs to the moment left */
}
