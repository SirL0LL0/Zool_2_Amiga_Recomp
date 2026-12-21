/* amiga_video_gl.h - OpenGL presentation: sharp pixels or CRT filters. */
#pragma once
#include <stdint.h>
#include <SDL.h>

/* screen models, in the launcher's order (game/z2_profile.h): the CRTs and then the
 * upscalers, soft pixels (sharp-bilinear), xBR-lv2 (Hyllian) and AMD FSR 1 (EASU + RCAS) */
enum { SCHERMO_NITIDO, SCHERMO_1084S, SCHERMO_EASYMODE, SCHERMO_SCANLINE,
       SCHERMO_MORBIDO, SCHERMO_XBR, SCHERMO_FSR, SCHERMO_3D, AMIGA_SCHERMI };

/* 3D at full resolution (SCHERMO_3D, from F1GP; not used by Zool 2): the game's 3D window, from row alto of the frame,
 * as wide and tall as given; the background (sky above the horizon, ground below), the faces (convex polygons
 * in frame pixels, in drawing order, conta[i] xy points each) and, on top, the game's
 * pixels where sopra[] is 1.  The rest of the frame goes through xBR. */
typedef struct {
    int larghezza, altezza;
    float oriz;
    float margine;                     /* wide field: the faces go from -margine to width+margine */
    float alto;                        /* the frame row where the 3D window starts */
    uint32_t cielo, terra;             /* 0xRRGGBB */
    const uint8_t *sopra;              /* width*height */
    int n;
    const uint16_t *conta;
    const uint32_t *rgb;
    const float *xy;
    int n_specchi;                     /* the last n_specchi polygons: only where specchio[] is 1 */
    /* the horizon strip: a repeating panorama (0xRRGGBB, striscia_l x striscia_a), from
     * row striscia_y of the window; column 0 of the game's frame shows its pixel striscia_x */
    const uint32_t *striscia;
    int striscia_l, striscia_a;
    float striscia_x, striscia_y;
    const uint8_t *specchio;           /* width*height */
} amiga_scena_3d_t;
void amiga_video_gl_scena(const amiga_scena_3d_t *s);
/* the field of view asked for the redrawn 3D: screen width / height, 4:3 = normal */
extern double g_amiga_campo;
enum { CAMPO_4_3, CAMPO_16_10, CAMPO_16_9, CAMPO_21_9, CAMPO_32_9, AMIGA_CAMPI };
double amiga_video_gl_campo(int campo);          /* CAMPO_* -> ratio */
const char *amiga_video_gl_nome_campo(int campo);  /* NULL: no 3D to redraw */
/* called before every presentation, if set (the game prepares the scene) */
extern void (*g_amiga_prepara_scena)(void);
const char *amiga_video_gl_nome(int modo);

int  amiga_video_gl_init(SDL_Window *win, int modo);   /* 0 = not available: use SDL_Renderer */
void amiga_video_gl_modo(int modo);                    /* SCHERMO_* */
int  amiga_video_gl_modo_attuale(void);
void amiga_video_gl_filtro(int lineare);               /* sharp pixels softened (linear filter) */
void amiga_video_gl_scala_intera(int si);              /* 1 pixel-perfect, 0 as large as possible */
/* the pixel's shape, in the launcher's order: PAL or NTSC (as on a 4:3
 * monitor of that standard) or square */
enum { ASPETTO_PAL, ASPETTO_NTSC, ASPETTO_QUADRATI, AMIGA_ASPETTI };
double amiga_video_gl_par(int aspetto);                /* width of a pixel / height */
void amiga_video_gl_aspetto(int aspetto);              /* ASPETTO_* */
void amiga_video_gl_presenta(const uint32_t *pixel);   /* ARGB frame */
/* as presenta, with the picture's area given (the tests: --foto-filtri) */
void amiga_video_gl_presenta_area(const uint32_t *pixel, int colonne, int righe);
/* the window into a BMP (the last frame presented) */
int  amiga_video_gl_foto(const char *file);
/* where the frame goes (rows x 320) in a w x h window with the pixel's shape
 * ASPETTO_*; with intera the vertical factor is an integer (the largest
 * possible), without it the window is filled */
void amiga_video_gl_rettangolo(int modo, int righe, int intera, int aspetto, int w, int h, int *vw, int *vh);
