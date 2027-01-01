/* port.h - between the port's own files (port/src). */
#ifndef CS_PORT_H
#define CS_PORT_H
void port_fatal(const char *text);         /* a message the player sees before the game ends */
int  cs_port_main(int argc, char **argv);
int  port_window_main(int (*guest)(void)); /* the window on this thread, the game on another; the game's exit code */
int  port_plain_main(int (*guest)(void), const char *title);   /* the same without the game: Setup, the settings program */
void port_player_folders(void);           /* CS_DATA_DIR and what follows from it */
void port_plain_end(void);                 /* its window was closed */
int  port_open_folder(const char *path);   /* in the system's file manager */
void port_crash_reports(void);
void port_dump_threads(void);              /* every thread's native and guest call chain, to the log */
#ifdef __ANDROID__
void port_window_pausing(void);            /* the app is leaving the screen: no picture is under way when this returns */
void port_window_fresh(void);              /* Android gave the window a new surface */
void port_android_quit(void);
#endif
#endif
