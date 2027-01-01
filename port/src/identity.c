/* identity.c - the checks of insignia/insignia_setup.c for Linux and Android, where the player hands over their files in any
 * order and by any name: the console's EEPROM (eeprom.bin), its hard-drive key (hddinfo.txt, or worked out of the EEPROM
 * with the console's BIOS and MCPX boot ROM), and its drive for the accounts on it (a dump, its first sectors, or xemu's
 * .qcow2). What the steps are is explained there. Nothing here goes on a network or into a log, and no key is built in. */
#include <windows.h>
#include <SDL3/SDL.h>
#include <sys/stat.h>
#include "kernel.h"
#include "cs_settings.h"
#include "identity.h"

#define SECTORS 11                          /* 9 machine account, 10, 11 directory, 12-19 accounts */
#define wipe(p, n) SecureZeroMemory((p), (n))

static uint32_t rd32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint64_t be64(const uint8_t *p) { return (uint64_t)be32(p) << 32 | be32(p + 4); }

static uint32_t ee_sum(const uint8_t *p, unsigned n)
{
    uint64_t s = 0;
    unsigned i;
    for (i = 0; i + 4 <= n; i += 4) s += rd32(p + i);
    return ~((uint32_t)(s >> 32) + (uint32_t)s);
}
static int sector_ok(const uint8_t *s)
{
    uint64_t sum = 0;
    uint32_t v;
    int i;
    if (rd32(s) != 0x79132568u || rd32(s + 0x1FC) != 0xAA550000u) return 0;
    for (i = 0; i < 512; i += 4) if (i != 0x1F8) sum += rd32(s + i);
    v = (uint32_t)sum + (uint32_t)(sum >> 32);
    if (v < (uint32_t)sum) v++;
    return ~v == rd32(s + 0x1F8);
}

static void hmac(const uint8_t *key, unsigned kn, const uint8_t *d, unsigned n, uint8_t out[20]) { xbox_XcHMAC(key, kn, d, n, NULL, 0, out); }
static void sha1(const uint8_t *d, unsigned n, uint8_t out[20])
{
    XBOX_SHA_CONTEXT c;
    xbox_XcSHAInit(&c); xbox_XcSHAUpdate(&c, d, n); xbox_XcSHAFinal(&c, out);
    wipe(&c, sizeof c);
}
static void rc4(const uint8_t *key, unsigned kn, uint8_t *d, unsigned n)
{
    uint8_t s[256], t;
    unsigned i, j = 0, k;
    for (i = 0; i < 256; i++) s[i] = (uint8_t)i;
    for (i = 0; i < 256; i++) { j = (j + s[i] + key[i % kn]) & 255; t = s[i]; s[i] = s[j]; s[j] = t; }
    i = j = 0;
    for (k = 0; k < n; k++) { i = (i + 1) & 255; j = (j + s[i]) & 255; t = s[i]; s[i] = s[j]; s[j] = t; d[k] ^= s[(s[i] + s[j]) & 255]; }
}

/* ---- the game's own default.xbe: the title's LAN key, and XOnline's two constants ---- */
#define XO_K1_VA 0x007DE13Cu
#define XO_K2_VA 0x007DE128u
static uint8_t *xbe_load(size_t *n)
{
    static const char *const V[] = { "CS_DATA_DIR", "RECOMPLAUNCHER_DATA", "APPDIR" };
    const char *g = port_game_dir(), *e;
    char p[1300];
    uint8_t *x = NULL;
    int i;
    if (g) { snprintf(p, sizeof p, "%s/default.xbe", g); x = SDL_LoadFile(p, n); }
    for (i = 0; !x && i < 3; i++) if ((e = getenv(V[i])) && *e) { snprintf(p, sizeof p, "%s/game_files/default.xbe", e); x = SDL_LoadFile(p, n); }
    if (!x) x = SDL_LoadFile("game_files/default.xbe", n);
    if (x && (*n < 0x200 || memcmp(x, "XBEH", 4))) { SDL_free(x); x = NULL; }
    return x;
}
static int xbe_at(const uint8_t *x, size_t n, uint32_t va, uint8_t out[16])
{
    uint32_t count = rd32(x + 0x11C), i;
    uint64_t sec = rd32(x + 0x120) - rd32(x + 0x104);
    for (i = 0; i < count && sec + (i + 1ull) * 0x38 <= n; i++) {
        const uint8_t *h = x + sec + i * 0x38;
        uint32_t v = rd32(h + 4), raw = rd32(h + 12), size = rd32(h + 16);
        if (va >= v && (uint64_t)va + 16 <= (uint64_t)v + size && (uint64_t)raw + (va - v) + 16 <= n) { memcpy(out, x + raw + (va - v), 16); return 1; }
    }
    return 0;
}

/* ---- the hard-drive key out of the EEPROM ---- */
static int open_with(const Identity *d, const uint8_t *key, uint8_t hd[16])
{
    uint8_t rk[20], sec[28], check[20];
    int ok;
    hmac(key, 16, d->eeprom, 20, rk);
    memcpy(sec, d->eeprom + 0x14, sizeof sec);
    rc4(rk, 20, sec, sizeof sec);
    hmac(key, 16, sec, sizeof sec, check);
    ok = !memcmp(check, d->eeprom, 20);
    if (ok) memcpy(hd, sec + 8, 16);
    wipe(sec, sizeof sec);
    return ok;
}
static int search(Identity *d, const uint8_t *dec, unsigned n)
{
    unsigned p;
    for (p = 0; p + 16 <= n; p++) {
        uint8_t *x, h[20], hd[16];
        size_t xn = 0;
        uint32_t c;
        if (!open_with(d, dec + p, hd)) continue;
        memcpy(d->hd, hd, 16); wipe(hd, sizeof hd);
        d->has_lan = 0;                     /* the CERT key follows it: the game's system-link key comes of that */
        if (p + 32 <= n && (x = xbe_load(&xn)) != NULL) {
            c = rd32(x + 0x118) - rd32(x + 0x104);
            if ((uint64_t)c + 0xC0 <= xn) { hmac(dec + p + 16, 16, x + c + 0xB0, 16, h); memcpy(d->lan, h, 16); wipe(h, sizeof h); d->has_lan = 1; }
            SDL_free(x);
        }
        return 1;
    }
    return 0;
}
static void try_bios(Identity *d)
{
    static uint8_t dec[0x6000];
    uint8_t blk[48], rk[20];
    const uint8_t *im;
    int i, ok;
    if (!d->has_eeprom || !d->bios || !d->has_mcpx) return;
    im = d->bios + d->bios_n - 0x40000;
    memcpy(blk, d->mcpx + 0x19C, 16); memcpy(blk + 16, im + 0x3FDF0, 16);
    for (i = 0; i < 16; i++) blk[32 + i] = (uint8_t)(d->mcpx[0x19C + i] ^ 0x5C);
    sha1(blk, sizeof blk, rk);
    memcpy(dec, im + 0x39E00, 0x3600);
    rc4(rk, 20, dec, 0x3600);               /* MCPX 1.1 */
    ok = search(d, dec, 0x3600);
    if (!ok) {                              /* MCPX 1.0 */
        memcpy(dec, im + 0x39E00, 0x6000);
        rc4(d->mcpx + 0x1A5, 16, dec, 0x6000);
        ok = search(d, dec, 0x6000);
    }
    wipe(dec, sizeof dec); wipe(blk, sizeof blk); wipe(rk, sizeof rk);
    d->no_match = !ok;
    if (ok) { d->key = ID_KEY_PROVED; d->changed = 1; }
}

/* 1 the key signed one of the accounts, 0 none of them, -1 there is nothing to check with. */
static int signed_by(const Identity *d)
{
    uint8_t k1[16], k2[16], h1[20], h2[20], dk[24], rec[0x6C], sig[20], iv[8], *x;
    uint32_t table[96];
    size_t n = 0;
    int i, r = -1;
    if (!d->key || !d->accounts || !(x = xbe_load(&n))) return -1;
    i = xbe_at(x, n, XO_K1_VA, k1) && xbe_at(x, n, XO_K2_VA, k2);
    SDL_free(x);
    if (!i) return -1;
    hmac(k1, 16, d->hd, 16, h1); hmac(k2, 16, d->hd, 16, h2);
    memcpy(dk, h1, 4); memcpy(dk + 4, h2, 20);
    memset(table, 0, sizeof table);
    xbox_XcKeyTable(1, table, dk);
    for (i = 0; i < 8 && r != 1; i++) {
        const uint8_t *e = d->sector[2] + 0x0C + 12 * i;
        if (!rd32(e)) continue;
        r = 0;
        memcpy(rec, d->sector[3 + i] + 0x0C, sizeof rec);
        memcpy(iv, e + 4, 8);
        xbox_XcBlockCryptCBC(1, 16, rec + 0x50, rec + 0x50, table, 0, iv);
        hmac(d->hd, 16, rec, 0x64, sig);
        if (!memcmp(sig, rec + 0x64, 8)) r = 1;
    }
    wipe(dk, sizeof dk); wipe(h1, sizeof h1); wipe(h2, sizeof h2); wipe(rec, sizeof rec); wipe(table, sizeof table);
    wipe(k1, sizeof k1); wipe(k2, sizeof k2);
    return r;
}

/* ---- the files ---- */
static int read_at(SDL_IOStream *f, uint64_t off, void *b, size_t n) { return SDL_SeekIO(f, (Sint64)off, SDL_IO_SEEK_SET) >= 0 && SDL_ReadIO(f, b, n) == n; }
static int drive_sector(SDL_IOStream *f, uint64_t lba, uint8_t out[512])
{
    uint8_t h[48], e[8];
    uint64_t off = lba * 512, at, l1i;
    uint32_t cb, l2b;
    if (!read_at(f, 0, h, sizeof h)) return 0;
    if (memcmp(h, "QFI\xfb", 4)) return read_at(f, off, out, 512);
    cb = be32(h + 20); l2b = cb - 3;
    if (be32(h + 32) || cb < 9 || cb > 21) return 0;            /* encrypted, or odd */
    l1i = off >> (cb + l2b);
    if (l1i >= be32(h + 36) || !read_at(f, be64(h + 40) + l1i * 8, e, 8)) return 0;
    memset(out, 0, 512);
    if (!(at = be64(e) & 0x00FFFFFFFFFFFE00ull)) return 1;
    if (!read_at(f, at + ((off >> cb) & ((1ull << l2b) - 1)) * 8, e, 8) || (be64(e) & 1ull << 62)) return 0;
    if (!(at = be64(e) & 0x00FFFFFFFFFFFE00ull)) return 1;
    return read_at(f, at + (off & ((1ull << cb) - 1)), out, 512);
}
/* 1 there are accounts, 0 the area is empty, -1 it is no Xbox's. */
static int accounts_in(uint8_t s[SECTORS][512], char *tags, size_t n)
{
    static const uint8_t zero[512];
    int i, k, valid = 0;
    tags[0] = 0;
    for (i = 0; i < SECTORS; i++) {
        char t[17];
        if (!memcmp(s[i], zero, 512)) continue;
        if (!sector_ok(s[i])) return -1;
        valid = 1;
        if (i < 3 || !memcmp(s[i] + 24, "SN.", 3)) continue;
        memcpy(t, s[i] + 24, 16); t[16] = 0;
        for (k = 0; t[k]; k++) if (t[k] < 32 || t[k] > 126) t[k] = 0;
        if (t[0]) snprintf(tags + strlen(tags), n - strlen(tags), "%s%s", tags[0] ? ", " : "", t);
    }
    return valid;
}
static int hex_digits(const char *s, uint8_t out[16])           /* the first 32 of them */
{
    int n = 0, v;
    for (; *s && *s != '\n' && n < 32; s++) {
        if (*s >= '0' && *s <= '9') v = *s - '0'; else if (*s >= 'a' && *s <= 'f') v = *s - 'a' + 10; else if (*s >= 'A' && *s <= 'F') v = *s - 'A' + 10; else continue;
        if (n & 1) out[n / 2] |= (uint8_t)v; else out[n / 2] = (uint8_t)(v << 4);
        n++;
    }
    return n == 32;
}
static void serial(Identity *d)
{
    int i;
    for (i = 0; i < 4; i++) d->serial[i] = d->eeprom[0x3C + i] > 32 && d->eeprom[0x3C + i] < 127 ? (char)d->eeprom[0x3C + i] : '?';
    d->serial[4] = 0;
}
static int eeprom_ok(const uint8_t *e) { return ee_sum(e + 0x34, 0x2C) == rd32(e + 0x30) && ee_sum(e + 0x64, 0x5C) == rd32(e + 0x60); }

static int is_drive(SDL_IOStream *f)                            /* one that has a BIOS's size */
{
    uint8_t h[4];
    return (read_at(f, 0, h, 4) && !memcmp(h, "QFI\xfb", 4)) || (read_at(f, 9 * 512, h, 4) && rd32(h) == 0x79132568u);
}
int id_add(Identity *d, SDL_IOStream *f, char *why, size_t n)
{
    Sint64 size = SDL_GetIOSize(f);
    uint8_t head[4] = { 0 };
    int r, i;
    if (size == 256) {
        uint8_t e[256];
        if (!read_at(f, 0, e, 256)) goto unreadable;
        if (!eeprom_ok(e)) { snprintf(why, n, "That EEPROM's checksums are wrong: it is damaged, or not an Xbox's."); return 0; }
        if (d->has_eeprom && memcmp(e, d->eeprom, 256)) {       /* another console: its key and accounts are others too */
            wipe(d->hd, 16); wipe(d->lan, 16); wipe(d->sector, sizeof d->sector);
            d->key = d->has_lan = d->accounts = 0; d->tags[0] = 0;
        }
        memcpy(d->eeprom, e, 256); wipe(e, 256);
        d->has_eeprom = d->changed = 1; serial(d); try_bios(d);
        snprintf(why, n, "Console: serial number ending %s.", d->serial);
        return 1;
    }
    if (size == 512) {
        if (!read_at(f, 0, d->mcpx, 512)) goto unreadable;
        d->has_mcpx = 1; try_bios(d);
        goto proof;
    }
    if ((size == 0x40000 || size == 0x80000 || size == 0x100000) && !is_drive(f)) {
        uint8_t *b = malloc((size_t)size);
        if (!b || !read_at(f, 0, b, (size_t)size)) { free(b); goto unreadable; }
        if (d->bios) { wipe(d->bios, d->bios_n); free(d->bios); }
        d->bios = b; d->bios_n = (size_t)size; try_bios(d);
        goto proof;
    }
    if (size > 0 && size < 0x10000 && size != 16 * 512) {
        char *t = calloc(1, (size_t)size + 1), *p, *q;
        uint8_t k[16] = { 0 };
        if (!t || !read_at(f, 0, t, (size_t)size)) { free(t); goto unreadable; }
        for (i = 0; i < size; i++) if (!t[i]) t[i] = ' ';
        r = (p = strstr(t, "XboxHDKey")) ? hex_digits(p + 9, k) : 0;
        if (!r && size < 80) {                                  /* the key alone */
            for (q = t; *q && (isxdigit((unsigned char)*q) || strchr(" :-\r\n\t", *q)); q++) ;
            r = !*q && hex_digits(t, k);
        }
        wipe(t, (size_t)size); free(t);
        if (r) {
            if (d->key == ID_KEY_PROVED) r = !memcmp(k, d->hd, 16); else { memcpy(d->hd, k, 16); d->key = ID_KEY_GIVEN; d->changed = 1; }
            wipe(k, 16);
            if (!r) { snprintf(why, n, "That hard-drive key is another console's."); return 0; }
            if (d->key == ID_KEY_GIVEN && signed_by(d) == 1) d->key = ID_KEY_PROVED;
            snprintf(why, n, "Hard-drive key.");
            return 1;
        }
    }
    if (size == 16 * 512 || size >= 20 * 512) {                 /* drive_config.bin (sectors 8-23), or a drive */
        uint8_t s[SECTORS][512];
        char tags[200];
        for (i = 0; i < SECTORS; i++) if (!(size == 16 * 512 ? read_at(f, (1 + i) * 512, s[i], 512) : drive_sector(f, 9 + (uint64_t)i, s[i]))) goto unknown;
        r = accounts_in(s, tags, sizeof tags);
        if (r < 0) goto unknown;
        if (!r) { snprintf(why, n, "There are no Xbox Live accounts on that drive."); return 0; }
        memcpy(d->sector, s, sizeof s); wipe(s, sizeof s);
        snprintf(d->tags, sizeof d->tags, "%s", tags);
        d->accounts = ID_ACC_NEW; d->changed = 1;
        if (d->key == ID_KEY_GIVEN && signed_by(d) == 1) d->key = ID_KEY_PROVED;
        snprintf(why, n, tags[0] ? "Accounts: %s." : "The console's machine account; no players on it.", tags);
        return 1;
    }
unknown:
    if (size > 4 && read_at(f, 0, head, 4) && !memcmp(head, "QFI\xfb", 4)) snprintf(why, n, "That drive image could not be read (encrypted, compressed or never used).");
    else snprintf(why, n, "That file is none of them: eeprom.bin, hddinfo.txt, a BIOS, an MCPX boot ROM or a drive.");
    return 0;
unreadable:
    snprintf(why, n, "That file could not be read.");
    return 0;
proof:
    if (d->key == ID_KEY_PROVED && d->has_mcpx && d->bios && !d->no_match) snprintf(why, n, "Hard-drive key worked out with the console's BIOS.");
    else if (d->no_match && d->has_mcpx && d->bios) snprintf(why, n, "That BIOS and boot ROM do not open this EEPROM. An Xbox 1.0 needs MCPX 1.0, later ones MCPX 1.1.");
    else snprintf(why, n, !d->has_mcpx ? "BIOS. The MCPX boot ROM (512 bytes) is needed too." : !d->bios ? "MCPX boot ROM. The console's BIOS is needed too." : "BIOS and boot ROM. The console's EEPROM is needed too.");
    return 1;
}

/* Several at once: the EEPROM first, for the others are checked against it. */
int id_add_files(Identity *d, char *const *paths, int count, char *why, size_t n)
{
    int pass, i, took = 0;
    char w[300], good[300] = "", bad[300] = "";
    for (pass = 0; pass < 2; pass++)
        for (i = 0; i < count; i++) {
            SDL_IOStream *f = SDL_IOFromFile(paths[i], "rb");
            if (f && (SDL_GetIOSize(f) == 256) == (pass == 0)) {
                if (id_add(d, f, w, sizeof w)) { took++; snprintf(good, sizeof good, "%s", w); } else snprintf(bad, sizeof bad, "%s", w);
            } else if (!f && pass) snprintf(bad, sizeof bad, "A file could not be opened.");
            if (f) SDL_CloseIO(f);
        }
    snprintf(why, n, "%s", bad[0] ? bad : good);
    wipe(w, sizeof w);
    return took;
}

/* ---- in this copy ---- */
static int settings_ini(char *p, unsigned n) { return cs_settings_path("settings.ini", p, n, 1); }
void id_load(Identity *d)
{
    char p[MAX_PATH], t[128];
    FILE *f;
    uint8_t cfg[16 * 512];
    id_clear(d);
    if (cs_settings_path("eeprom.bin", p, sizeof p, 0) && (f = fopen(p, "rb"))) {
        d->has_eeprom = fread(d->eeprom, 1, 256, f) == 256 && eeprom_ok(d->eeprom);
        fclose(f);
        if (d->has_eeprom) serial(d);
    }
    if (settings_ini(p, sizeof p)) {
        GetPrivateProfileStringA("insignia", "hdd_key", "", t, sizeof t, p);
        if (t[0] && hex_digits(t, d->hd)) d->key = ID_KEY_GIVEN;
        wipe(t, sizeof t);
    }
    if (cs_settings_path("drive_config.bin", p, sizeof p, 0) && (f = fopen(p, "rb"))) {
        if (fread(cfg, 1, sizeof cfg, f) == sizeof cfg) {
            memcpy(d->sector, cfg + 512, sizeof d->sector);
            if (accounts_in(d->sector, d->tags, sizeof d->tags) == 1) d->accounts = ID_ACC_SAVED;
        }
        fclose(f); wipe(cfg, sizeof cfg);
    }
    if (d->key && signed_by(d) == 1) d->key = ID_KEY_PROVED;
    d->saved = d->has_eeprom && d->key;
}

int id_ready(const Identity *d, char *why, size_t n)
{
    const char *w = NULL;
    if (!d->has_eeprom) w = "Add your console's EEPROM (eeprom.bin) first.";
    else if (!d->key) w = "Add your console's hard-drive key too: hddinfo.txt, or its BIOS and MCPX boot ROM.";
    else if (d->accounts == ID_ACC_NEW && signed_by(d) == 0) w = "The accounts on that drive were made with another console, or the hard-drive key is not this drive's.";
    if (w) snprintf(why, n, "%s", w);
    return !w;
}

static int put(const char *name, const void *b, size_t n)       /* whole or not at all, and only the player's to read */
{
    char p[MAX_PATH], t[MAX_PATH + 8];
    FILE *f;
    int ok;
    if (!cs_settings_path(name, p, sizeof p, 1)) return 0;
    snprintf(t, sizeof t, "%s.new", p);
    if (!(f = fopen(t, "wb"))) return 0;
    chmod(t, 0600);
    ok = fwrite(b, 1, n, f) == n;
    if (fclose(f)) ok = 0;
    if (ok) ok = !rename(t, p);
    if (!ok) unlink(t);
    return ok;
}
/* The accounts' sectors in the game's drive; sector 8, its network settings, stays. NULL: none. */
static int put_accounts(const uint8_t *s)
{
    char p[MAX_PATH], b[MAX_PATH + 20];
    uint8_t cfg[16 * 512] = { 0 };
    FILE *f;
    int ok;
    if (!cs_settings_path("drive_config.bin", p, sizeof p, 1)) return 0;
    if ((f = fopen(p, "rb"))) {
        if (fread(cfg, 1, sizeof cfg, f)) {}
        fclose(f);
        snprintf(b, sizeof b, "%s.before-insignia", p);
        if (!s) unlink(b); else CopyFileA(p, b, TRUE);          /* the first time only */
    } else if (!s) return 1;
    if (s) memcpy(cfg + 512, s, SECTORS * 512); else memset(cfg + 512, 0, SECTORS * 512);
    ok = put("drive_config.bin", cfg, sizeof cfg);
    wipe(cfg, sizeof cfg);
    return ok;
}
int id_save(Identity *d, char *why, size_t n)
{
    char ini[MAX_PATH], hex[33];
    int i, ok;
    if (!id_ready(d, why, n)) return 0;
    for (i = 0; i < 16; i++) snprintf(hex + 2 * i, 3, "%02X", d->hd[i]);
    ok = put("eeprom.bin", d->eeprom, 256) && settings_ini(ini, sizeof ini) && WritePrivateProfileStringA("insignia", "hdd_key", hex, ini);
    wipe(hex, sizeof hex);
    if (ok) chmod(ini, 0600);
    if (ok && d->has_lan) ok = put("lankey.bin", d->lan, 16);
    if (ok && d->accounts == ID_ACC_NEW) ok = put_accounts(d->sector[0]);
    if (!ok) { snprintf(why, n, "It could not be saved. Is the drive full?"); return 0; }
    if (d->accounts) d->accounts = ID_ACC_SAVED;
    d->saved = 1; d->changed = 0;
    return 1;
}
int id_remove(void)
{
    static const char *const F[] = { "eeprom.bin", "lankey.bin" };
    char p[MAX_PATH];
    int i, ok = 1;
    for (i = 0; i < 2; i++) if (cs_settings_path(F[i], p, sizeof p, 0) && unlink(p) && errno != ENOENT) ok = 0;
    if (settings_ini(p, sizeof p) && !access(p, F_OK) && !WritePrivateProfileStringA("insignia", "hdd_key", NULL, p)) ok = 0;
    return put_accounts(NULL) && ok;
}
void id_clear(Identity *d)
{
    if (d->bios) { wipe(d->bios, d->bios_n); free(d->bios); }
    wipe(d, sizeof *d);
}
