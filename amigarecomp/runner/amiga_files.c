/* amiga_files.c - paths in the install folder (amiga_files.h). */
#include "amiga_files.h"
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <direct.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

const char *amiga_exe_dir(void) {
    static char dir[1024];
    if (dir[0]) return dir;
#ifdef _WIN32
    DWORD n = GetModuleFileNameA(NULL, dir, sizeof dir - 1);
    if (n == 0 || n >= sizeof dir - 1) { strcpy(dir, ".\\"); return dir; }
    dir[n] = 0;
#else
    ssize_t n = readlink("/proc/self/exe", dir, sizeof dir - 1);
    if (n <= 0) { strcpy(dir, "./"); return dir; }
    dir[n] = 0;
#endif
    char *a = strrchr(dir, '/'), *b = strrchr(dir, '\\');
    char *s = a > b ? a : b;
    if (s) s[1] = 0; else strcpy(dir, "./");
    return dir;
}

const char *amiga_file(const char *dir, const char *name) {
    static char buf[8][1200];
    static int k;
    char *p = buf[k++ & 7];
    if (dir && dir[0]) {
        snprintf(p, sizeof buf[0], "%s%s", amiga_exe_dir(), dir);
#ifdef _WIN32
        _mkdir(p);
#else
        mkdir(p, 0755);
#endif
        snprintf(p, sizeof buf[0], "%s%s/%s", amiga_exe_dir(), dir, name);
    } else {
        snprintf(p, sizeof buf[0], "%s%s", amiga_exe_dir(), name);
    }
    return p;
}
