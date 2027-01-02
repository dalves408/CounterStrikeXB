/* setup.h - Setup on Linux (setup.c), the game files' import (firstrun_posix.c) and the texture pack (texpack.c). */
#ifndef CS_SETUP_H
#define CS_SETUP_H
int  port_setup(void);                          /* the window; does not return when the player starts the game */
int  port_setup_headless(int argc, char **argv);        /* --install <folder> [...]: the exit code */

typedef void (*setup_say)(double done, const char *what);
int  setup_stopped(void);
const char *texpack_install(const char *base, const char *beside, const char *down, setup_say say, double lo, double hi);
int  texpack_installed(const char *base);
int  steam_add(const char *program, const char *icon);   /* how many accounts' libraries it is in now */
int  steam_here(void);

/* The game files (firstrun_posix.c). Results: 0, or what port_import_why explains. */
int  port_import(const char *src, const char *dest);
int  port_import_check(const char *src);        /* only whether it is the right game */
int  port_import_complete(const char *dest);
double port_import_done(void);
const char *port_import_why(int r);
unsigned long long port_find_disc(const char *dir, char *out, size_t n);
#endif
