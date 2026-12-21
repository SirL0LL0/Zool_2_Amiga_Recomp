/* salti_calcolati.h - fixed-stride `jmp base(pc,dn.w)` jumps that the generator does not
 * recognise by itself: each entry gives the base and the stride, and the 16 targets
 * become a `switch` inside the same C function.  CMake inserts the calls
 * in a copy of code_generator.c (see amigarecomp/recompiler/CMakeLists.txt).
 * None in Zool so far (it was F1GP's rasteriser).
 */
#ifndef SALTI_CALCOLATI_H
#define SALTI_CALCOLATI_H

#include <stdint.h>
#include <stdio.h>
#include "m68k_decoder.h"

#define SALTI_CALCOLATI_DESTINAZIONI 16

static uint32_t salto_calcolato_passo(uint32_t base) {
    static const struct { uint32_t base, passo; } salti[] = {
        { 0xFFFFFFFFu, 0 },        /* none */
    };
    for (unsigned i = 0; i < sizeof salti / sizeof salti[0]; i++)
        if (salti[i].base == base) return salti[i].passo;
    return 0;
}

/* Immediates rewritten by the game (self-modifying code): for the instructions that read a
 * `#imm` source operand (divu, mulu, adda, movea, move...) at these addresses the generated
 * C reads the immediate from memory at every execution, instead of the constant.
 * The list belongs to the game's version: the file in the environment variable AMIGARECOMP_IMMEDIATI
 * (one hexadecimal address per line, the rest of the line and # are comments; CMake passes it,
 * for Zool 2 game/immediates_<version>.txt).  Without the variable, no variable immediates. */
#include <stdlib.h>
#include <ctype.h>

static int immediato_variabile(uint32_t pc) {
    static uint32_t siti[512];
    static int n = -1;
    if (n < 0) {
        n = 0;
        const char *nome = getenv("AMIGARECOMP_IMMEDIATI");
        FILE *f = nome ? fopen(nome, "r") : NULL;
        if (nome && !f) { fprintf(stderr, "AMIGARECOMP_IMMEDIATI: cannot open %s\n", nome); exit(1); }
        char riga[256];
        while (f && fgets(riga, sizeof riga, f)) {
            char *c = riga;
            while (*c == ' ' || *c == '\t') c++;
            if (!isxdigit((unsigned char)*c)) continue;
            if (n < (int)(sizeof siti / sizeof siti[0])) siti[n++] = (uint32_t)strtoul(c, NULL, 16);
        }
        if (f) { fclose(f); fprintf(stderr, "AMIGARECOMP_IMMEDIATI: %d variable immediates from %s\n", n, nome); }
    }
    for (int i = 0; i < n; i++)
        if (siti[i] == pc) return 1;
    return 0;
}

/* The immediate of addi/subi/cmpi (always the first extension word) as a C expression:
 * the constant, or the read from memory for the immediato_variabile sites */
static const char *immediato_c(uint32_t pc, M68KSize sz, uint32_t imm) {
    static char b[64];
    if (!immediato_variabile(pc)) snprintf(b, sizeof b, "0x%Xu", imm);
    else if (sz == M68K_SIZE_L) snprintf(b, sizeof b, "m68k_read32(0x%08Xu)", pc + 2);
    else if (sz == M68K_SIZE_B) snprintf(b, sizeof b, "(m68k_read16(0x%08Xu) & 0xFFu)", pc + 2);
    else snprintf(b, sizeof b, "m68k_read16(0x%08Xu)", pc + 2);
    return b;
}

#endif
