/* cs_page.c -- see cs_page.h. */
#include <stdio.h>
#include <string.h>
#include "cs_page.h"
#include "cs_ui.h"
#include "cs_lang.h"
#include "cs_borders.h"

#define KEYS(p) ((p)->tab == CS_TAB_KEYS_PAGE)
#define KEYS_SPLIT 14                               /* the keys page: the right column's first action */

void cs_page_say(CsPage *p, const char *text) { snprintf(p->status, sizeof p->status, "%s", text); }

static int tab_here(const CsPage *p, int tab)
{
    int i;
    if (tab == CS_TAB_KEYS_PAGE) return 1;
    for (i = 0; i < cs_option_count; i++) if (cs_options[i].tab == tab && cs_option_here(&cs_options[i], p->touch)) return 1;
    return 0;
}
static int tabs(void) { int i, n = 0; for (i = 0; i < cs_option_count; i++) if (cs_options[i].tab >= n) n = cs_options[i].tab + 1; return n; }

static void collect(CsPage *p)                      /* the rows of this tab */
{
    int i;
    p->rows = 0;
    if (KEYS(p)) { p->rows = cs_key_action_count + 1; return; }     /* and the reset button */
    for (i = 0; i < cs_option_count && p->rows < CS_PAGE_ROWS; i++)
        if (cs_options[i].tab == p->tab && cs_option_here(&cs_options[i], p->touch)) p->row[p->rows++] = &cs_options[i];
}

void cs_page_open(CsPage *p)
{
    p->tab = p->sel = p->col = p->listen = 0;
    p->sub = NULL;
    p->status[0] = 0;
    collect(p);
}

/* ---- drawing: a 960x640 page ---- */
static int count(CsPage *p, const CsOption *o) { return p->count ? p->count(p, o) : o->n; }
static int get(CsPage *p, const CsOption *o) { return p->get ? p->get(p, o) : cs_option_index(o, cs_option_value(p->set, o)); }

static void draw_preview(CsPage *p, HDC dc, const CsUiFonts *f, int x, int y, int below);
static void draw_options(CsPage *p, HDC dc, const CsUiFonts *f, int x, int y)
{
    int top[2], i;
    top[0] = top[1] = y + csui_px(f, 92);
    for (i = 0; i < p->rows; i++) {
        const CsOption *o = p->row[i];
        int c = o->column, x0 = x + csui_px(f, c ? 500 : 40), x1 = x + csui_px(f, c ? 920 : 470);
        RECT r;
        if (o->heading) {
            if (top[c] > y + csui_px(f, 92)) top[c] += csui_px(f, 6);
            SetRect(&r, x0, top[c], x1, top[c] + csui_px(f, 30));
            csui_section(dc, f, &r, o->heading);
            top[c] += csui_px(f, 38);
        }
        SetRect(&r, x0, top[c], x1, top[c] + csui_px(f, 34));
        p->row_r[i] = r;
        if (o->n) {
            int v = get(p, o);
            const char *t = p->text ? p->text(p, o, v) : NULL;
            csui_option(dc, f, &r, o->label, t ? t : o->choice[v].text, i == p->sel, &p->prev_r[i], &p->next_r[i]);
        } else csui_button(dc, f, &r, o->label, i == p->sel);
        top[c] += csui_px(f, 38);
    }
    if (p->sel >= 0 && p->sel < p->rows && (cs_option_is(p->row[p->sel], "border") || cs_option_is(p->row[p->sel], "widescreen") || cs_option_is(p->row[p->sel], "stretch")))
        draw_preview(p, dc, f, x, y, top[1]);
}

/* While the picture's shape or the border is being chosen: what the screen will look like (the page covers the game). */
static void draw_preview(CsPage *p, HDC dc, const CsUiFonts *f, int x, int y, int below)
{
    CsSettings s = *p->set;
    BITMAPINFO bi;
    RECT r;
    const uint32_t *px;
    float game = cs_settings_wide_aspect(&s, NULL), scr;
    int w, h, gw, gh, room = y + csui_px(f, 500) - below, side = x + csui_px(f, 40) - csui_px(f, 24), movies = 0;
    s.widescreen = 1;
    scr = cs_settings_wide_aspect(&s, NULL);
    if (scr <= 0.0f) scr = 4.0f / 3.0f;
    if (game <= 0.0f) game = 4.0f / 3.0f;
    h = room < csui_px(f, 130) ? csui_px(f, 130) : room > csui_px(f, 206) ? csui_px(f, 206) : room;
    if (game > scr * 0.99f && game < scr * 1.01f && scr > 1.4f && cs_option_is(p->row[p->sel], "border")) { game = 4.0f / 3.0f; movies = 1; }   /* the game fills the screen: the intro movies have it */
    if (room >= csui_px(f, 130)) side = 0; else if (side < csui_px(f, 150)) return;      /* a page with more rows: beside it, where the screen is wide */
    w = (int)(h * scr + 0.5f);
    if (side && w > side) { w = side; h = (int)(w / scr + 0.5f); }
    if (w > csui_px(f, 400)) { w = csui_px(f, 400); h = (int)(w / scr + 0.5f); }
    gw = w; gh = h;
    if (p->set->stretch) ; else if (game < scr) gw = (int)(h * game + 0.5f); else gh = (int)(w / game + 0.5f);
    if (gw > w - 3) gw = w; if (gh > h - 3) gh = h;          /* the same shape */
    if (!(px = cs_border_preview(p->set->border, w, h, gw, gh))) return;
    if (side) SetRect(&r, x + csui_px(f, 932) + (side - w) / 2, y + csui_px(f, 300) - h / 2, 0, 0);
    else SetRect(&r, x + csui_px(f, 710) - w / 2, y + csui_px(f, 504) - h, 0, 0);
    r.right = r.left + w; r.bottom = r.top + h;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    {   RECT e = r; InflateRect(&e, csui_px(f, 2), csui_px(f, 2)); csui_slant(dc, &e, 0, CSUI_EDGE, CSUI_EDGE); }
    StretchDIBits(dc, r.left, r.top, w, h, 0, 0, w, h, px, &bi, DIB_RGB_COLORS, SRCCOPY);
    csui_text(dc, f->body, RGB(255, 255, 255), &r, p->set->stretch ? "stretched" : movies ? "4:3 movies" : cs_settings_aspect_name(game), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

static void draw_keys(CsPage *p, HDC dc, const CsUiFonts *f, int x, int y)
{
    RECT sec, row, slot;
    int col, i, s, rh = csui_px(f, 25), gap = csui_px(f, 30);
    int area_l = x + csui_px(f, 40), area_r = x + csui_px(f, 920), cw = (area_r - area_l - gap) / 2;
    char name[48];
    for (col = 0; col < 2; col++) {
        int x0 = area_l + col * (cw + gap), x1 = x0 + cw, top = y + csui_px(f, 88);
        int first = col ? KEYS_SPLIT : 0, last = col ? cs_key_action_count : KEYS_SPLIT;
        int labw = cw * 40 / 100, sw = (cw - labw - csui_px(f, 4) * CSK_SLOTS) / CSK_SLOTS;
        for (i = first; i < last; i++) {
            const CsKeyAction *a = &cs_key_actions[i];
            int sel = p->sel == i;
            if (a->section) {
                SetRect(&sec, x0, top + csui_px(f, 2), x1, top + rh + csui_px(f, 2));
                csui_section(dc, f, &sec, a->section);
                top += rh + csui_px(f, 6);
            }
            SetRect(&row, x0, top, x1, top + rh - csui_px(f, 3));
            csui_slant(dc, &row, csui_px(f, 8), sel ? CSUI_NAVY_LIT : CSUI_NAVY, sel ? CSUI_GOLD : CSUI_ROW);
            {
                RECT lr = row;
                lr.left += csui_px(f, 14); lr.right = x0 + labw;
                csui_text(dc, f->fine, sel ? CSUI_WHITE : CSUI_TEXT, &lr, a->label, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            }
            for (s = 0; s < CSK_SLOTS; s++) {
                int sx = x0 + labw + s * (sw + csui_px(f, 4));
                SetRect(&slot, sx, row.top + csui_px(f, 2), sx + sw, row.bottom - csui_px(f, 2));
                cs_keys_name(p->keys->vk[a->control][s], name, sizeof name);
                p->slot_r[i][s] = slot;
                csui_keyslot(dc, f, &slot, name, sel && p->col == s, sel && p->col == s && p->listen);
            }
            top += rh;
        }
        if (col) {
            top += csui_px(f, 12);
            SetRect(&p->reset_r, x0 + cw / 4, top, x1, top + csui_px(f, 32));
            csui_button(dc, f, &p->reset_r, "Reset the keys", p->sel == cs_key_action_count);
        }
    }
}

void cs_page_draw(CsPage *p, HDC dc, int w, int h)
{
    CsUiFonts f;
    RECT all, band, note;
    int x, y, i, n = tabs(), tx;
    const char *hint;
    float squeeze;
    char line[700];
    cs_lang_set(p->set->language);
    if (p->sub) { p->sub->draw(p, dc, w, h); return; }

    csui_fonts_make(&f, csui_fit(w, h, &x, &y));
    collect(p);
    memset(p->row_r, 0, sizeof p->row_r); memset(p->prev_r, 0, sizeof p->prev_r); memset(p->next_r, 0, sizeof p->next_r);
    memset(p->tab_r, 0, sizeof p->tab_r); memset(p->slot_r, 0, sizeof p->slot_r); memset(&p->reset_r, 0, sizeof p->reset_r);
    SetRect(&all, 0, 0, w, h);
    csui_background(dc, &all);
    SetRect(&band, 0, y + csui_px(&f, 10), w, y + csui_px(&f, 76));
    tx = csui_title(dc, &f, &band, "Settings") + csui_px(&f, 24);
    {   /* the tabs as wide as their names, or narrower where a language's would not fit */
        int want = 0, room = x + csui_px(&f, 940) - tx, each = csui_px(&f, 31);
        for (i = 0; i < n && i < CS_PAGE_TABS; i++) if (tab_here(p, i)) { want += csui_text_w(dc, f.head, cs_tab_name[i]); room -= each; }
        squeeze = want > room && want ? (float)room / (float)want : 1.0f;
    }
    for (i = 0; i < n && i < CS_PAGE_TABS; i++) {
        int tw;
        if (!tab_here(p, i)) continue;
        tw = (int)((float)csui_text_w(dc, f.head, cs_tab_name[i]) * squeeze) + csui_px(&f, 26);
        SetRect(&p->tab_r[i], tx, band.top + csui_px(&f, 14), tx + tw, band.bottom - csui_px(&f, 18));
        csui_tab(dc, &f, &p->tab_r[i], cs_tab_name[i], i == p->tab, p->sel < 0);
        tx += tw + csui_px(&f, 5);
    }
    if (KEYS(p)) draw_keys(p, dc, &f, x, y); else draw_options(p, dc, &f, x, y);

    if (p->listen) hint = "Press the new key, mouse button or wheel for it (the mouse counts while Mouse aim is on). Esc cancels.";
    else if (p->status[0]) hint = p->status;
    else if (KEYS(p)) hint = "Choose a key and press Enter (or click it), then the new key or mouse button; Delete or a right click clears it. "
                             "A key does one thing: giving it to another action moves it there.";
    else if (p->sel >= 0 && p->sel < p->rows) {
        const CsOption *o = p->row[p->sel];
        snprintf(line, sizeof line, "%s%s", T(o->help), o->flags & CS_OPT_NEXT ? T(" Applies the next time the game starts.") : "");
        hint = line;
    } else hint = p->touch ? "Tap a line's arrows to change it. Changes are saved as you go." : "Arrows, a controller or the mouse choose and change; Tab turns the page.";
    SetRect(&note, x + csui_px(&f, 110), y + csui_px(&f, 514), x + csui_px(&f, 850), y + csui_px(&f, 566));
    csui_note(dc, &f, &note, hint, p->listen ? CSUI_GOLD : CSUI_CREAM);
    {
        int g = csui_px(&f, 12), bw = csui_px(&f, p->buttons > 2 ? 188 : 260), bx = x + csui_px(&f, 480) - (p->buttons * bw + (p->buttons - 1) * g) / 2;
        for (i = 0; i < p->buttons; i++, bx += bw + g) {
            SetRect(&p->button_r[i], bx, y + csui_px(&f, 580), bx + bw, y + csui_px(&f, 620));
            csui_button(dc, &f, &p->button_r[i], p->button[i], p->sel == p->rows && p->col == i);
        }
    }
    csui_dial(dc, &f, &all, 0);
    csui_dial(dc, &f, &all, 1);
    csui_fonts_free(&f);
}

/* ---- keys and the mouse ---- */
static void go(CsPage *p, int tab)
{
    p->tab = tab; p->col = 0; p->status[0] = 0;
    collect(p);
    if (p->sel >= 0) p->sel = 0;
}
int cs_page_tick(CsPage *p) { return p->sub ? p->sub->tick(p) : 0; }
int cs_page_tab(CsPage *p, int dir)
{
    int n = tabs(), t = p->tab;
    if (p->sub) return 0;
    do t = (t + dir + n) % n; while (!tab_here(p, t));
    go(p, t);
    return 1;
}

static void change(CsPage *p, int row, int dir)
{
    const CsOption *o = p->row[row];
    int n;
    p->status[0] = 0;
    if (!o->n) { if (p->act) p->act(p, o); return; }
    if (cs_option_is(o, "border")) cs_borders_scan();        /* a picture added a moment ago */
    n = count(p, o);
    if (n < 1) return;
    n = (get(p, o) + dir + n) % n;
    if (!strcmp(o->section, "pad")) cs_option_pad(p->set, o, o->choice[n].value);
    if (p->put) p->put(p, o, n); else cs_option_put(p->set, o, o->choice[n].value);
}

static void keys_reset(CsPage *p)
{
    cs_keys_defaults(p->keys);
    cs_page_say(p, "The default keys are back.");
    if (p->keys_changed) p->keys_changed(p);
}
static void key_clear(CsPage *p, int row, int slot)
{
    p->keys->vk[cs_key_actions[row].control][slot] = 0;
    cs_page_say(p, "Cleared.");
    if (p->keys_changed) p->keys_changed(p);
}
static void heard(CsPage *p, int vk)                /* the waiting slot gets a key, a mouse button or a wheel notch */
{
    const CsKeyAction *a = &cs_key_actions[p->sel];
    char n[48];
    int from, k;
    p->listen = 0;
    if (vk == VK_ESCAPE) { cs_page_say(p, "Cancelled."); return; }
    if (cs_keys_reserved(vk)) { cs_page_say(p, "That key belongs to the game itself (Esc, F1 settings, F11 or Alt+Enter fullscreen). Choose another."); return; }
    from = cs_keys_assign(p->keys, a->control, p->col, vk);
    cs_keys_name(vk, n, sizeof n);
    if (from >= 0 && from != a->control) {
        for (k = 0; k < cs_key_action_count && cs_key_actions[k].control != from; k++) ;
        snprintf(p->status, sizeof p->status, T("%s is now \"%s\" (it was \"%s\")."), T(n), T(a->label), T(k < cs_key_action_count ? cs_key_actions[k].label : "another action"));
    } else snprintf(p->status, sizeof p->status, T("%s is now \"%s\"."), T(n), T(a->label));
    if (p->keys_changed) p->keys_changed(p);
}

int cs_page_key(CsPage *p, int vk, int repeat)
{
    int last = p->rows, dir = vk == VK_LEFT ? -1 : 1;           /* last: the buttons' row */
    if (p->sub) return p->sub->key(p, vk, repeat);
    if (p->listen) { if (repeat) return 0; heard(p, vk); return 1; }
    switch (vk) {
    case VK_TAB: case VK_NEXT: return repeat ? 0 : cs_page_tab(p, 1);
    case VK_PRIOR: return repeat ? 0 : cs_page_tab(p, -1);
    case VK_UP: if (p->sel >= 0) { p->sel--; p->status[0] = 0; if (p->sel == last - 1 || p->col >= CSK_SLOTS) p->col = 0; } return 1;
    case VK_DOWN: if (p->sel < last) { p->sel++; p->status[0] = 0; if (p->sel == last) p->col = 0; } return 1;
    case VK_LEFT: case VK_RIGHT:
        if (p->sel < 0) return cs_page_tab(p, dir);
        if (p->sel == last) { p->col = (p->col + dir + p->buttons) % p->buttons; return 1; }
        if (!KEYS(p)) { if (p->row[p->sel]->n) change(p, p->sel, dir); return 1; }
        p->col += dir;
        if (p->col < 0) p->col = 0;
        if (p->col >= CSK_SLOTS) p->col = CSK_SLOTS - 1;
        return 1;
    case VK_RETURN: case VK_SPACE:
        if (repeat) return 0;
        if (p->sel < 0) p->sel = 0;
        else if (p->sel == last) p->press(p, p->col);
        else if (!KEYS(p)) change(p, p->sel, 1);
        else if (p->sel == cs_key_action_count) keys_reset(p);
        else { p->listen = 1; p->status[0] = 0; }
        return 1;
    case VK_DELETE:
        if (KEYS(p) && p->sel >= 0 && p->sel < cs_key_action_count) { key_clear(p, p->sel, p->col); return 1; }
        return 0;
    }
    return 0;
}

static int in(const RECT *r, int x, int y) { return r->right > r->left && x >= r->left && x < r->right && y >= r->top && y < r->bottom; }
/* What is there: 1 tab, 2 row, 3 its "<", 4 its ">", 5 key slot, 6 a button, 0 nothing. */
static int hit(const CsPage *p, int x, int y, int *a, int *b)
{
    int i, k;
    *a = *b = 0;
    for (i = 0; i < CS_PAGE_TABS; i++) if (in(&p->tab_r[i], x, y)) { *a = i; return 1; }
    for (i = 0; i < p->buttons; i++) if (in(&p->button_r[i], x, y)) { *a = i; return 6; }
    if (KEYS(p)) {
        for (i = 0; i < cs_key_action_count; i++) for (k = 0; k < CSK_SLOTS; k++) if (in(&p->slot_r[i][k], x, y)) { *a = i; *b = k; return 5; }
        if (in(&p->reset_r, x, y)) { *a = cs_key_action_count; return 2; }
        return 0;
    }
    for (i = 0; i < p->rows; i++) {
        if (in(&p->prev_r[i], x, y)) { *a = i; return 3; }
        if (in(&p->next_r[i], x, y)) { *a = i; return 4; }
        if (in(&p->row_r[i], x, y)) { *a = i; return 2; }
    }
    return 0;
}

int cs_page_point(CsPage *p, int x, int y)
{
    int a, b, what = hit(p, x, y, &a, &b), sel = p->sel, col = p->col;
    if (p->sub) return p->sub->point(p, x, y);
    if (p->listen || !what) return 0;
    if (what == 1) sel = -1;
    else if (what == 6) { sel = p->rows; col = a; }
    else { sel = a; if (what == 5) col = b; }
    if (sel == p->sel && col == p->col) return 0;
    if (sel != p->sel) p->status[0] = 0;
    p->sel = sel; p->col = col;
    return 1;
}

int cs_page_click(CsPage *p, int x, int y, int right)
{
    int a, b, what = hit(p, x, y, &a, &b);
    if (p->sub) return p->sub->click(p, x, y, right);
    if (!what) return 0;
    cs_page_point(p, x, y);
    switch (what) {
    case 1: if (a != p->tab && !right) go(p, a); break;
    case 2: if (KEYS(p)) { if (!right) keys_reset(p); } else if (p->row[a]->n || !right) change(p, a, right ? -1 : 1); break;
    case 3: change(p, a, -1); break;
    case 4: change(p, a, right ? -1 : 1); break;
    case 5: if (right) key_clear(p, a, b); else { p->listen = 1; p->status[0] = 0; } break;
    case 6: if (!right) p->press(p, a); break;
    }
    return 1;
}
