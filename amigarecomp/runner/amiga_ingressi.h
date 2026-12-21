/* amiga_ingressi.h - the PC's keyboard and joypads to the Amiga's joystick, mouse and
 * keys, as bound in the launcher. */
#ifndef AMIGA_INGRESSI_H
#define AMIGA_INGRESSI_H

#include <SDL.h>

/* same order as the launcher's buttons (game/z2_profile.h).  Zool 2 has a one-button
 * joystick: jumping is "up"; AZ_SALTO also gives it to a button (the joypad's second).
 * AZ_OPZIONI is the Amiga's Space key. */
enum {
    AZ_SU, AZ_GIU, AZ_SINISTRA, AZ_DESTRA, AZ_FUOCO, AZ_SALTO, AZ_OPZIONI,
    AZ_NUMERO
};

typedef struct {
    int tasto[AZ_NUMERO];    /* SDL scancode, 0 = none */
    int pad[AZ_NUMERO];      /* RECOMP_LAUNCHER_PAD_* code, 0 = none */
} amiga_associazioni_t;

typedef struct {
    int su, giu, sx, dx, fuoco;     /* joystick in port 2 */
    int mouse_sx, mouse_dx;         /* buttons held down by keys or pad */
    int mdx, mdy;                   /* pointer movement from the stick, in Amiga pixels */
    int pot_x, pot_y;               /* analogue joystick, 0-255, 128 at the centre */
} amiga_stato_ingressi_t;

void amiga_ingressi_default(amiga_associazioni_t *a);
void amiga_ingressi_imposta(const amiga_associazioni_t *a);
/* the sticks' dead zone, in percent */
void amiga_ingressi_zona(int percento);
/* 1 if the event was used (bound key, joypad): it goes no further */
int  amiga_ingressi_evento(const SDL_Event *ev);
/* the frame's state; the bound Amiga keys (Space, Return...) are
 * sent to the emulated keyboard when they change */
void amiga_ingressi_quadro(amiga_stato_ingressi_t *st, int sensibilita);
/* the game uses the analogue joystick: the stick does not count as a digital joystick too */
extern int g_amiga_pad_analogico;
/* the game filters the jump button (AZ_SALTO): it gets whether it is pressed, returns whether to hold "up" and in
 * *orizzontale a direction to add (-1 left, +1 right, 0 none: jump off a wall) */
/* the game filters the jump button (pressed, su = the keyboard's up arrow); *orizzontale: +-1 forces
 * that direction, +-2 forbids the opposite one (2: wall on the right, no left; -2: no right) */
extern int (*g_amiga_filtro_salto)(int premuto, int su, int *orizzontale);
/* the game says whether it is being played: only there the joypad's "up" is off when Jump has a button
 * (in the game's menus up is needed); NULL = always */
extern int (*g_amiga_in_gioco)(void);
/* a menu is open: Space is also used for typing */
extern int g_amiga_nel_menu;
/* when the menu closes: what is still pressed does not count until it is released */
void amiga_ingressi_dopo_menu(void);
/* the actions pressed in the last frame (AZ_* indices): for games that read a multi-button joypad */
extern int g_amiga_azione[];

#endif
