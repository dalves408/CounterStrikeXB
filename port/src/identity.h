/* identity.h - a player's own Xbox console identity and Xbox Live (Insignia) accounts, checked and put into this copy of the
 * game (identity.c). The files are those insignia_setup.exe writes on Windows. */
#ifndef CS_IDENTITY_H
#define CS_IDENTITY_H
#include <stddef.h>
#include <stdint.h>
struct SDL_IOStream;

enum { ID_KEY_NONE, ID_KEY_GIVEN, ID_KEY_PROVED };      /* PROVED: the console's BIOS, or the accounts it signed, say so */
enum { ID_ACC_NONE, ID_ACC_SAVED, ID_ACC_NEW };         /* SAVED: already in this copy's drive */
typedef struct {
    uint8_t eeprom[256], hd[16], lan[16], sector[11][512];
    uint8_t mcpx[512], *bios;
    size_t bios_n;
    int has_eeprom, key, has_lan, accounts, has_mcpx;
    int no_match;                       /* that BIOS and boot ROM do not open that EEPROM */
    int changed, saved;                 /* something to save; an identity is in this copy already */
    char tags[200], serial[5];
} Identity;

void id_load(Identity *);                                       /* what this copy has */
/* Any of the files, known by its size and contents: 1 taken. why: what it was, or why not. */
int  id_add(Identity *, struct SDL_IOStream *, char *why, size_t n);
int  id_add_files(Identity *, char *const *paths, int count, char *why, size_t n);
int  id_ready(const Identity *, char *why, size_t n);           /* can it be saved? */
int  id_save(Identity *, char *why, size_t n);
int  id_remove(void);                                           /* identity, key and accounts gone from this copy */
void id_clear(Identity *);                                      /* wiped from memory */
const char *port_game_dir(void);                                /* main_posix.c: where the game was found, or NULL */
#endif
