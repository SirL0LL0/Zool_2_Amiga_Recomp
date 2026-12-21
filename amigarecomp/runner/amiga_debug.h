/* amiga_debug.h - the runner's debug mode: recording always on and an
 * inspection window while playing.
 *
 * Always on (they cost little, they run without a window too):
 *   - ring of calls: every JSR/BSR with frame, return address, A7
 *   - ring of writes to the watched variables: old and new value
 *     and the most recent call (where the game was)
 *   - ring of messages, which the game reports with amiga_debug_messaggio()
 *     (they also end up in logs/messages.log)
 * F11 opens/closes the window, Shift+F11 saves everything in debug_dump.txt.
 *
 * The engine does not know the game: variables and hooks are declared by the game
 * in g_debug_gioco (game/z2_debug.c).
 */
#pragma once
#include <stdint.h>
#include <SDL.h>

typedef enum { DV_U8, DV_U16, DV_U32, DV_HEX8, DV_HEX16, DV_CIFRE8 } debug_formato_t;

typedef struct {
    uint32_t indirizzo;
    debug_formato_t formato;     /* DV_CIFRE8: 8 decimal digits, one per byte */
    const char *nome;
} debug_var_t;

/* call to a function that will return to 'ritorno': the game appends
 * its observations to it (for example "message composed") */
typedef struct {
    uint32_t ritorno;
    void (*fn)(uint32_t ritorno);
} debug_aggancio_t;

typedef struct {
    const debug_var_t *var;
    int n_var;
    const debug_aggancio_t *agganci;
    int n_agganci;
    const char *annotazioni;     /* CSV address,name,notes for the functions' names */
} debug_gioco_t;

extern const debug_gioco_t g_debug_gioco;

/* on: F11 (window), Shift+F11 (dump), messages.log and the watched
 * variables; otherwise only the game's hooks stay. apri_finestra:
 * the window at once */
void amiga_debug_init(int attivo, int apri_finestra);
void amiga_debug_chiamata(uint32_t ritorno, uint32_t a7);
void amiga_debug_scrittura(uint32_t indirizzo, int taglia, uint32_t vecchio, uint32_t nuovo);
void amiga_debug_messaggio(int numero, const char *testo);
void amiga_debug_quadro(uint64_t quadro);
int  amiga_debug_evento(const SDL_Event *ev);    /* 1 = consumed */
void amiga_debug_dump(const char *file);

/* counters for the window (always on: increments only) */
typedef struct {
    uint64_t chiamate;           /* JSR/BSR of the recompiled code */
    uint64_t os;                 /* system functions in C */
    uint64_t interpretate;       /* entries into Musashi (code loaded at run time) */
    uint64_t salti;              /* indirect JMPs resolved on the fly */
    uint64_t custom_l, custom_s; /* custom chip registers read/written */
    uint64_t cia;                /* CIA accesses */
    uint64_t suoni, suoni_saltati, file;
} debug_stat_t;
extern debug_stat_t g_dstat;

/* coverage of the games played (--debug): what happened, added to
 * that of the earlier sessions in copertura_giocatore.txt/.bin in
 * logs/. tipo: "api", "suono", "file", "menu", "tasto", "manca"... */
void amiga_debug_evento_gioco(const char *tipo, const char *nome);
void amiga_debug_api(int lib, int k, const char *libreria, const char *funzione);
void amiga_debug_copertura(uint8_t *bitmap, uint32_t byte);   /* the bitmap of the call points */
void amiga_debug_salva(void);                                 /* coverage to disk (also on exit) */

/* what is new to examine (--debug): one line in esame/novita.txt in
 * logs/, after those of the earlier sessions. It gets the
 * events never seen, errors, crashes, closes, skipped sounds: the log
 * <game>_debug.log can be deleted at any time, and novita.txt is
 * emptied after reading it (the game's messages in esame/messaggi.txt) */
void amiga_esame(const char *formato, ...);

/* bitmap of the watched variables: a fast test inside m68k_write* */
#define AMIGA_DEBUG_FINO_A 0x400000u
extern uint8_t g_debug_osservati[AMIGA_DEBUG_FINO_A / 8];
static inline int amiga_debug_osservato(uint32_t a) {
    return a < AMIGA_DEBUG_FINO_A && (g_debug_osservati[a >> 3] >> (a & 7) & 1);
}
