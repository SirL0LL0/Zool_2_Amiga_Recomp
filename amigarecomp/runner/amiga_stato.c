/* amiga_stato.c — savestates (see amiga_stato.h).  Files saves/state_<slot>.sav next to the executable. */
#include "amiga_files.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "genesis_runtime.h"
#include "amiga_hw.h"
#include "amiga_menu.h"
#include "amiga_stato.h"

#define FIRMA    "AMIGASTA"
#define VERSIONE 1u

void (*g_amiga_stato_gioco)(amiga_stato_t *s);
int (*g_amiga_stato_possibile)(void);
int g_amiga_stato_slot = 1;
static int s_richiesta;

void amiga_stato_blocco(amiga_stato_t *s, void *dati, size_t n) {
    if (s->carica) {
        if (s->n + n > s->cap) { s->errore = 1; return; }
        memcpy(dati, s->p + s->n, n);
    } else {
        if (s->n + n > s->cap) {
            size_t c = s->cap ? s->cap : 1u << 20;
            while (c < s->n + n) c *= 2;
            uint8_t *p = realloc(s->p, c);
            if (!p) { s->errore = 1; return; }
            s->p = p; s->cap = c;
        }
        memcpy(s->p + s->n, dati, n);
    }
    s->n += n;
}

/* all the parts, in the same order when saving and loading */
static void tutto(amiga_stato_t *s) {
    amiga_stato_blocco(s, g_amiga_mem, g_amiga_mem_size);
    AMIGA_STATO_VAR(s, g_cpu);
    amiga_glue_stato_dati(s);
    amiga_hw_stato_dati(s);
    amiga_cia_stato_dati(s);
    amiga_paula_stato_dati(s);
    if (g_amiga_stato_gioco) g_amiga_stato_gioco(s);
}

typedef struct {
    char firma[8];
    uint32_t versione, mem, a7, dati;
} testa_t;

static void nome_file(char *b, size_t n) {
    char nome[32];
    snprintf(nome, sizeof nome, "state_%d.sav", g_amiga_stato_slot);
    snprintf(b, n, "%s", amiga_file("saves", nome));
}

extern int g_amiga_inglese;
#define T(it, en) (g_amiga_inglese ? (en) : (it))

static void avviso(const char *fmt, int slot) {
    char t[64];
    snprintf(t, sizeof t, fmt, slot);
    amiga_menu_avviso(t);
    fprintf(stderr, "[stato] %s\n", t);
}

static void salva(void) {
    amiga_stato_t s = { 0 };
    tutto(&s);
    char nome[1200];                            /* the full path (saves/ next to the exe) */
    nome_file(nome, sizeof nome);
    testa_t t = { FIRMA, VERSIONE, g_amiga_mem_size, g_cpu.A[7], (uint32_t)s.n };
    memcpy(t.firma, FIRMA, 8);
    FILE *f = s.errore ? NULL : fopen(nome, "wb");
    int ok = f && fwrite(&t, sizeof t, 1, f) == 1 && fwrite(s.p, 1, s.n, f) == s.n;
    if (f && fclose(f) != 0) ok = 0;
    free(s.p);
    avviso(ok ? T("Stato %d salvato", "State %d saved") : T("Stato %d: non riesco a scriverlo", "State %d: cannot write it"), g_amiga_stato_slot);
}

static void carica(void) {
    char nome[1200];                            /* the full path (saves/ next to the exe) */
    nome_file(nome, sizeof nome);
    FILE *f = fopen(nome, "rb");
    if (!f) { avviso(T("Stato %d: vuoto", "State %d: empty"), g_amiga_stato_slot); return; }
    testa_t t;
    amiga_stato_t s = { 0 };
    int ok = fread(&t, sizeof t, 1, f) == 1 && !memcmp(t.firma, FIRMA, 8) && t.versione == VERSIONE &&
             t.mem == g_amiga_mem_size;
    if (ok) {
        s.p = malloc(t.dati ? t.dati : 1);
        s.cap = t.dati;
        ok = s.p && fread(s.p, 1, t.dati, f) == t.dati;
    }
    fclose(f);
    /* the same size as a save made now (same executable, same parts) */
    if (ok) {
        amiga_stato_t prova = { 0 };
        tutto(&prova);
        ok = !prova.errore && prova.n == t.dati;
        free(prova.p);
    }
    if (!ok) { free(s.p); avviso(T("Stato %d: file di un'altra versione", "State %d: from another version"), g_amiga_stato_slot); return; }
    if (t.a7 != g_cpu.A[7]) { free(s.p); avviso(T("Stato %d: non si carica in questo punto", "State %d: cannot be loaded here"), g_amiga_stato_slot); return; }
    s.carica = 1;
    tutto(&s);
    free(s.p);
    avviso(T("Stato %d caricato", "State %d loaded"), g_amiga_stato_slot);
}

void amiga_stato_chiedi(int cosa) {
    if (g_amiga_stato_possibile && !g_amiga_stato_possibile()) {
        amiga_menu_avviso(T("Stati: solo durante la partita", "States: only while playing"));
        return;
    }
    s_richiesta = cosa;
}

int amiga_stato_in_attesa(void) { return s_richiesta != AMIGA_STATO_NIENTE; }

void amiga_stato_esegui(void) {
    int r = s_richiesta;
    s_richiesta = AMIGA_STATO_NIENTE;
    if (r == AMIGA_STATO_SALVA) salva();
    else if (r == AMIGA_STATO_CARICA) carica();
}
