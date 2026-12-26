/* PS Vita backend: extras beyond platform.h, used by the Vita apps (tests/vita/). */
#ifndef TOMI_PLAT_VITA_H
#define TOMI_PLAT_VITA_H

#define PLAT_VITA_DATA_ROOT "ux0:data/tomi"
/* the PC release's files (its .ttarch and MonkeyIsland101.exe, for the script key): used when this
   folder has the exe, unless ux0:data/tomi/use-ipad.txt exists (a choice: the Vita port
   runs the PC version; the iPad files stay as the fallback). Its saves: PLAT_VITA_SAVE_ROOT "_pc". */
#define PLAT_VITA_DATA_ROOT_PC "ux0:data/tomi_pc"
/* save games: the app's own folder, named after its title id (plat_save_*) */
#define PLAT_VITA_SAVE_ROOT "ux0:data/TOMI00001"

/* Start / stop the log file <data root>/log.txt (the four before it are kept as
   log-previous.txt, log-previous2.txt ... log-previous4.txt). Before plat_vita_log_open, lines only go to sceClibPrintf. */
int  plat_vita_log_open(void);
/* The same as <data root>/<name>.txt (<name>-previous.txt): the game program's own log. */
int  plat_vita_log_open_as(const char *name);
void plat_vita_log_close(void);

/* How much memory the system gave the game and what the C heap got of it (one log line). */
void plat_vita_memory_report(void);

/* One line to the log file and sceClibPrintf, with a "[seconds]" prefix. */
void plat_vita_write_line(const char *text);

/* Also send every plat_log line to hook (e.g. the on-screen text). */
void plat_vita_set_log_hook(void (*hook)(const char *line));

#endif
