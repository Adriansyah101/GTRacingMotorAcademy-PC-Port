#ifdef _WIN32
#include <winsock2.h>
#else
#include "compat_net.h"
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "features.h"
#include "game.h"
#include "net.h"
#include "p2pnet.h"
#include "p2pui.h"

#define CODE_ALPHABET "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"

int p2p_online;
static volatile int form_kind, form_enter, name_form_pending;

void ui_clip_put(const char *s)
{
    const char *f = dev_getenv("GT_P2P_CODE_FILE");
    if (f && *f) {
        FILE *o = fopen(f, "w");
        if (o) {
            fputs(s, o);
            fclose(o);
        }
        return;
    }
#ifdef _WIN32
    if (!OpenClipboard(NULL))
        return;
    EmptyClipboard();
    size_t n = strlen(s) + 1;
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, n * 2);
    if (h) {
        WCHAR *w = GlobalLock(h);
        for (size_t i = 0; i < n; i++)
            w[i] = (WCHAR)(u8)s[i];
        GlobalUnlock(h);
        if (!SetClipboardData(CF_UNICODETEXT, h))
            GlobalFree(h);
    }
    CloseClipboard();
#else
    SDL_SetClipboardText(s);
#endif
}

int ui_clip_get(char *out, size_t cap)
{
    out[0] = 0;
    const char *f = dev_getenv("GT_P2P_CODE_FILE");
    if (f && *f) {
        FILE *i = fopen(f, "r");
        if (!i)
            return 0;
        size_t n = fread(out, 1, cap - 1, i);
        out[n] = 0;
        fclose(i);
        return n > 0;
    }
#ifdef _WIN32
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT) || !OpenClipboard(NULL))
        return 0;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    const WCHAR *w = h ? GlobalLock(h) : NULL;
    if (w) {
        size_t i = 0;
        for (; w[i] && i < cap - 1; i++)
            out[i] = w[i] < 128 ? (char)w[i] : ' ';
        out[i] = 0;
        GlobalUnlock(h);
    }
    CloseClipboard();
#else
    char *t = SDL_GetClipboardText();
    if (t) {
        size_t i = 0;
        for (; t[i] && i < cap - 1; i++)
            out[i] = (u8)t[i] < 128 ? t[i] : ' ';
        out[i] = 0;
        SDL_free(t);
    }
#endif
    return out[0] != 0;
}

static int code_char(int ch) { return ch && strchr(CODE_ALPHABET, toupper(ch)) != NULL; }

int ui_code_find(const char *t, char *out)
{
    for (const char *p = t; p && *p; p++) {
        if (!isalnum((u8)*p) || (p > t && isalnum((u8)p[-1])))
            continue;
        size_t n = 0;
        while (isalnum((u8)p[n]))
            n++;
        if (n != P2P_CODE_LEN)
            continue;
        size_t k = 0;
        while (k < n && code_char((u8)p[k]))
            k++;
        if (k != n)
            continue;
        for (k = 0; k < n; k++)
            out[k] = (char)toupper((u8)p[k]);
        out[n] = 0;
        return 1;
    }
    return 0;
}

void __real_F_1bb6c0(CPU *c);
void __wrap_F_1bb6c0(CPU *c)
{
    u32 ev = c->r[1];
    const char *name = rd32(ev + 4) ? (const char *)GP(rd32(ev + 4)) : "";
    if (!strcmp(name, "btnPCName") && rd32(ev + 8) == 6 && form_kind != 1)
        name_form_pending = 1;
    if (form_kind == 1 && !strcmp(name, "btnNo")) {
        if (rd32(ev + 8) == 6)
            form_enter = 1;
        static const char none[] = "";
        u32 old = rd32(ev + 4);
        wr32(ev + 4, GA((void *)none));
        __real_F_1bb6c0(c);
        wr32(ev + 4, old);
        return;
    }
    if (rd32(ev + 8) != 6 || !net_lan_on()) {
        __real_F_1bb6c0(c);
        return;
    }
    int online = !strcmp(name, "btnOnline"), online2 = !strcmp(name, "btnOnline2");
    if (online || online2) {
        static const char local[] = "btnWireless", local2[] = "btnWireless2";
        u32 old = rd32(ev + 4);
        wr32(ev + 4, GA((void *)(online ? local : local2)));
        lobby_online(1);
        __real_F_1bb6c0(c);
        wr32(ev + 4, old);
        return;
    }
    if (!strcmp(name, "btnWireless") || !strcmp(name, "btnWireless2") || !strcmp(name, "btnBluetooth")) {
        if (p2p_online)
            lobby_online(0);
    }
    __real_F_1bb6c0(c);
}

#define GT_UPDATE_SLOT (0x785f78u + 0x1c)
#define GT_UPDATE_FN 0x1bb57cu

static CRITICAL_SECTION form_cs;
static volatile int form_kind, form_enter, form_esc;
static volatile u32 form_tick;
static volatile LONG form_ver;
static char form_text[48], form_msg[96];

int p2p_form_open(void)
{
    if (form_kind && eagl_frames() - form_tick > 30) {
        form_kind = FORM_NONE;
        rt_log("[p2p] form closed: its menu was left\n");
    }
    return form_kind != FORM_NONE;
}

void ui_form_set(const char *s, const char *msg)
{
    EnterCriticalSection(&form_cs);
    snprintf(form_text, sizeof form_text, "%s", s);
    snprintf(form_msg, sizeof form_msg, "%s", msg ? msg : "");
    LeaveCriticalSection(&form_cs);
    InterlockedIncrement(&form_ver);
}

static int form_char_ok(int kind, int ch)
{
    if (kind == FORM_CODE)
        return code_char(ch);
    return ch >= 0x20 && ch < 0x7f && ch != ',' && ch != '\\' && ch != '"';
}

static void form_add(const char *s)
{
    EnterCriticalSection(&form_cs);
    size_t n = strlen(form_text), max = form_kind == FORM_CODE ? P2P_CODE_LEN : NAME_MAX;
    for (; *s; s++) {
        int ch = (u8)*s;
        if (form_kind == FORM_CODE)
            ch = toupper(ch);
        if (!form_char_ok(form_kind, ch))
            continue;
        if (n >= max)
            break;
        if (form_kind != FORM_CODE && ch == ' ' && (!n || form_text[n - 1] == ' '))
            continue;
        form_text[n++] = (char)ch;
    }
    form_text[n] = 0;
    form_msg[0] = 0;
    LeaveCriticalSection(&form_cs);
    InterlockedIncrement(&form_ver);
}

int p2p_form_event(const SDL_Event *e)
{
    if (!p2p_form_open())
        return 0;
    switch (e->type) {
    case SDL_EVENT_TEXT_INPUT:
        form_add(e->text.text);
        return 1;
    case SDL_EVENT_KEY_DOWN: {
        SDL_Keycode k = e->key.key;
        if (k == SDLK_BACKSPACE) {
            EnterCriticalSection(&form_cs);
            size_t n = strlen(form_text);
            if (n)
                form_text[n - 1] = 0;
            form_msg[0] = 0;
            LeaveCriticalSection(&form_cs);
            InterlockedIncrement(&form_ver);
        } else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
            form_enter = 1;
        } else if (k == SDLK_ESCAPE) {
            form_esc = 1;
        } else if (k == SDLK_V && (e->key.mod & SDL_KMOD_CTRL)) {
            char t[1024], code[P2P_CODE_MAX + 1];
            if (ui_clip_get(t, sizeof t)) {
                if (form_kind == FORM_CODE && ui_code_find(t, code)) {
                    ui_form_set(code, NULL);
                } else {
                    char *nl = strpbrk(t, "\r\n");
                    if (nl)
                        *nl = 0;
                    if (form_kind == FORM_CODE)
                        ui_form_set("", NULL);
                    form_add(t);
                }
            }
        }
        return 1;
    }
    case SDL_EVENT_KEY_UP:
        return 1;
    }
    return 0;
}

static char box_path[128];

static int box_on(u32 pl, const char *input)
{
    snprintf(box_path, sizeof box_path, "%s.field", input);
    if (rt_call2(GT_FN_SWF_FIND, pl, GA(box_path)))
        return 1;
    if (!rt_call2(GT_FN_SWF_FIND, pl, GA((void *)input)))
        return 0;
    rt_call4(GT_FN_SWF_GOTO_LABEL, pl, GA((void *)input), GA((void *)"On"), 1);
    return rt_call2(GT_FN_SWF_FIND, pl, GA(box_path)) ? 2 : 0;
}

void ui_box_off(u32 pl, const char *input)
{
    snprintf(box_path, sizeof box_path, "%s.field", input);
    if (rt_call2(GT_FN_SWF_FIND, pl, GA(box_path)))
        rt_call4(GT_FN_SWF_GOTO_LABEL, pl, GA((void *)input), GA((void *)"Off"), 1);
}

static void form_draw(u32 pl, const char *field, const char *input, const char *title, int opened)
{
    static LONG drawn = -1;
    static int rewrite;
    static char buf[200], val[64];
    int box = box_on(pl, input);
    if (opened)
        rewrite = 120;
    if ((rewrite > 0 && rewrite-- % 10 == 0) || box == 2)
        drawn = -1;
    if (drawn == form_ver)
        return;
    drawn = form_ver;
    EnterCriticalSection(&form_cs);
    if (box) {
        snprintf(buf, sizeof buf, "%s", form_msg[0] ? form_msg : title);
        snprintf(val, sizeof val, "%s_", form_text);
    } else {
        snprintf(buf, sizeof buf, "%s\n%s_%s%s", title, form_text, form_msg[0] ? "\n" : "", form_msg);
    }
    LeaveCriticalSection(&form_cs);
    if (rt_call2(GT_FN_SWF_FIND, pl, GA((void *)field)))
        rt_call4(GT_FN_SWF_SET_TEXT, pl, GA((void *)field), GA(buf), 1);
    if (box)
        rt_call4(GT_FN_SWF_SET_TEXT, pl, GA(box_path), GA(val), 1);
}

static u32 name_buf(void)
{
    u32 player = rd32(GT_PROFILE_SLOT), p = player ? rd32(player) : 0;
    return p ? rd32(p + 4) : 0;
}

void ui_name_get(char *out, size_t cap)
{
    u32 b = name_buf();
    out[0] = 0;
    if (!b || cap < 2)
        return;
    const u8 *p = GP(b);
    size_t n = 0;
    if (p[0] && p[1]) {
        for (; p[n] && n < 20 && n < cap - 1; n++)
            out[n] = p[n] < 0x80 ? (char)p[n] : '?';
    } else {
        for (size_t i = 0; i < 21 && n < cap - 1; i++) {
            unsigned ch = p[2 * i] | p[2 * i + 1] << 8;
            if (!ch)
                break;
            out[n++] = ch < 0x80 ? (char)ch : '?';
        }
    }
    out[n] = 0;
}

static void name_write(const char *s)
{
    u32 b = name_buf();
    if (!b)
        return;
    u8 *p = GP(b);
    memset(p, 0, 42);
    for (int i = 0; s[i] && i < 20; i++)
        p[2 * i] = (u8)s[i];
}

static char name_saved[32];
static int name_loaded;

static const char *name_path(char *buf, size_t n)
{
    char g[512];
    snprintf(g, sizeof g, "%s/Library/Preferences/player_name.txt", gt_guest_home);
    return gt_host_path(g, buf, n);
}

static void name_file_put(const char *s)
{
    char p[1024];
    FILE *f = fopen(name_path(p, sizeof p), "w");
    if (f) {
        fputs(s, f);
        fclose(f);
    }
}

void ui_name_set(const char *s)
{
    snprintf(name_saved, sizeof name_saved, "%s", s);
    name_loaded = 1;
    name_file_put(name_saved);
    _putenv_s("GT_PLAYER_NAME", name_saved);
    p2p_set_player_name(name_saved);
    name_write(name_saved);
    rt_log("[p2p] player name set (%u characters; the name itself is not logged)\n", (unsigned)strlen(s));
}

static void name_load(void)
{
    if (name_loaded)
        return;
    name_loaded = 1;
    char p[1024], file[sizeof name_saved] = "";
    FILE *f = fopen(name_path(p, sizeof p), "r");
    if (f) {
        if (fgets(file, sizeof file, f))
            file[strcspn(file, "\r\n")] = 0;
        fclose(f);
    }
    const char *e = getenv("GT_PLAYER_NAME");
    if (e && *e) {
        snprintf(name_saved, sizeof name_saved, "%.*s", NAME_MAX, e);
        if (strcmp(file, name_saved)) {
            name_file_put(name_saved);
            rt_log("[p2p] player name from GT_PLAYER_NAME, copied to player_name.txt\n");
        }
    } else {
        snprintf(name_saved, sizeof name_saved, "%s", file);
    }
    if (name_saved[0])
        p2p_set_player_name(name_saved);
}

void p2p_name_now(char *out, size_t cap)
{
    name_load();
    if (name_saved[0])
        snprintf(out, cap, "%s", name_saved);
    else
        ui_name_get(out, cap);
    if (!out[0])
        snprintf(out, cap, "iPad");
}

static void name_apply(void)
{
    name_load();
    u32 b = name_buf();
    if (!b)
        return;
    char now[32];
    ui_name_get(now, sizeof now);
    const u8 *q = GP(b);
    if (name_saved[0] && strcmp(now, name_saved))
        name_write(name_saved);
    else if (!name_saved[0] && q[0] && q[1] && now[0])
        name_write(now);
    static char lobby_name[sizeof name_saved];
    if (!name_saved[0] && now[0] && strcmp(lobby_name, now)) {
        snprintf(lobby_name, sizeof lobby_name, "%s", now);
        p2p_set_player_name(now);
    }
}

static void (*gt_update_fn)(CPU *);
static volatile int name_form_pending;

int ui_form_kind(void) { return form_kind; }

void ui_form_open(int kind, const char *text, const char *msg)
{
    form_tick = eagl_frames();
    form_kind = kind;
    form_enter = form_esc = 0;
    ui_form_set(dev_getenv("GT_FORM_TYPE") ? dev_getenv("GT_FORM_TYPE") : text, msg);
}

void ui_form_key(int ok)
{
    if (ok)
        form_enter = 1;
    else
        form_esc = 1;
}

void ui_form_close(void) { form_kind = FORM_NONE; }

int ui_form_run(u32 pl, const char *field, const char *input, const char *title, int opened, char *out, size_t cap)
{
    form_tick = eagl_frames();
    form_draw(pl, field, input, title, opened);
    if (!form_esc && !form_enter)
        return 0;
    int ok = form_enter;
    form_enter = form_esc = 0;
    EnterCriticalSection(&form_cs);
    snprintf(out, cap, "%s", form_text);
    LeaveCriticalSection(&form_cs);
    size_t n = strlen(out);
    while (n && out[n - 1] == ' ')
        out[--n] = 0;
    return ok ? 1 : -1;
}
static void gt_update_hook(CPU *c)
{
    u32 self = c->r[0];
    gt_update_fn(c);
    u32 pl = rd32(self + 4);
    if (!pl)
        return;
    static const char tile[] = "GameTypeMenu.btnPCName.txtTitle.field";
    static const char popup[] = "GameTypeMenu.needToUpdate", text[] = "GameTypeMenu.needToUpdate.Texts.field";
    static const char input[] = "GameTypeMenu.needToUpdate.Input";
    static char shown[64], label[64];
    static u32 shown_pl;
    char nm[32];
    name_apply();
    ui_name_get(nm, sizeof nm);
    snprintf(label, sizeof label, "NAME: %s", nm[0] ? nm : "-");
    if ((strcmp(shown, label) || shown_pl != pl) && rt_call2(GT_FN_SWF_FIND, pl, GA((void *)tile))) {
        snprintf(shown, sizeof shown, "%s", label);
        shown_pl = pl;
        rt_call4(GT_FN_SWF_SET_TEXT, pl, GA((void *)tile), GA(shown), 1);
    }
    int opened = 0;
    if (name_form_pending) {
        name_form_pending = 0;
        form_tick = eagl_frames();
        form_kind = FORM_NAME;
        form_enter = form_esc = 0;
        ui_form_set(dev_getenv("GT_FORM_TYPE") ? dev_getenv("GT_FORM_TYPE") : nm, NULL);
        rt_call4(GT_FN_SWF_GOTO_LABEL, pl, GA((void *)popup), GA((void *)"Show"), 1);
        opened = 1;
        rt_log("[p2p] name form open\n");
    }
    if (form_kind != FORM_NAME) {
        ui_box_off(pl, input);
        return;
    }
    form_tick = eagl_frames();
    if (rt_call2(GT_FN_SWF_FIND, pl, GA((void *)"GameTypeMenu.needToUpdate.txtOK.field")))
        rt_call4(GT_FN_SWF_SET_TEXT, pl, GA((void *)"GameTypeMenu.needToUpdate.txtOK.field"), GA((void *)"OK"), 1);
    form_draw(pl, text, input, "Your name", opened);
    if (form_esc || form_enter) {
        int ok = form_enter;
        form_enter = form_esc = 0;
        char v[48];
        EnterCriticalSection(&form_cs);
        snprintf(v, sizeof v, "%s", form_text);
        LeaveCriticalSection(&form_cs);
        size_t n = strlen(v);
        while (n && v[n - 1] == ' ')
            v[--n] = 0;
        if (ok && !n) {
            ui_form_set("", "Type a name");
            return;
        }
        if (ok)
            ui_name_set(v);
        form_kind = FORM_NONE;
        rt_call4(GT_FN_SWF_GOTO_LABEL, pl, GA((void *)popup), GA((void *)"Hide"), 1);
    }
}

#define TUTORIAL_Q "MainMenu.Tutorial_00"
#define CH_VISIBLE 0xab
#define MAIN_UPDATE_SLOT (GT_VT_MAIN_MENU + GT_VT_UPDATE)
#define MAIN_UPDATE_FN 0x1dfb50u

static int first_ask;
static int first_seen;
static u32 first_reshow, first_labels;
static int first_menu = -1;
static int tut_hidden;
static u8 tut_want;

static char fp_popup[32], fp_yes[64], fp_txtyes[64], fp_yesf[64], fp_nof[64], fp_field[64], fp_input[64];

static void first_paths(int menu)
{
    const char *m = menu ? "NavigationMenu" : "MainMenu";
    snprintf(fp_popup, sizeof fp_popup, "%s.FlurryPopup", m);
    snprintf(fp_yes, sizeof fp_yes, "%s.btnYes", fp_popup);
    snprintf(fp_txtyes, sizeof fp_txtyes, "%s.Texts.txtYes", fp_popup);
    snprintf(fp_yesf, sizeof fp_yesf, "%s.Texts.txtYes.Field", fp_popup);
    snprintf(fp_nof, sizeof fp_nof, "%s.Texts.txtNo.Field", fp_popup);
    snprintf(fp_field, sizeof fp_field, "%s.Texts.field", fp_popup);
    snprintf(fp_input, sizeof fp_input, "%s.Input", fp_popup);
}

int p2p_first_open(void)
{
    return form_kind == FORM_FIRST;
}

static void flurry_set(u32 pl, const char *path, const char *s)
{
    if (rt_call2(GT_FN_SWF_FIND, pl, GA((void *)path)))
        rt_call4(GT_FN_SWF_SET_TEXT, pl, GA((void *)path), GA((void *)s), 0);
}

static void first_show(u32 pl)
{
    rt_call4(GT_FN_SWF_GOTO_LABEL, pl, GA(fp_popup), GA((void *)"Show"), 1);
    rt_call3(GT_FN_SWF_SET_VISIBLE, pl, GA(fp_yes), 1);
    rt_call3(GT_FN_SWF_SET_VISIBLE, pl, GA(fp_txtyes), 1);
    first_labels = eagl_frames() + 120;
}

static u32 tut_var_back, tut_var_pl;
static u8 tut_val[16];

static void tut_var(u32 pl, int v)
{
    memset(tut_val, 0, sizeof tut_val);
    tut_val[1] = 1;
    tut_val[4] = (u8)v;
    rt_call4(GT_FN_SWF_SET_MEMBER, pl, GA((void *)"_root"), GA((void *)"isInTutorial"), GA(tut_val));
}

static u8 hint_want;
static void hide_one(u32 pl, const char *path, int hide, u8 *want)
{
    u32 ch = rt_call2(GT_FN_SWF_FIND, pl, GA((void *)path));
    if (!ch)
        return;
    volatile u8 *v = (volatile u8 *)GP(ch + CH_VISIBLE);
    if (hide) {
        if (!tut_hidden || *v)
            *want = *v;
        *v = 0;
    } else {
        *v = *want;
    }
}

static void tut_hide(u32 pl, int hide)
{
    static char hint[64];
    if (!hide && !tut_hidden)
        return;
    snprintf(hint, sizeof hint, "%s.Tutorial_06", fp_popup);
    hide_one(pl, TUTORIAL_Q, hide, &tut_want);
    hide_one(pl, hint, hide, &hint_want);
    tut_hidden = hide;
    if (!hide)
        rt_log("[p2p] the tutorial question %s\n", tut_want ? "back" : "stays hidden (the game had not shown it)");
}

static void first_update(u32 pl, int menu)
{
    if (!pl || !first_ask)
        return;
    if (first_ask == 2 && menu != first_menu)
        return;
    if (tut_var_back && (int)(eagl_frames() - tut_var_back) >= 0) {
        tut_var_back = 0;
        tut_var(tut_var_pl, 1);
        rt_log("[p2p] _root.isInTutorial true again\n");
    }
    int opened = 0;
    if (first_ask == 1) {
        first_paths(menu);
        if (++first_seen < 6 || !rt_call2(GT_FN_SWF_FIND, pl, GA(fp_popup)))
            return;
        first_ask = 2;
        first_menu = menu;
        if (!net_lan_on()) {
            rt_log("[p2p] first start: no name asked (GT_LAN_MULTIPLAYER=0)\n");
            return;
        }
        form_tick = eagl_frames();
        form_kind = FORM_FIRST;
        form_enter = form_esc = 0;
        ui_form_set(dev_getenv("GT_FORM_TYPE") ? dev_getenv("GT_FORM_TYPE") : "", NULL);
        first_show(pl);
        opened = 1;
        rt_log("[p2p] first start: name form open (frame %u)\n", eagl_frames());
    }
    if (form_kind != FORM_FIRST) {
        if (tut_hidden) {
            ui_box_off(pl, fp_input);
            tut_hide(pl, 0);
        }
        return;
    }
    form_tick = eagl_frames();
    tut_hide(pl, 1);
    if (first_reshow && (int)(eagl_frames() - first_reshow) >= 0) {
        first_reshow = 0;
        first_show(pl);
        opened = 1;
    }
    if ((int)(first_labels - eagl_frames()) > 0 && eagl_frames() % 10 == 0) {
        flurry_set(pl, fp_yesf, "OK");
        flurry_set(pl, fp_nof, "LATER");
    }
    form_draw(pl, fp_field, fp_input, "Your name", opened);
    if (form_esc || form_enter) {
        int ok = form_enter;
        form_enter = form_esc = 0;
        char v[48];
        EnterCriticalSection(&form_cs);
        snprintf(v, sizeof v, "%s", form_text);
        LeaveCriticalSection(&form_cs);
        size_t n = strlen(v);
        while (n && v[n - 1] == ' ')
            v[--n] = 0;
        if (ok && !n) {
            ui_form_set("", "Type a name");
            return;
        }
        if (ok)
            ui_name_set(v);
        else
            rt_log("[p2p] first start: name left for later\n");
        form_kind = FORM_NONE;
        first_reshow = 0;
        rt_call4(GT_FN_SWF_GOTO_LABEL, pl, GA(fp_popup), GA((void *)"Hided"), 0);
        ui_box_off(pl, fp_input);
        tut_hide(pl, 0);
    }
}

void p2p_nav_update(u32 pl)
{
    first_update(pl, 1);
}

static void (*main_update_fn)(CPU *);
static void main_update_hook(CPU *c)
{
    u32 self = c->r[0];
    main_update_fn(c);
    first_update(rd32(self + 4), 0);
}

int p2p_nav_event(CPU *c)
{
    if (form_kind != FORM_FIRST)
        return 0;
    u32 ev = c->r[1];
    const char *name = rd32(ev + 4) ? (const char *)GP(rd32(ev + 4)) : "";
    int yes = !strcmp(name, "btnYes"), no = !strcmp(name, "btnNo");
    if (!yes && !no)
        return 0;
    u32 path = rt_call1(GT_FN_EVENT_PATH, ev);
    if (!path || !strstr((const char *)GP(path), "FlurryPopup"))
        return 0;
    u32 pl = rd32(c->r[0] + 4);
    if (pl && hint_want) {
        if (!tut_var_back)
            tut_var(pl, 0);
        tut_var_pl = pl;
        tut_var_back = eagl_frames() + 30;
    }
    if (rd32(ev + 8) == 6) {
        if (yes)
            form_enter = 1;
        else
            form_esc = 1;
        first_reshow = eagl_frames() + 45;
    }
    return 1;
}

static void first_init(void)
{
    const char *e = getenv("GT_FIRST_NAME");
    if (e && *e == '0') {
        rt_log("[p2p] FIRST_NAME off (GT_FIRST_NAME=0)\n");
        return;
    }
    if (e && !_stricmp(e, "force")) {
        first_ask = 1;
        rt_log("[p2p] FIRST_NAME: asked on this start (GT_FIRST_NAME=force)\n");
        return;
    }
    char g[512], p[1024];
    static const char *const saves[] = {"Documents/Profile_Free.0.gts", "Documents/data.sav"};
    for (int i = 0; i < 2; i++) {
        snprintf(g, sizeof g, "%s/%s", gt_guest_home, saves[i]);
        if (GetFileAttributesA(gt_host_path(g, p, sizeof p)) != INVALID_FILE_ATTRIBUTES)
            return;
    }
    if (GetFileAttributesA(name_path(p, sizeof p)) != INVALID_FILE_ATTRIBUTES)
        return;
    first_ask = 1;
    rt_log("[p2p] first start (no save): the name is asked at the main menu\n");
}

void p2p_init(void)
{
    InitializeCriticalSection(&form_cs);
    name_load();
    first_init();
    if (first_ask)
        gt_hook_slot(MAIN_UPDATE_SLOT, MAIN_UPDATE_FN, &main_update_fn, main_update_hook, "p2p main_update_hook");
    gt_hook_slot(GT_UPDATE_SLOT, GT_UPDATE_FN, &gt_update_fn, gt_update_hook, "p2p gt_update_hook");
    lobby_init();
}
