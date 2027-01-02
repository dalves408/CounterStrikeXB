/* live.c - F1, Xbox Live (and the settings program on Linux): the player's own console identity and Insignia account, what
 * insignia_setup.exe is on Windows. The player hands over their files; identity.c checks and saves them. Recovering an
 * account is done by the running game itself (cs_account.c), so the gamertag and the 16-digit number are typed here, on
 * keys of this page's own (no system keyboard sees them), and go nowhere but into that one request. */
#include <windows.h>
#include <SDL3/SDL.h>
#include <pthread.h>
#include "cs_account.h"
#include "cs_launch.h"
#include "cs_page.h"
#include "cs_ui.h"
#include "cs_lang.h"
#include "identity.h"

enum { MAIN, TYPE, WAIT, DONE };
enum { ADD = 1, SAVE, RECOVER, REMOVE, BACK, AGAIN, TAG, NUM, SEND, CANCEL, SHIFT, SPACE, ERASE, KEY = 100 };
typedef struct { int id; RECT r; char text[24]; } Thing;
static Identity s_id;
static int s_page, s_sel, s_nt, s_game, s_loaded, s_arm, s_shift, s_field, s_secs;
static Thing s_t[64];
static char s_note[320], s_tag[16], s_num[17];
static Uint64 s_since;
static CsUiFonts s_f;
static pthread_mutex_t s_mx = PTHREAD_MUTEX_INITIALIZER;
static char *s_pick[16];
static int s_picks, s_no_picker;

static void SDLCALL picked(void *u, const char *const *files, int filter)       /* on any thread */
{
    int i;
    (void)u; (void)filter;
    pthread_mutex_lock(&s_mx);
    if (!files) { s_no_picker = 1; fprintf(stderr, "[LIVE] no file picker: %s\n", SDL_GetError()); }
    for (i = 0; files && files[i] && s_picks < 16; i++) s_pick[s_picks++] = strdup(files[i]);
    pthread_mutex_unlock(&s_mx);
}
static void forget(void) { SecureZeroMemory(s_num, sizeof s_num); }
static void go(int page) { s_page = page; s_sel = 0; s_arm = 0; if (page != TYPE) forget(); }

static void thing(int id, int x, int y, int w, int h, const char *text)
{
    Thing *t;
    if (s_nt >= 64) return;
    t = &s_t[s_nt++]; t->id = id; snprintf(t->text, sizeof t->text, "%s", text);
    SetRect(&t->r, csui_px(&s_f, x), csui_px(&s_f, y), csui_px(&s_f, x + w), csui_px(&s_f, y + h));
}
static void words(HDC dc, HFONT f, COLORREF c, int x, int y, int w, int h, int ox, int oy, const char *t)
{
    RECT r;
    SetRect(&r, ox + csui_px(&s_f, x), oy + csui_px(&s_f, y), ox + csui_px(&s_f, x + w), oy + csui_px(&s_f, y + h));
    csui_text(dc, f, c, &r, t, DT_LEFT | DT_WORDBREAK);
}
static void line(HDC dc, int ox, int oy, int y, const char *label, const char *value, int good)
{
    RECT r;
    SetRect(&r, ox + csui_px(&s_f, 60), oy + csui_px(&s_f, y), ox + csui_px(&s_f, 900), oy + csui_px(&s_f, y + 40));
    csui_slant(dc, &r, csui_px(&s_f, 10), CSUI_NAVY, CSUI_EDGE);
    r.left += csui_px(&s_f, 20); r.right -= csui_px(&s_f, 14);
    csui_text(dc, s_f.body, CSUI_TEXT, &r, label, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    r.left += csui_px(&s_f, 200);
    csui_text(dc, s_f.value, good ? CSUI_WHITE : CSUI_DIM, &r, value, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
}
static void keys(void)
{
    static const char *const ROW[] = { "1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM" };
    int i, k;
    for (i = 0; i < (s_field == NUM ? 1 : 4); i++)
        for (k = 0; ROW[i][k]; k++) {
            char t[2] = { s_shift || i == 0 ? ROW[i][k] : (char)(ROW[i][k] + 32), 0 };
            thing(KEY + t[0], 100 + (i == 2 ? 30 : i == 3 ? 60 : 0) + k * 76, 312 + i * 48, 68, 42, t);
        }
    if (s_field == TAG) { thing(SHIFT, 692, 456, 90, 42, s_shift ? "abc" : "ABC"); thing(SPACE, 100, 504, 144, 42, "Space"); }
    thing(ERASE, 692, s_field == NUM ? 360 : 504, 160, 42, "Erase");
}
static void masked(char *t) { int i, n = (int)strlen(s_num); for (i = 0; i < n; i++) { if (i && i % 4 == 0) *t++ = '-'; *t++ = '*'; } *t = 0; }

static void draw(CsPage *p, HDC dc, int w, int h)
{
    RECT all, band;
    char t[400];
    int ox, oy, i;
    (void)p;
    SetRect(&all, 0, 0, w, h);
    csui_fonts_free(&s_f);
    csui_fonts_make(&s_f, csui_fit(w, h, &ox, &oy));
    csui_background(dc, &all);
    csui_dial(dc, &s_f, &all, 0); csui_dial(dc, &s_f, &all, 1);
    SetRect(&band, 0, oy + csui_px(&s_f, 12), all.right, oy + csui_px(&s_f, 80));
    csui_title(dc, &s_f, &band, s_page == MAIN ? "Xbox Live" : "Recover your account");
    s_nt = 0;
#define W(f, c, y, h, text) words(dc, s_f.f, c, 60, y, 840, h, ox, oy, text)
    if (s_page == MAIN) {
        W(body, CSUI_TEXT, 98, 100, "Insignia, the Xbox Live of today, knows you by your own Xbox. Choose the files you saved from it, together or one by one: "
                                    "eeprom.bin, and hddinfo.txt or the console's BIOS and MCPX boot ROM. A copy of its drive brings the accounts on it too.");
        if (s_id.has_eeprom) snprintf(t, sizeof t, T("Serial number ending %s"), s_id.serial); else strcpy(t, "Not here yet");
        line(dc, ox, oy, 204, "Console", t, s_id.has_eeprom);
        line(dc, ox, oy, 252, "Hard-drive key", s_id.no_match && !s_id.key ? "That BIOS and boot ROM do not open this EEPROM" : s_id.key == ID_KEY_PROVED ? "Here, and checked" : s_id.key ? "Here (a BIOS or a drive would check it)"
             : s_id.bios || s_id.has_mcpx ? (s_id.has_mcpx ? s_id.bios ? "Waiting for the EEPROM" : "The boot ROM is here; the BIOS is missing" : "The BIOS is here; the boot ROM is missing") : "Not here yet", s_id.key);
        line(dc, ox, oy, 300, "Accounts", s_id.tags[0] ? s_id.tags : "None yet", s_id.tags[0]);
        thing(ADD, 60, 360, 240, 42, "Choose files...");
        if (s_id.changed) thing(SAVE, 320, 360, 280, 42, s_game ? "Save and restart" : "Save");
        else if (s_id.saved) thing(RECOVER, 320, 360, 280, 42, "Recover an account...");
        if (s_id.saved) thing(REMOVE, 620, 360, 280, 42, s_arm ? "Press again to remove" : "Remove from here");
        W(fine, CSUI_DIM, 492, 60, "The files stay on this device and are never sent to anyone but Insignia, as an Xbox does. Never use one console's identity in two places at the same time.");
        thing(BACK, 390, 572, 180, 42, "Back");
    } else if (s_page == TYPE) {
        W(body, CSUI_TEXT, 98, 80, "Sign in to your Web Dashboard at insignia.live and press Reveal to see your account's 16-digit number. Do not share it: it lets anyone recover your account.");
        thing(TAG, 60, 190, 400, 42, ""); thing(NUM, 500, 190, 400, 42, "");
        words(dc, s_f.fine, CSUI_DIM, 60, 168, 400, 20, ox, oy, "Gamertag"); words(dc, s_f.fine, CSUI_DIM, 500, 168, 400, 20, ox, oy, "16-digit number");
        keys();
        thing(SEND, 490, 572, 180, 42, "Recover"); thing(CANCEL, 290, 572, 180, 42, "Cancel");
    } else {
        if (s_page == WAIT) { snprintf(t, sizeof t, T("Signing your console in to Insignia and fetching the account. This takes up to two minutes. (%d)"), s_secs); W(head, CSUI_WHITE, 200, 120, t); }
        else thing(AGAIN, 360, 360, 240, 42, "Restart the game");
    }
    if (s_note[0]) W(value, CSUI_TEXT, s_page == MAIN ? 418 : 244, 66, s_note);
    if (s_sel >= s_nt) s_sel = s_nt ? s_nt - 1 : 0;
    for (i = 0; i < s_nt; i++) {
        Thing *k = &s_t[i];
        OffsetRect(&k->r, ox, oy);
        if (k->id == TAG || k->id == NUM) {
            RECT r = k->r;
            int on = s_field == k->id;
            if (k->id == TAG) snprintf(t, sizeof t, "%s", s_tag); else masked(t);
            if (on) strcat(t, "_");
            csui_slant(dc, &r, 0, i == s_sel || on ? CSUI_NAVY_LIT : CSUI_NAVY, on ? CSUI_GOLD : CSUI_EDGE);
            r.left += csui_px(&s_f, 12);
            csui_text(dc, s_f.body, CSUI_WHITE, &r, t, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        } else csui_button(dc, &s_f, &k->r, k->text, i == s_sel);
    }
}

static void type(char c)
{
    size_t n = strlen(s_field == NUM ? s_num : s_tag);
    s_note[0] = 0;
    if (s_field == NUM) { if (c >= '0' && c <= '9' && n < 16) { s_num[n] = c; s_num[n + 1] = 0; } }
    else if (n < 15 && (n || c != ' ')) { s_tag[n] = c; s_tag[n + 1] = 0; s_shift = 0; }
}
static void erase(void) { char *t = s_field == NUM ? s_num : s_tag; size_t n = strlen(t); if (n) t[n - 1] = 0; }

static void again(void)
{
    /* what the start-up took from the old files must not be handed on */
    unsetenv("RECOMP_XBOX_EEPROM"); unsetenv("RECOMP_XBOX_HDKEY"); unsetenv("RECOMP_XBOX_LAN_KEY"); unsetenv("RECOMP_XBOX_MAC");
    if (!cs_launch_menus()) snprintf(s_note, sizeof s_note, "Close the game and start it again.");
}
static void press(CsPage *p, int id)
{
    int arm = s_arm;
    s_arm = 0;
    switch (id) {
    case ADD: s_note[0] = 0; SDL_ShowOpenFileDialog(picked, NULL, NULL, NULL, 0, NULL, true); break;
    case SAVE:
        if (!id_save(&s_id, s_note, sizeof s_note)) break;
        if (s_game) again();
        else snprintf(s_note, sizeof s_note, s_id.tags[0] ? "Saved. Start the game, choose Xbox Live and sign in." : "Saved. Now the account: start the game, press F1, Xbox Live, Recover an account.");
        break;
    case REMOVE:
        if (!arm) { s_arm = 1; snprintf(s_note, sizeof s_note, "%s", s_game ? "This removes the console's identity and the accounts from this device, and restarts the game. Your own files stay." : "This removes the console's identity and the accounts from this device. Your own files stay."); break; }
        if (!id_remove()) { snprintf(s_note, sizeof s_note, "It could not be removed."); break; }
        id_load(&s_id);
        if (s_game) again(); else snprintf(s_note, sizeof s_note, "Removed.");
        break;
    case RECOVER:
        if (!s_game) snprintf(s_note, sizeof s_note, "The game itself fetches the account: start it, press F1, and choose Xbox Live there.");
        else if (!getenv("RECOMP_XBOX_EEPROM")) snprintf(s_note, sizeof s_note, "Restart the game first.");
        else if (cs_launch_match()) snprintf(s_note, sizeof s_note, "Leave the match first, then open this from the game's menu.");
        else { s_note[0] = 0; go(TYPE); s_field = TAG; s_shift = 1; }
        break;
    case TAG: case NUM: s_field = id; s_note[0] = 0; break;
    case SHIFT: s_shift = !s_shift; break;
    case SPACE: type(' '); break;
    case ERASE: erase(); break;
    case CANCEL: s_note[0] = 0; go(MAIN); break;
    case SEND: {
        size_t n = strlen(s_tag);
        while (n && s_tag[n - 1] == ' ') s_tag[--n] = 0;
        if (!n || strlen(s_num) != 16) { snprintf(s_note, sizeof s_note, "Enter your gamertag and all 16 digits of the number."); break; }
        if (!cs_account_begin(s_tag, s_num)) { snprintf(s_note, sizeof s_note, "Restart the game to try again."); break; }
        s_note[0] = 0; go(WAIT); s_since = SDL_GetTicks(); s_secs = 0;
        break; }
    case AGAIN: again(); break;
    case BACK: s_note[0] = 0; forget(); id_clear(&s_id); s_loaded = 0; p->sub = NULL; break;
    default: if (id > KEY) type((char)(id - KEY));
    }
}

static const char *result(int r)
{
    switch (r) {
    case CS_ACCT_OK: return "Your account is on this device now. Restart the game, choose Xbox Live, and pick your gamertag.";
    case CS_ACCT_ERR_LOGON: return "This console could not sign in to Insignia. Is it registered there, and is this device online?";
    case CS_ACCT_ERR_NETWORK: return "Insignia did not answer. Check your internet connection and try again.";
    case CS_ACCT_ERR_REFUSED: return "Insignia did not accept that gamertag and number. The number changes when you reveal a new one.";
    case CS_ACCT_ERR_SAVE: return "The account could not be saved to the game's drive.";
    case CS_ACCT_ERR_FULL: return "All eight account places on this console are taken.";
    default: return "The recovery did not finish.";
    }
}
static int tick(CsPage *p)
{
    char *f[16];
    int n, i, none, r;
    (void)p;
    pthread_mutex_lock(&s_mx);
    n = s_picks; memcpy(f, s_pick, sizeof f); s_picks = 0; none = s_no_picker; s_no_picker = 0;
    pthread_mutex_unlock(&s_mx);
    if (n) { id_add_files(&s_id, f, n, s_note, sizeof s_note); for (i = 0; i < n; i++) free(f[i]); return 1; }
    if (none) { snprintf(s_note, sizeof s_note, "This system has no file picker (zenity or a desktop portal). From a terminal: --insignia <files>."); return 1; }
    if (s_page != WAIT) return 0;
    if ((r = cs_account_result()) >= 0) { snprintf(s_note, sizeof s_note, "%s", result(r)); go(DONE); return 1; }
    i = (int)((SDL_GetTicks() - s_since) / 1000);
    if (i > 150) { snprintf(s_note, sizeof s_note, "%s", result(-1)); go(DONE); return 1; }       /* the game never got to it */
    if (i == s_secs) return 0;
    s_secs = i;
    return 1;
}

static int over(int x, int y) { POINT q = { x, y }; int i; for (i = 0; i < s_nt; i++) if (PtInRect(&s_t[i].r, q)) return i; return -1; }
static int point(CsPage *p, int x, int y) { int i = over(x, y); (void)p; if (i < 0 || i == s_sel) return 0; s_sel = i; return 1; }
static int click(CsPage *p, int x, int y, int right) { int i = over(x, y); if (i < 0 || right) return 1; s_sel = i; press(p, s_t[i].id); return 1; }
/* The nearest one that way: the page has rows of different lengths. */
static void move(int dx, int dy)
{
    int i, best = -1, bd = 1 << 30;
    const RECT *a = &s_t[s_sel].r;
    int ax = (a->left + a->right) / 2, ay = (a->top + a->bottom) / 2;
    for (i = 0; i < s_nt; i++) {
        int x = (s_t[i].r.left + s_t[i].r.right) / 2 - ax, y = (s_t[i].r.top + s_t[i].r.bottom) / 2 - ay, along = dx ? x * dx : y * dy, off = abs(dx ? y : x);
        if (i == s_sel || along <= 4 || (dx && off > (a->bottom - a->top) / 2)) continue;
        if (along * (dy ? 3 : 1) + off < bd) { bd = along * (dy ? 3 : 1) + off; best = i; }
    }
    if (best >= 0) s_sel = best;
}
static int key(CsPage *p, int vk, int repeat)
{
    int real = s_page == TYPE && s_nt;
    if (vk == VK_ESCAPE) { if (repeat || s_page == WAIT) return 0; press(p, s_page == TYPE ? CANCEL : s_page == DONE ? AGAIN : BACK); return 1; }
    if (!s_nt) return 0;
    switch (vk) {
    case VK_LEFT: move(-1, 0); return 1;
    case VK_RIGHT: move(1, 0); return 1;
    case VK_UP: move(0, -1); return 1;
    case VK_DOWN: move(0, 1); return 1;
    case VK_TAB: if (real) s_field = s_field == TAG ? NUM : TAG; else s_sel = (s_sel + 1) % s_nt; return 1;
    case VK_RETURN: if (!repeat) press(p, s_t[s_sel].id); return 1;
    case VK_BACK: case VK_DELETE: if (real) erase(); return 1;
    case VK_SPACE: if (real) type(' '); else if (!repeat) press(p, s_t[s_sel].id); return 1;
    }
    if (real && vk >= '0' && vk <= '9') type((char)vk);
    else if (real && vk >= 0x60 && vk <= 0x69) type((char)(vk - 0x30));
    else if (real && vk >= 'A' && vk <= 'Z') type((char)(vk + (SDL_GetModState() & (SDL_KMOD_SHIFT | SDL_KMOD_CAPS) ? 0 : 32)));
    else return 0;
    return 1;
}

void port_live_open(CsPage *p, int in_game)
{
    static const CsPageSub SUB = { draw, key, point, click, tick };
    s_game = in_game;
    s_note[0] = 0; go(MAIN);
    if (!s_loaded) { id_load(&s_id); s_loaded = 1; }
    p->sub = &SUB;
}

/* --insignia <files...>: the same without a window. */
int port_live_headless(char *const *files, int n)
{
    char why[320] = "";
    int r = 0;
    if (!n) { puts("--insignia <files>: your own Xbox's eeprom.bin with its hddinfo.txt, or with its BIOS and MCPX boot ROM; a copy of its drive brings the accounts on it."); return 2; }
    id_load(&s_id);
    if (!id_add_files(&s_id, files, n, why, sizeof why)) r = 2;
    if (why[0]) puts(why);
    if (!r && !id_save(&s_id, why, sizeof why)) { puts(why); r = 3; }
    if (!r) printf("Saved. Console ...%s, hard-drive key %s, accounts: %s\n", s_id.serial, s_id.key == ID_KEY_PROVED ? "checked" : "not checked", s_id.tags[0] ? s_id.tags : "none");
    id_clear(&s_id);
    return r;
}
