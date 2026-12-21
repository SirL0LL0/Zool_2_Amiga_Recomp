/* amiga_menu.h - the in-game menu (Esc, Pause or the joypad's Start): the game stops,
 * a list of items appears over the picture. The items are registered by the runner
 * (screen, volume, quit) and by the game (savestates, cheats). */
#ifndef AMIGA_MENU_H
#define AMIGA_MENU_H

#include <stddef.h>
#include <stdint.h>
#include <SDL.h>

typedef struct {
    /* the item's text, with its current value ("Volume: 80%") */
    void (*etichetta)(char *buf, size_t n);
    /* 0 = Enter/click, -1/+1 = left/right. NULL = text only */
    void (*azione)(int verso);
    /* 0 = item off (grey, cannot be chosen). NULL = always on */
    int  (*attiva)(void);
} amiga_voce_menu_t;

/* group 0 = at the top (game), 1 = at the bottom (runner), 2 = with the runner's video options (after them) */
void amiga_menu_registra(int gruppo, const amiga_voce_menu_t *voci, int n);
void amiga_menu_segna_video(void);   /* the runner: the video options registered so far end here */

int  amiga_menu_aperto(void);
void amiga_menu_apri(void);
void amiga_menu_chiudi(void);
/* a status line at the bottom, for a few seconds */
void amiga_menu_avviso(const char *testo);
/* the notice also with the menu closed (over the game's picture) */
void amiga_menu_disegna_avviso(uint32_t *q, int L, int A);
/* with the menu open every event goes through here; 1 = used */
int  amiga_menu_evento(const SDL_Event *ev);
/* draws the menu over a copy of the picture (width x height, ARGB) */
void amiga_menu_disegna(uint32_t *quadro, int larghezza, int altezza);

#endif
