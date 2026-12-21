/* amiga_files.h - the program is portable: every file it writes lives in its install folder (where the executable
 * is), in its own subfolders, never in the working directory, %APPDATA%, Documents or the registry:
 *   config/   settings.ini, cheats.ini, the launcher's keybinds.ini and config.ini
 *   saves/    savestates
 *   hiscore/  high scores
 *   logs/     debug log, crash dumps, messages
 * (Files written by the headless tests on request, AMIGA_QUADRI/AMIGA_SCATTA/AMIGA_DUMP/AMIGA_WAV..., stay in the
 * working directory: they are the test's output.) */
#ifndef AMIGA_FILES_H
#define AMIGA_FILES_H

/* the executable's folder, with the final separator */
const char *amiga_exe_dir(void);
/* exe_dir/dir/name, creating exe_dir/dir if needed (dir NULL or "" = the exe folder itself).  The result is one of a
 * few rotating static buffers: copy it if it must last. */
const char *amiga_file(const char *dir, const char *name);

#endif
