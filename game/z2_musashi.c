/* z2_musashi.c - the fallback interpreter (tier 3, m68k-recomp-core docs/concepts/code-you-cannot-see-ahead-of-time):
 * when the game reaches code the recompiler did not translate, Musashi runs it one instruction at a time so the game
 * goes on, and the address is added to game/discovered_<version>.toml: at the next build it is C like the rest.
 *
 * Used by dispatch_override (a call to an untranslated function, game/z2_spec.c) and by hybrid_jmp_interpret (a jump
 * with an index computed at run time, game/z2_kit.c).
 *
 * Registers are synchronised from/to g_cpu (runner); memory goes through the runner's m68k_read/write functions: one
 * memory model only. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "m68k.h"
#include "genesis_runtime.h"
#include "amiga_debug.h"
#include "amiga_codice.h"
#include "z2_media.h"
#include "amiga_files.h"

extern uint64_t g_os_quadri;
int g_z2_pure_interpreter;                  /* no returns to native code: for tests */

int z2_os_call(uint32_t addr);              /* game/z2_os.c: the fake AmigaOS */
int z2_hook(uint32_t pc);                   /* game/z2_spec.c: routines replaced in C */

/* game/discovered_<version>.toml of the source tree, found from the executable's folder (build/cmake or a subfolder of
 * it); without the sources, logs/discovered_<version>.toml next to the executable */
static void discovered_file(char *b, size_t n, int here) {
    const char *v = g_amiga_codice ? g_amiga_codice->nome : "aga";
    char name[64];
    snprintf(name, sizeof name, "discovered_%s.toml", v);
    static const char *const up[] = { "../../game/", "../../../game/" };
    for (int i = 0; i < 2 && !here; i++) {
        snprintf(b, n, "%s%s%s", amiga_exe_dir(), up[i], name);
        FILE *f = fopen(b, "rb");
        if (f) { fclose(f); return; }
    }
    snprintf(b, n, "%s", amiga_file("logs", name));
}

/* Adds the address before the final `]`, rewriting the file: it stays valid TOML even if the game stops right after.
 * function = 0: a computed jump, written as a comment (the interpreter runs it anyway). */
void z2_discovered(uint32_t pc, int function) {
    static uint8_t seen[0x1000000 / 8];
    if (pc & 1 || pc >= 0x1000000u || seen[pc >> 3] >> (pc & 7) & 1) return;
    seen[pc >> 3] |= (uint8_t)(1u << (pc & 7));
    int program = pc >= Z2_PROGRAM && pc < 0x1C0000u;
    fprintf(stderr, "[new] %s $%06X, return $%06X\n", function ? "function" : "jump", pc,
            (uint32_t)m68k_read32(g_cpu.A[7]) & 0xFFFFFFu);
    amiga_esame("[new] %s $%06X%s", function ? "function" : "jump", pc, program ? "" : " outside the program");
    if (!program) return;                    /* a wrong pointer is not code */
    char name[1200];
    discovered_file(name, sizeof name, 0);
    FILE *f = fopen(name, "rb");
    if (!f) { discovered_file(name, sizeof name, 1); f = fopen(name, "rb"); }
    static char text[1 << 18];
    size_t n = 0;
    if (f) { n = fread(text, 1, sizeof text - 1, f); fclose(f); }
    text[n] = 0;
    char *end = strrchr(text, ']');
    if (!end) end = text + snprintf(text, sizeof text, "[functions]\nextra = [\n");
    *end = 0;
    f = fopen(name, "wb");
    if (!f) return;
    fprintf(f, "%s%s0x%06X,  # return $%06X, frame %llu\n]\n", text, function ? "  " : "  # jump: ", pc,
            (uint32_t)m68k_read32(g_cpu.A[7]) & 0xFFFFFFu, (unsigned long long)g_os_quadri);
    fclose(f);
}

/* --- memory bus: the runner's functions */
unsigned int m68k_read_memory_8(unsigned int address)  { return m68k_read8(address); }
unsigned int m68k_read_memory_16(unsigned int address) { return m68k_read16(address); }
unsigned int m68k_read_memory_32(unsigned int address) { return m68k_read32(address); }
void m68k_write_memory_8(unsigned int address, unsigned int value)  { m68k_write8(address, value); }
void m68k_write_memory_16(unsigned int address, unsigned int value) { m68k_write16(address, value); }
void m68k_write_memory_32(unsigned int address, unsigned int value) { m68k_write32(address, value); }

static int s_ready = 0;

static void prepare(void) {
    if (!s_ready) {
        m68k_init();
        m68k_set_cpu_type(M68K_CPU_TYPE_68020);     /* the A1200 and CD32 have a 68020 */
        s_ready = 1;
    }
}

/* g_cpu -> Musashi registers */
static void enter(void) {
    prepare();
    m68k_set_reg(M68K_REG_SR, g_cpu.SR);           /* SR first: changing S swaps A7 with the other stack */
    for (int i = 0; i < 8; i++) {
        m68k_set_reg(M68K_REG_D0 + i, g_cpu.D[i]);
        m68k_set_reg(M68K_REG_A0 + i, g_cpu.A[i]);
    }
    m68k_set_reg(M68K_REG_PC, g_cpu.PC);
}

/* Musashi registers -> g_cpu */
static void leave(void) {
    for (int i = 0; i < 8; i++) {
        g_cpu.D[i] = m68k_get_reg(NULL, M68K_REG_D0 + i);
        g_cpu.A[i] = m68k_get_reg(NULL, M68K_REG_A0 + i);
    }
    g_cpu.SR = (uint16_t)m68k_get_reg(NULL, M68K_REG_SR);
    g_cpu.PC = m68k_get_reg(NULL, M68K_REG_PC);
}

/* how much work the interpreter still does, per entry point: printed at the end of a test by
 * z2_print_interpreter().  The goal is an empty list. */
#define MAX_ENTRIES 4096
static struct { uint32_t pc; uint64_t times, instructions; } s_entries[MAX_ENTRIES];
static int s_n_entries;

static int entry(uint32_t pc) {
    for (int i = 0; i < s_n_entries; i++) if (s_entries[i].pc == pc) return i;
    if (s_n_entries == MAX_ENTRIES) return MAX_ENTRIES - 1;
    s_entries[s_n_entries].pc = pc;
    return s_n_entries++;
}

void z2_print_interpreter(void) {
    uint64_t tot = 0;
    for (int i = 0; i < s_n_entries; i++) tot += s_entries[i].instructions;
    fprintf(stderr, "[interpreter] %d entries, %llu instructions, last PC $%06X\n", s_n_entries,
            (unsigned long long)tot, s_ready ? m68k_get_reg(NULL, M68K_REG_PPC) & 0xFFFFFFu : 0);
    for (int i = 0; i < s_n_entries; i++)
        fprintf(stderr, "[interpreter] $%06X: %llu times, %llu instructions\n", s_entries[i].pc,
                (unsigned long long)s_entries[i].times, (unsigned long long)s_entries[i].instructions);
}

/* Runs the code at `pc` until it returns to its caller: the caller already pushed the return address, so it is over
 * when A7 rises above that point.  Calls leave the interpreter: translated code stays native (with its hooks), new
 * code comes back here through the miss (which records it), and calls into the fake OS are served in C. */
void z2_interpret_until_return(uint32_t pc) {
    if (z2_os_call(pc)) return;               /* the fake OS (libraries, interrupt server) is not code */
    int e = entry(pc & 0xFFFFFFu);
    s_entries[e].times++;
    g_dstat.interpretate++;
    uint32_t sp0 = g_cpu.A[7];
    g_cpu.PC = pc;
    enter();
    for (;;) {
        leave();
        if (g_cpu.A[7] > sp0) {
            /* it did not return: it reset the stack and jumps elsewhere; go on in the translated code */
            uint32_t ret = m68k_read32(sp0) & 0xFFFFFFu;
            if ((g_cpu.PC & 0xFFFFFFu) != ret && g_cpu.A[7] != sp0 + 6 && g_cpu.A[7] != sp0 + 4)
                call_by_address(g_cpu.PC & 0xFFFFFFu);
            return;
        }
        uint32_t now = g_cpu.PC & 0xFFFFFFu;
        /* routines replaced in C (game/z2_spec.c, z2_hook) are replaced here too */
        if (z2_hook(now)) {
            g_cpu.PC = m68k_read32(g_cpu.A[7]);
            g_cpu.A[7] += 4;
            enter();
            continue;
        }
        s_entries[e].instructions++;
        uint16_t op = m68k_read16(now);
        int call = (op & 0xFFC0u) == 0x4E80u || (op & 0xFF00u) == 0x6100u;
        /* The port has one stack, Musashi two: a new interrupt handler ends with an rte that returns to user mode, and
         * A7 would become Musashi's USP, never updated.  The rte is done here; for other SR changes (move to SR) the
         * other stack is kept equal. */
        if (op == 0x4E73u) {
            g_cpu.SR = m68k_read16(g_cpu.A[7]);
            g_cpu.PC = m68k_read32(g_cpu.A[7] + 2);
            g_cpu.A[7] += 6;
            return;
        }
        m68k_set_reg(g_cpu.SR & 0x2000u ? M68K_REG_USP : M68K_REG_ISP, g_cpu.A[7]);
        g_cycle_accumulator += (uint32_t)m68k_execute(1);
        if (call && (!g_z2_pure_interpreter || (m68k_get_reg(NULL, M68K_REG_PC) & 0xFFFFFFu) < Z2_PROGRAM)) {
            leave();
            uint32_t where = g_cpu.PC & 0xFFFFFFu, stack = g_cpu.A[7], ret = m68k_read32(stack);
            call_by_address(where);
            if (g_rte_pending) return;
            if (g_cpu.A[7] == stack) g_cpu.A[7] += 4;   /* the translated rts leaves the return address */
            g_cpu.PC = ret;
            enter();
            continue;
        }
        if (g_cycle_accumulator >= g_vblank_threshold) {
            leave();
            uint32_t here = g_cpu.PC;
            glue_check_vblank();
            g_cpu.PC = here;
            enter();
        }
    }
}

int z2_interpreter_ready(void) { return s_ready; }
