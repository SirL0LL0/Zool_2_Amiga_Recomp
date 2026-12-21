/* amiga_console.c - the Windows console.
 *
 * The executable is a GUI application: opened normally it shows only the
 * launcher and the game, without the shell window. The console is used:
 *   - in debug mode (--debug or AMIGA_DEBUG): one is opened, or the one it
 *     was started from is used;
 *   - in the windowless tests and with --esporta-amiga started from a
 *     console: it attaches to that one, for the messages.
 * If the output is already redirected (file or pipe, as the test scripts do)
 * it stays as it is. */
#include "amiga_console.h"

#ifdef _WIN32
#include <windows.h>
#include <stdio.h>

void amiga_console_prepara(int debug) {
    DWORD tipo = GetFileType(GetStdHandle(STD_OUTPUT_HANDLE));
    if (tipo == FILE_TYPE_DISK || tipo == FILE_TYPE_PIPE) return;     /* already redirected */
    int ok = AttachConsole(ATTACH_PARENT_PROCESS);
    if (!ok && debug) ok = AllocConsole();
    if (!ok) return;
    FILE *f;
    freopen_s(&f, "CONOUT$", "w", stdout);
    freopen_s(&f, "CONOUT$", "w", stderr);
    if (debug) SetConsoleTitleA("Zool 2 - debug");
}
#else
void amiga_console_prepara(int debug) { (void)debug; }
#endif
