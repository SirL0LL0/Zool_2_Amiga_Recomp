/* amiga_hw.h - the Amiga hardware (OCS/ECS/AGA) as seen by the runner.
 *
 * The runner does not know the game: memory, custom chips, CIAs and video are
 * the Amiga's. What belongs to the game comes from g_game_spec.
 */
#pragma once
#include <stdint.h>

#define AMIGA_CLOCK_CPU     7093790u             /* the PAL Amiga's 68000 */
#define AMIGA_CICLI_RIGA    454u                 /* PAL line: 227 colour clocks */
#define AMIGA_RIGHE_QUADRO  313u                 /* 50 Hz, long frame */
#define AMIGA_CICLI_QUADRO  (AMIGA_CICLI_RIGA * AMIGA_RIGHE_QUADRO)
#define AMIGA_LARGHEZZA     512                  /* the framebuffer: overscan and wide screen */
#define AMIGA_ALTEZZA       288
#define AMIGA_LARGHEZZA_GIOCO 320                /* columns usually used (for the window) */
#define AMIGA_ALTEZZA_GIOCO 256                  /* rows usually used (PAL) */
#define AMIGA_PAR           (4.0 / 3.0 * 256.0 / 320.0)   /* shape of the PAL lowres pixel on a 4:3 */
#define AMIGA_PAR_NTSC      (4.0 / 3.0 * 200.0 / 320.0)   /* and NTSC: 200 rows fill the 4:3 */

extern uint8_t *g_amiga_mem;          /* image of chip RAM (and beyond) */
extern uint32_t g_amiga_mem_size;
extern uint64_t g_amiga_letture_vhpos;

/* CPU speed compared with the 68000 at 7.16 MHz (1 = A500, 48 = A4000):
 * the generated C counts 68000 cycles, and in a frame the CPU does
 * AMIGA_CICLI_QUADRO * g_amiga_cpu_x of them (g_vblank_threshold); beam, audio and
 * custom chip time stay the real ones (cycles / g_amiga_cpu_x) */
extern uint32_t g_amiga_cpu_x;

/* in amiga_glue.c: delivers the pending interrupts early; jumps to the frame's end */
void amiga_interrupt_presto(void);
void amiga_glue_salta_al_quadro(void);

void     amiga_hw_init(void);
/* the CIAs' timers brought up to now (they raise their interrupts); the CPU cycles to the next one, UINT64_MAX none */
uint64_t amiga_hw_eventi(void);
/* wide screen (amiga_hw.c): extra pixels per side, wide rows, PF2 wrapping */
extern int g_amiga_largo;
extern int (*g_amiga_riga_larga)(int riga);
extern int g_amiga_pf2_riga, g_amiga_pf2_periodo;
/* chosen format (menu, settings.ini, AMIGA_FORMATO=1): 1 = 16:9.  The game reads it and
 * sets g_amiga_formato_possibile = 1 if it can do it (amiga_glue.c) */
extern int g_amiga_formato_largo, g_amiga_formato_possibile;
/* around the drawing of each frame (amiga_glue.c): the game prepares a different picture (objects
 * halfway) and puts the memory back afterwards */
extern void (*g_amiga_prima_del_disegno)(void);
extern void (*g_amiga_dopo_il_disegno)(void);
/* the next write to custom register off (CPU or copper) takes the value v */
void     amiga_hw_sostituisci_scrittura(uint32_t off, uint16_t v);
extern int g_amiga_ritmo_pal;                 /* 1 = one VBlank in 6 does not arrive: 50 Hz for those who count them */
uint16_t amiga_hw_colore(int i);              /* COLORxx at this moment, $0RGB */
/* The write marks (full-resolution 3D, from F1GP): if g_amiga_marchi is set, every
 * byte of memory written by the processor or the blitter takes g_amiga_marchio_ora, and when
 * the frame is composed the mark of every pixel is read too (the most recent of its bitplanes). */
extern uint32_t *g_amiga_marchi, g_amiga_marchio_ora;
/* diagnostics: if set, every memory write of the processor (blitter = 0) or of the blitter (1);
 * if it returns 1 the write is not done */
extern int (*g_amiga_osserva_scrittura)(uint32_t a, int blitter);
extern uint32_t g_amiga_ultimo_ritorno;        /* the return address of the last call */
extern void (*g_amiga_osserva_blit)(void);  /* if set, at every BLTSIZE before the blit */
uint16_t amiga_hw_registro(uint32_t off);   /* a custom register as it is now ($DFF000 + off) */
uint32_t amiga_hw_cop1lc_quadro(void);      /* the copper list of the frame being drawn (COP1LC at the last vertical blank) */
uint32_t amiga_hw_tavolozza(int i);         /* palette entry i (24 bits) as it is now */
const uint32_t *amiga_hw_marchi_quadro(void);   /* AMIGA_LARGHEZZA per row, NULL if off */
int      amiga_hw_riga_di(uint32_t a);          /* the shown row that starts at that address, -1 */
void     amiga_hw_pot(int x, int y);           /* analogue joystick: POT1DAT, 0-255 */
int      amiga_hw_audio(int16_t **campioni);   /* the frame's stereo samples at 48 kHz, then clears them */

/* registers and peripherals */
uint8_t  amiga_hw_read8(uint32_t addr);
uint16_t amiga_hw_read16(uint32_t addr);
void     amiga_hw_write8(uint32_t addr, uint8_t val);
void     amiga_hw_write16(uint32_t addr, uint16_t val);

/* pending and enabled interrupts: level 1-7, 0 = none */
int      amiga_hw_livello_interrupt(void);

/* frame end: copper + bitplanes into the framebuffer, keyboard, VBlank */
void     amiga_hw_fine_quadro(void);
const uint32_t *amiga_hw_framebuffer(void);
extern uint64_t g_amiga_cambi_schermo;     /* the game's real frames */
/* rows used by the game, from the framebuffer's top: the video window
 * (DIWSTOP - DIWSTRT); below is always black */
int      amiga_hw_altezza_visibile(void);
int      amiga_hw_larghezza_visibile(void);      /* the same for the columns */

/* inputs from the host */
void     amiga_hw_tasto(uint8_t codice_raw, int rilasciato);
void     amiga_hw_joystick(int su, int giu, int sx, int dx, int fuoco);
void     amiga_hw_mouse(int dx, int dy, int sinistro, int destro);   /* port 0 */
