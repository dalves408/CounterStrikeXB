/* port.h - between the port's own files (port/src). */
#ifndef CS_PORT_H
#define CS_PORT_H
void port_fatal(const char *text);         /* a message the player sees before the game ends */
int  cs_port_main(int argc, char **argv);
int  port_window_main(int (*guest)(void)); /* the window on this thread, the game on another; the game's exit code */
void port_crash_reports(void);
void port_dump_threads(void);              /* every thread's native and guest call chain, to the log */
#endif
