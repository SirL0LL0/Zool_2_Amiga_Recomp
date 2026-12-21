/* amiga_crash.c - a crash of the native program (invalid memory access
 * in the runner's C or in the generated one): instead of vanishing without
 * a word, it writes to stderr (or to the log with --debug) the exception's
 * code, the address in the program and the 68k state, and saves
 * error_frame.bmp and error_memory.bin as the other errors do.
 * Kept apart so as not to mix windows.h with the rest of the runner. */
#include <windows.h>
#include <stdio.h>
#include <io.h>

static void (*s_al_crash)(const char *perche);

static LONG WINAPI filtro(EXCEPTION_POINTERS *e) {
    static volatile LONG dentro;
    if (InterlockedExchange(&dentro, 1)) return EXCEPTION_CONTINUE_SEARCH;   /* crash within the crash */
    EXCEPTION_RECORD *r = e->ExceptionRecord;
    HMODULE m = NULL;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)r->ExceptionAddress, &m);
    fprintf(stderr, "[crash] exception $%08lX at address %p (module %p, +$%llX)",
            r->ExceptionCode, r->ExceptionAddress, (void *)m,
            m ? (unsigned long long)((char *)r->ExceptionAddress - (char *)m) : 0ull);
    if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2)
        fprintf(stderr, ", %s of %p", r->ExceptionInformation[0] ? "write" : "read",
                (void *)r->ExceptionInformation[1]);
    fprintf(stderr, "\n");
    char perche[160];
    snprintf(perche, sizeof perche, "program crash: exception $%08lX at +$%llX of the module", r->ExceptionCode,
             m ? (unsigned long long)((char *)r->ExceptionAddress - (char *)m) : 0ull);
    if (s_al_crash) s_al_crash(perche);
    fflush(stderr);
    return EXCEPTION_EXECUTE_HANDLER;
}

/* where stderr writes (with --debug it is the log, reopened with freopen: the
 * standard Windows handle would stay the old one) */
static HANDLE errore_win(void) {
    intptr_t h = _get_osfhandle(_fileno(stderr));
    return h != -1 ? (HANDLE)h : GetStdHandle(STD_ERROR_HANDLE);
}

/* before everything else (also inside a fiber, also with the stack almost
 * used up): code and address written at once with WriteFile, without the C
 * buffer, and the stack's state; then the filter above does the rest */
static LONG WINAPI vettoriale(EXCEPTION_POINTERS *e) {
    DWORD c = e->ExceptionRecord->ExceptionCode;
    /* also the other serious exceptions (corrupted heap $C0000374, invalid
     * handle...): only the code, once, because Windows handles some of them
     * by itself */
    if (c != EXCEPTION_ACCESS_VIOLATION && c != EXCEPTION_STACK_OVERFLOW && c != EXCEPTION_ILLEGAL_INSTRUCTION) {
        static volatile LONG altre;
        if (c >= 0xC0000000u && c != 0xC0000420u && !InterlockedExchange(&altre, 1)) {
            char b[96];
            DWORD scritti;
            int n = wsprintfA(b, "[crash] exception $%08lX (not fatal until something stops it)\r\n", c);
            WriteFile(errore_win(), b, (DWORD)n, &scritti, NULL);
        }
        return EXCEPTION_CONTINUE_SEARCH;
    }
    static volatile LONG volte;
    if (InterlockedIncrement(&volte) > 1) return EXCEPTION_CONTINUE_SEARCH;
    HMODULE m = NULL;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)e->ExceptionRecord->ExceptionAddress, &m);
    char b[256];
    int n = wsprintfA(b, "[crash] (at once) exception $%08lX at +$%lX of the module, stack %p\r\n", c,
                      (unsigned long)((char *)e->ExceptionRecord->ExceptionAddress - (char *)m), (void *)&b);
    DWORD scritti;
    WriteFile(errore_win(), b, (DWORD)n, &scritti, NULL);
    /* the C call stack (offsets in the runner's module, for
     * llvm-symbolizer): in a recursion the repeating loop shows */
    void *f[40];
    USHORT k = RtlCaptureStackBackTrace(0, 40, f, NULL);
    HMODULE io = GetModuleHandleA(NULL);
    n = wsprintfA(b, "[crash] stack:");
    WriteFile(errore_win(), b, (DWORD)n, &scritti, NULL);
    for (USHORT i = 0; i < k; i++) {
        n = wsprintfA(b, " +%lX", (unsigned long)((char *)f[i] - (char *)io));
        WriteFile(errore_win(), b, (DWORD)n, &scritti, NULL);
    }
    WriteFile(errore_win(), "\r\n", 2, &scritti, NULL);
    return EXCEPTION_CONTINUE_SEARCH;
}

/* at every exit of the program: the frame and the C stack of whoever called exit
 * (a test game once exited with code 1 without a word) */
static void all_uscita(void) {
    extern unsigned long long g_os_quadri;
    char b[128];
    DWORD scritti;
    int n = wsprintfA(b, "[exit] exit at frame %lu, stack:", (unsigned long)g_os_quadri);
    WriteFile(errore_win(), b, (DWORD)n, &scritti, NULL);
    void *f[24];
    USHORT k = RtlCaptureStackBackTrace(1, 24, f, NULL);
    HMODULE io = GetModuleHandleA(NULL);
    for (USHORT i = 0; i < k; i++) {
        n = wsprintfA(b, " +%lX", (unsigned long)((char *)f[i] - (char *)io));
        WriteFile(errore_win(), b, (DWORD)n, &scritti, NULL);
    }
    WriteFile(errore_win(), "\r\n", 2, &scritti, NULL);
}

void amiga_crash_init(void (*al_crash)(const char *perche)) {
    s_al_crash = al_crash;
    atexit(all_uscita);
    ULONG riserva = 64 * 1024;
    SetThreadStackGuarantee(&riserva);
    AddVectoredExceptionHandler(1, vettoriale);
    SetUnhandledExceptionFilter(filtro);
}
