/* cs_borders.h -- pictures for the black bars beside (or above and below) the game: the ones that come with it and the
 * player's own, in "borders" in the player's folder (borders/README.txt says how to make one). */
#ifndef CS_BORDERS_H
#define CS_BORDERS_H
#include <stdint.h>
#include <stddef.h>

/* cs_borders.c: the list, the "border" option's choices (cs_options.c). Every program that reads settings.ini. */
void cs_borders_scan(void);                                     /* the player's folder: new pictures join the choices */
int  cs_borders_folder(char *out, unsigned n);                  /* made when it is not there, with the README and an example */
unsigned char *cs_borders_file(const char *name, const char *ext, size_t *size);  /* the player's first, then the game's; free() it */
int  cs_borders_own(const char *name, const char *ext, char *out, unsigned n);       /* the player's file for it, if it is theirs; ext NULL: the picture */
int  cs_borders_add(const char *file, const unsigned char *data, size_t n, char *said, unsigned said_n);      /* its value, or 0 */
void cs_borders_open(char *said, unsigned n);                   /* F1, config.exe: the folder (Android: a picture is picked) */

/* cs_border_draw.c: the picture for a window of W x H with the game at x, y, w, h. Two pieces (BGRA), or four around a 4:3
 * menu in a 21:9 picture, good until the next call; version changes with what they show. One thread. 0: no border, no bars, or the picture cannot be read. */
typedef struct { int x, y, w, h; const uint32_t *px; } CsBorderPiece;
#define CS_BORDER_PIECES 4
int cs_border_pieces(int W, int H, int x, int y, int w, int h, CsBorderPiece out[CS_BORDER_PIECES], unsigned *version);
/* A small picture of a screen of W x H with the game's w x h in its middle (the settings page). One thread, NULL: no memory. */
const uint32_t *cs_border_preview(int border, int W, int H, int w, int h);
#endif
