/* amiga_stato.h — savestates: memory, CPU, custom chips, CIAs, Paula and the game's state.
 *
 * In a static recompilation the C stack is part of the state: saving and loading happen only at a
 * point of the game's code where the native stack is always the same (for Zool 2 the game loop's
 * SYNCRO called from MAIN_RTN).  The runner records the request (menu, F5/F9), the game calls
 * amiga_stato_esegui() at that point.  A file is loaded only if A7 is the one of the save. */
#ifndef AMIGA_STATO_H
#define AMIGA_STATO_H
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint8_t *p;
    size_t n, cap;
    int carica;      /* 0 = saving into p, 1 = reading from p */
    int errore;      /* read past the end */
} amiga_stato_t;

/* a block of data: copied into p when saving, read from p when loading */
void amiga_stato_blocco(amiga_stato_t *s, void *dati, size_t n);
#define AMIGA_STATO_VAR(s, v) amiga_stato_blocco((s), &(v), sizeof(v))

/* the runner's parts */
void amiga_hw_stato_dati(amiga_stato_t *s);
void amiga_cia_stato_dati(amiga_stato_t *s);
void amiga_paula_stato_dati(amiga_stato_t *s);
void amiga_glue_stato_dati(amiga_stato_t *s);
/* the game's part (the variables of its hooks); after loading s->carica = 1 */
extern void (*g_amiga_stato_gioco)(amiga_stato_t *s);

enum { AMIGA_STATO_NIENTE, AMIGA_STATO_SALVA, AMIGA_STATO_CARICA };
#define AMIGA_STATO_SLOT 9
extern int g_amiga_stato_slot;          /* 1..AMIGA_STATO_SLOT */

/* request from the runner: done at the game's next safe point */
void amiga_stato_chiedi(int cosa);
int  amiga_stato_in_attesa(void);
/* from the game, at the safe point: does the pending request */
void amiga_stato_esegui(void);
/* the game has a safe point now (while playing): otherwise the request is refused at once */
extern int (*g_amiga_stato_possibile)(void);

#endif
