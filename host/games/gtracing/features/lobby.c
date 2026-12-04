#ifdef _WIN32
#include <winsock2.h>
#else
#include "compat_net.h"
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "features.h"
#include "game.h"
#include "net.h"
#include "p2pnet.h"
#include "p2pui.h"

#define PORT_HOST 28190

#define G_MP_KIND 0x4390u
#define G_GRID_CARS 0x17d0u
#define MP_KIND_WLAN 1
#define GRID_MAX_ADDR 0x773904u

#define MGR_NAME 0x4
#define MGR_STATE 0x34
#define MGR_INFO 0x48
#define MGR_INFO_LEN 0x4c
#define MGR_SET_INFO 0x8c
#define MGR_SET_CAP 0x9c
#define MGR_RESET 0xa8
#define MGR_SEARCH 0xac
#define MGR_STOP_SEARCH 0xb0
#define MGR_JOIN 0xb4
#define MGR_COUNT 0xd8
#define MGR_ENTRY 0xe0
#define MGR_SEARCHING 9
#define MGR_JOINED 0xb
#define MGR_JOIN_FAILED 0x11
#define MGR_NAME_MAX 20
#define JOIN_DIRECT 2
#define ENTRY_INFO 0x20
#define ENTRY_VALID 0x2c
#define INFO_SIZE 0x27
#define INFO_NAME_MAX 0x20
#define INFO_PLAYERS 0x23
#define INFO_MAX 0x24

#define JM_COUNT 0x4f0
#define JM_SEL 0x4f4
#define JM_SCROLL 0x4f8
#define ROWS 6
#define NO_ROW 0xffffffffu

#define JOIN_VT 0x7865d8u
#define HOST_VT 0x786418u
#define LOBBY_VT 0x787ef8u
#define JOIN_UPDATE_FN 0x1c26fcu
#define JOIN_EVENT_FN 0x1c28d4u
#define HOST_UPDATE_FN 0x1c0810u
#define HOST_EVENT_FN 0x1c0b38u
#define LOBBY_UPDATE_FN 0x1b4c64u
#define LOBBY_EVENT_FN 0x21f644u
#define FN_GOTO_FRAME 0x50bc64u
#define FN_MAKE_MANAGER 0x12a04cu
#define SCENE_OPEN_MENU 0x34

#define EV_PRESS 2
#define EV_RELEASE 6
#define LIST_REFRESH_MS 10000
#define SEARCH_RETRY_MS 3000
#define FAIL_SHOW_MS 3500
#define REDRAW_FRAMES 15

enum { JOIN_IDLE, JOIN_P2P, JOIN_SEARCH, JOIN_NATIVE, JOIN_DONE };

static DWORD redirect_until;
static char cur_menu[40];
static int slots, fill_ai = 1, grid_max = P2P_PLAYERS_MAX;
static int create_private, create_pending, code_copied;
static int bar_mode, form_pending;
static p2p_room rooms[P2P_ROOMS_MAX];
static int nrooms, list_state = -1;
static DWORD refreshed_at;
static int join_phase;
static char join_id[P2P_ID_LEN + 1], join_label[P2P_NAME_MAX + 16];
static DWORD search_at, fail_until;
static char popup_text[200];

static const char m_join[] = "JoinMenu", m_type[] = "GameTypeMenu", m_host[] = "HostMenu";
static const char conn_popup[] = "JoinMenu.ConnectionPopup", conn_text[] = "JoinMenu.ConnectionPopup.Texts.field";
static const char d_popup[] = "JoinMenu.DisconnectedPopup";
static const char d_text[] = "JoinMenu.DisconnectedPopup.PopupCongrats.TxtCongrats";
static const char d_ok[] = "JoinMenu.DisconnectedPopup.PopupCongrats.txtOk";
static const char d_input[] = "JoinMenu.DisconnectedPopup.PopupCongrats.Input";
static const char *const bar_btn[3] = {"JoinMenu.btnLobbyCreate", "JoinMenu.btnLobbyCode", "JoinMenu.btnLobbyName"};
static const char *const bar_label[3] = {"JoinMenu.btnLobbyCreate.txtJoin.field", "JoinMenu.btnLobbyCode.txtJoin.field",
                                         "JoinMenu.btnLobbyName.txtJoin.field"};
static const char *const bar_icon[3] = {"JoinMenu.btnLobbyCreate.Icon", "JoinMenu.btnLobbyCode.Icon", "JoinMenu.btnLobbyName.Icon"};
static const char *const bar_icon_mode[2] = {"Mode0", "Mode1"};
static const char *const bar_text[2][3] = {{"CREATE LOBBY", "PRIVATE CODE", "NAME"}, {"PUBLIC", "PRIVATE", "CANCEL"}};

static u32 mgr(void)
{
    u32 g = gt_game();
    return g ? rd32(g + G_ONLINE_REQ) : 0;
}

static u32 mfn(u32 m, u32 slot) { return rd32(rd32(m) + slot); }

static const char *ev_name(u32 ev) { return rd32(ev + 4) ? (const char *)GP(rd32(ev + 4)) : ""; }

static int ev_under(u32 ev, const char *part)
{
    u32 path = rt_call1(GT_FN_EVENT_PATH, ev);
    return path && strstr((const char *)GP(path), part) != NULL;
}

static void ev_swallow(CPU *c, void (*fn)(CPU *))
{
    static const char none[] = "";
    u32 ev = c->r[1], old = rd32(ev + 4);
    wr32(ev + 4, GA((void *)none));
    fn(c);
    wr32(ev + 4, old);
}

static int swf_has(u32 pl, const char *path) { return rt_call2(GT_FN_SWF_FIND, pl, GA((void *)path)) != 0; }

static void swf_text(u32 pl, const char *path, const char *s)
{
    if (swf_has(pl, path))
        rt_call4(GT_FN_SWF_SET_TEXT, pl, GA((void *)path), GA((void *)s), 0);
}

static void swf_show(u32 pl, const char *path, int on)
{
    if (swf_has(pl, path))
        rt_call3(GT_FN_SWF_SET_VISIBLE, pl, GA((void *)path), on);
}

static void swf_label(u32 pl, const char *path, const char *label, int play)
{
    if (swf_has(pl, path))
        rt_call4(GT_FN_SWF_GOTO_LABEL, pl, GA((void *)path), GA((void *)label), play);
}

static void open_menu(const char *name)
{
    u32 sc = menu3d_scene();
    if (sc)
        rt_call4(mfn(sc, SCENE_OPEN_MENU), sc, GA((void *)name), 1, 0);
}

int lobby_slots(void) { return slots; }

int lobby_fill(void) { return fill_ai; }

static int mp_wlan(void)
{
    u32 g = gt_game();
    return g && rd32(g + G_MP_KIND) == MP_KIND_WLAN;
}

static void manager_ensure(void)
{
    u32 g = gt_game();
    if (!g || mgr())
        return;
    wr32(g + G_MP_KIND, MP_KIND_WLAN);
    rt_call2(FN_MAKE_MANAGER, g, MP_KIND_WLAN);
    rt_log("[lobby] a new network manager%s\n", mgr() ? "" : ": failed");
}

void lobby_online(int on)
{
    join_phase = JOIN_IDLE;
    bar_mode = 0;
    if (on) {
        p2p_online = 1;
        redirect_until = GetTickCount() + 3000;
        nrooms = 0;
        list_state = -1;
        refreshed_at = 0;
        rt_log("[lobby] Online: the Lobbies page\n");
        return;
    }
    p2p_online = 0;
    p2p_stop();
    rt_log("[lobby] Online left\n");
}

void p2p_bound(u16 port)
{
    if (!p2p_online || port != PORT_HOST || p2p_hosting())
        return;
    code_copied = 0;
    p2p_host(create_private);
    rt_log("[lobby] the race host opened a %s lobby\n", create_private ? "private" : "public");
}

void p2p_poll(void)
{
}

u32 p2p_menu_redirect(u32 name)
{
    const char *n = name ? (const char *)GP(name) : "";
    u32 out = name;
    if (p2p_online) {
        if (!strcmp(n, "GLLiveLoginMenu") && redirect_until && (int)(redirect_until - GetTickCount()) > 0) {
            redirect_until = 0;
            out = GA((void *)m_join);
            rt_log("[lobby] GLLiveLoginMenu -> Lobbies\n");
        } else if (!strcmp(n, "ServerTypeMenu")) {
            if (!strcmp(cur_menu, m_join)) {
                out = GA((void *)m_type);
                lobby_online(0);
                rt_log("[lobby] Back from Lobbies -> GameTypeMenu\n");
            } else {
                out = GA((void *)m_join);
                join_phase = JOIN_IDLE;
                refreshed_at = 0;
                p2p_stop();
                manager_ensure();
                rt_log("[lobby] %s -> Lobbies (the room is closed)\n", cur_menu);
            }
        }
    }
    snprintf(cur_menu, sizeof cur_menu, "%s", out ? (const char *)GP(out) : "");
    return out;
}

static void code_copy_once(void)
{
    if (!create_private || code_copied || !p2p_hosting())
        return;
    char code[P2P_CODE_MAX + 1];
    p2p_code(code, sizeof code);
    if (!code[0])
        return;
    code_copied = 1;
    ui_clip_put(code);
    rt_log("[lobby] the private code is on the clipboard\n");
}

static const char *list_message(void)
{
    if (!p2p_enabled())
        return "Online play is off";
    if (list_state == P2P_LIST_FAILED)
        return "The lobby server is out of reach";
    if (list_state == P2P_LIST_READY)
        return "No open lobbies: press CREATE LOBBY";
    return "Looking for lobbies...";
}

static void list_fill(u32 self)
{
    u32 pl = rd32(self + 4);
    if (!pl)
        return;
    int n = nrooms;
    wr32(self + JM_COUNT, (u32)n);
    int sel = (int)rd32(self + JM_SEL), scroll = (int)rd32(self + JM_SCROLL);
    if (scroll < 0 || scroll + sel >= n) {
        sel = -1;
        scroll = 0;
        wr32(self + JM_SEL, NO_ROW);
        wr32(self + JM_SCROLL, 0);
    }
    static char host[ROWS][P2P_NAME_MAX + 48], state[ROWS][16], count[ROWS][16];
    char path[64];
    for (int r = 0; r < ROWS; r++) {
        int k = scroll + r;
        host[r][0] = state[r][0] = count[r][0] = 0;
        if (k < n) {
            snprintf(host[r], sizeof host[r], "%s", rooms[k].name[0] ? rooms[k].name : "?");
            snprintf(state[r], sizeof state[r], "%s", rooms[k].players >= rooms[k].max ? "Full" : "Open");
            snprintf(count[r], sizeof count[r], "%d/%d", rooms[k].players, rooms[k].max);
        } else if (!r && !n) {
            snprintf(host[r], sizeof host[r], "%s", list_message());
        }
        snprintf(path, sizeof path, "JoinMenu.ServerList.txtHostName%d", r + 1);
        swf_text(pl, path, host[r]);
        snprintf(path, sizeof path, "JoinMenu.ServerList.txtTrack%d", r + 1);
        swf_text(pl, path, state[r]);
        snprintf(path, sizeof path, "JoinMenu.ServerList.txtPlayers%d", r + 1);
        swf_text(pl, path, count[r]);
        snprintf(path, sizeof path, "JoinMenu.ServerList.txtCarClass%d", r + 1);
        if (swf_has(pl, path))
            rt_call4(FN_GOTO_FRAME, pl, GA(path), 0, 0);
        snprintf(path, sizeof path, "JoinMenu.ServerList.btnServer%d", r + 1);
        swf_label(pl, path, r == sel ? "Selected" : "Unselect", 0);
    }
    swf_text(pl, "JoinMenu.ServerList.txtHostTitle", "Lobby");
    swf_text(pl, "JoinMenu.ServerList.txtTrackTitle", "Status");
    swf_text(pl, "JoinMenu.ServerList.txtClassTitle", "Players");
    int joinable = sel >= 0 && scroll + sel < n && rooms[scroll + sel].players < rooms[scroll + sel].max;
    swf_show(pl, "JoinMenu.btnJoin", joinable || join_phase);
    swf_show(pl, "JoinMenu.btnUpArrow", 1);
    swf_show(pl, "JoinMenu.btnDownArrow", 1);
}

void __real_F_2195b8(CPU *c);
void __wrap_F_2195b8(CPU *c)
{
    if (!p2p_online) {
        __real_F_2195b8(c);
        return;
    }
    list_fill(c->r[0]);
}

static void popup_set(u32 pl, const char *fmt, const char *a, const char *b)
{
    char t[sizeof popup_text];
    snprintf(t, sizeof t, fmt, a ? a : "", b ? b : "");
    if (!strcmp(t, popup_text))
        return;
    snprintf(popup_text, sizeof popup_text, "%s", t);
    swf_text(pl, conn_text, popup_text);
}

static void join_begin(u32 pl, const char *room_id, const char *code, const char *label)
{
    p2p_stop();
    if (room_id) {
        snprintf(join_id, sizeof join_id, "%s", room_id);
        p2p_join_room(room_id);
    } else {
        join_id[0] = 0;
        p2p_join_code(code);
    }
    snprintf(join_label, sizeof join_label, "%s", label);
    join_phase = JOIN_P2P;
    search_at = fail_until = 0;
    popup_text[0] = 0;
    swf_label(pl, conn_popup, "Show", 1);
    swf_show(pl, "JoinMenu.ConnectionPopup.btnCancel", 1);
    swf_show(pl, "JoinMenu.btnJoin", 1);
    popup_set(pl, "Connecting to %s...%s", join_label, NULL);
    rt_log("[lobby] joining a lobby (%s)\n", room_id ? "from the list" : "by its code");
}

static void join_stop(void)
{
    u32 m = mgr();
    if (m && join_phase >= JOIN_SEARCH && join_phase < JOIN_DONE)
        rt_call1(mfn(m, MGR_STOP_SEARCH), m);
    join_phase = JOIN_IDLE;
}

static void join_fail(u32 pl, const char *why)
{
    join_stop();
    p2p_stop();
    popup_set(pl, "Could not join %s: %s", join_label, why);
    fail_until = GetTickCount() + FAIL_SHOW_MS;
    refreshed_at = 0;
    rt_log("[lobby] join failed: %s\n", why);
}

static int host_entry(u32 m)
{
    int n = (int)rt_call1(mfn(m, MGR_COUNT), m), pick = -1;
    for (int k = 0; k < n; k++) {
        u32 e = rt_call2(mfn(m, MGR_ENTRY), m, (u32)k);
        if (!e || !*(u8 *)GP(e + ENTRY_VALID))
            continue;
        u32 info = rd32(e + ENTRY_INFO);
        if (!info)
            continue;
        const u8 *ip = GP(info);
        if (ip[INFO_PLAYERS] >= ip[INFO_MAX])
            continue;
        if (join_id[0] && !strncmp((const char *)ip, join_label, INFO_NAME_MAX))
            return k;
        if (pick < 0)
            pick = k;
    }
    return pick;
}

static void join_step(u32 pl, u32 m, u32 state_before)
{
    if (!join_phase || join_phase == JOIN_DONE)
        return;
    DWORD now = GetTickCount();
    int err;
    int st = p2p_state(&err);
    char status[P2P_STATUS_MAX];
    p2p_status(status, sizeof status);
    if (st == P2P_FAILED || st == P2P_IDLE) {
        join_fail(pl, status[0] ? status : "the connection was lost");
        return;
    }
    if (join_phase == JOIN_P2P) {
        if (st != P2P_CONNECTED) {
            popup_set(pl, "Connecting to %s: %s", join_label, status);
            return;
        }
        join_phase = JOIN_SEARCH;
        search_at = 0;
        rt_log("[lobby] connected to the host: looking for its race\n");
    }
    if (!m)
        return;
    u32 mst = rd32(m + MGR_STATE);
    if (mst == MGR_JOINED) {
        join_phase = JOIN_DONE;
        popup_set(pl, "Joined %s%s", join_label, NULL);
        rt_log("[lobby] in the host's race lobby\n");
        return;
    }
    if (join_phase == JOIN_NATIVE) {
        if (state_before != MGR_JOIN_FAILED)
            return;
        swf_label(pl, conn_popup, "Show", 1);
        popup_text[0] = 0;
        join_phase = JOIN_SEARCH;
        search_at = now;
    }
    popup_set(pl, "Connected. Waiting for %s to open the race...%s", join_label, NULL);
    if (!search_at || now - search_at >= SEARCH_RETRY_MS) {
        if (rd32(m + MGR_STATE) == MGR_SEARCHING)
            rt_call1(mfn(m, MGR_STOP_SEARCH), m);
        else if (!search_at)
            rt_call1(mfn(m, MGR_RESET), m);
        if (!rt_call2(mfn(m, MGR_SEARCH), m, 0))
            rt_log("[lobby] the race search did not start (state %u)\n", rd32(m + MGR_STATE));
        search_at = now ? now : 1;
    }
    int k = host_entry(m);
    if (k < 0)
        return;
    rt_call1(mfn(m, MGR_STOP_SEARCH), m);
    char me[MGR_NAME_MAX + 1];
    p2p_name_now(me, sizeof me);
    snprintf((char *)GP(m + MGR_NAME), MGR_NAME_MAX + 1, "%s", me);
    if (rt_call3(mfn(m, MGR_JOIN), m, (u32)k, JOIN_DIRECT)) {
        join_phase = JOIN_NATIVE;
        popup_set(pl, "Joining the race of %s...%s", join_label, NULL);
        rt_log("[lobby] joining the host's race (entry %d)\n", k);
    } else {
        search_at = 0;
    }
}

static void create_lobby(int is_private)
{
    bar_mode = 0;
    join_phase = JOIN_IDLE;
    p2p_stop();
    create_private = is_private;
    code_copied = 0;
    p2p_host(is_private);
    create_pending = 1;
    rt_log("[lobby] Create Lobby: %s\n", is_private ? "private" : "public");
}

static void bar_draw(u32 pl, int on)
{
    static u32 drawn_pl;
    static int drawn_mode = -1, drawn_on = -1, tick;
    if (pl == drawn_pl && bar_mode == drawn_mode && on == drawn_on && ++tick % REDRAW_FRAMES)
        return;
    drawn_pl = pl;
    drawn_mode = bar_mode;
    drawn_on = on;
    for (int i = 0; i < 3; i++) {
        swf_show(pl, bar_btn[i], on);
        if (!on)
            continue;
        swf_text(pl, bar_label[i], bar_text[bar_mode][i]);
        swf_label(pl, bar_icon[i], bar_icon_mode[bar_mode], 0);
    }
}

static void forms_step(u32 pl)
{
    int opened = 0;
    if (form_pending) {
        int k = form_pending;
        form_pending = 0;
        if (k == FORM_CODE) {
            char t[1024], code[P2P_CODE_MAX + 1] = "";
            if (ui_clip_get(t, sizeof t))
                ui_code_find(t, code);
            ui_form_open(FORM_CODE, code, NULL);
        } else {
            char nm[32];
            p2p_name_now(nm, sizeof nm);
            ui_form_open(FORM_NAME, nm, NULL);
        }
        swf_label(pl, d_popup, "Show", 1);
        opened = 1;
        rt_log("[lobby] %s form open\n", k == FORM_CODE ? "private code" : "name");
    }
    int kind = ui_form_kind();
    if (kind != FORM_CODE && kind != FORM_NAME) {
        ui_box_off(pl, d_input);
        return;
    }
    swf_text(pl, d_ok, "OK");
    char v[48];
    int r = ui_form_run(pl, d_text, d_input,
                        kind == FORM_CODE ? "6 letters" : "Your name",
                        opened, v, sizeof v);
    if (r == 1 && kind == FORM_CODE) {
        char code[P2P_CODE_MAX + 1];
        if (!ui_code_find(v, code)) {
            ui_form_set(v, "Must be 6 letters");
            return;
        }
        ui_form_close();
        swf_label(pl, d_popup, "Hide", 1);
        ui_box_off(pl, d_input);
        join_begin(pl, NULL, code, code);
        return;
    }
    if (r == 1 && !v[0]) {
        ui_form_set("", "Type a name");
        return;
    }
    if (r == 1)
        ui_name_set(v);
    if (r) {
        ui_form_close();
        swf_label(pl, d_popup, "Hide", 1);
        ui_box_off(pl, d_input);
    }
}

static void (*join_update_fn)(CPU *), (*join_event_fn)(CPU *);
static void join_update_hook(CPU *c)
{
    u32 self = c->r[0], m = mgr();
    u32 state_before = m ? rd32(m + MGR_STATE) : 0;
    join_update_fn(c);
    u32 pl = rd32(self + 4);
    if (!pl)
        return;
    if (!p2p_online) {
        bar_draw(pl, 0);
        if (ui_form_kind() == FORM_NONE)
            ui_box_off(pl, d_input);
        return;
    }
    if (create_pending) {
        create_pending = 0;
        open_menu(m_host);
        return;
    }
    bar_draw(pl, 1);
    forms_step(pl);
    join_step(pl, m, state_before);
    DWORD now = GetTickCount();
    if (fail_until && (int)(now - fail_until) >= 0) {
        fail_until = 0;
        swf_label(pl, conn_popup, "Hided", 0);
    }
    if (!join_phase && (!refreshed_at || now - refreshed_at >= LIST_REFRESH_MS)) {
        refreshed_at = now ? now : 1;
        p2p_refresh_rooms();
    }
    static p2p_room got[P2P_ROOMS_MAX];
    static u32 filled_pl;
    int ls, n = p2p_rooms(got, P2P_ROOMS_MAX, &ls);
    if (n != nrooms || ls != list_state || memcmp(got, rooms, (size_t)n * sizeof *got) || pl != filled_pl) {
        memcpy(rooms, got, (size_t)n * sizeof *got);
        nrooms = n;
        list_state = ls;
        filled_pl = pl;
        list_fill(self);
    }
}

static void join_event_hook(CPU *c)
{
    u32 self = c->r[0], ev = c->r[1];
    const char *name = ev_name(ev);
    u32 type = rd32(ev + 8);
    int kind = ui_form_kind();
    if ((kind == FORM_CODE || kind == FORM_NAME) && !strcmp(name, "btnOk") && ev_under(ev, "DisconnectedPopup")) {
        if (type == EV_RELEASE)
            ui_form_key(1);
        ev_swallow(c, join_event_fn);
        return;
    }
    if (!p2p_online) {
        join_event_fn(c);
        return;
    }
    if (!strncmp(name, "btnLobby", 8)) {
        if (type == EV_RELEASE && kind == FORM_NONE && !join_phase) {
            int b = !strcmp(name, "btnLobbyCreate") ? 0 : !strcmp(name, "btnLobbyCode") ? 1 : 2;
            if (bar_mode)
                b == 2 ? (void)(bar_mode = 0) : create_lobby(b == 1);
            else if (b == 0)
                bar_mode = 1;
            else
                form_pending = b == 1 ? FORM_CODE : FORM_NAME;
        }
        ev_swallow(c, join_event_fn);
        return;
    }
    if (!strcmp(name, "btnJoin")) {
        if (type == EV_PRESS && !join_phase) {
            u32 pl = rd32(self + 4);
            int sel = (int)rd32(self + JM_SEL), k = sel + (int)rd32(self + JM_SCROLL);
            if (pl && sel >= 0 && k < nrooms && rooms[k].players < rooms[k].max)
                join_begin(pl, rooms[k].id, NULL, rooms[k].name);
        }
        ev_swallow(c, join_event_fn);
        return;
    }
    if (!strcmp(name, "btnCancel") && ev_under(ev, "ConnectionPopup") && type == EV_RELEASE && join_phase) {
        join_stop();
        p2p_stop();
        refreshed_at = 0;
        rt_log("[lobby] join cancelled\n");
    }
    join_event_fn(c);
}

static const char *const row_path[2][3] = {
    {"HostMenu.File1.txtSlotsTitle", "HostMenu.File1.txtSlotsNbr", "HostMenu.File1.SlotsNumber"},
    {"HostMenu.File1.txtAITitle", "HostMenu.File1.txtAINbr", "HostMenu.File1.AINumber"}};

static void rows_draw(u32 pl, int on)
{
    static u32 drawn_pl;
    static int drawn_slots = -1, drawn_ai = -1, drawn_on = -1, tick;
    if (pl == drawn_pl && slots == drawn_slots && fill_ai == drawn_ai && on == drawn_on && ++tick % REDRAW_FRAMES)
        return;
    drawn_pl = pl;
    drawn_slots = slots;
    drawn_ai = fill_ai;
    drawn_on = on;
    static char nbr[8];
    snprintf(nbr, sizeof nbr, "%d", slots);
    for (int r = 0; r < 2; r++)
        for (int i = 0; i < 3; i++)
            swf_show(pl, row_path[r][i], on);
    if (!on)
        return;
    swf_text(pl, row_path[0][0], "Slots:");
    swf_text(pl, row_path[0][1], nbr);
    swf_text(pl, row_path[1][0], "Fill with AI:");
    swf_text(pl, row_path[1][1], fill_ai ? "On" : "Off");
}

static void slots_sync(void)
{
    u32 g = gt_game(), m = mgr();
    if (!g || !m || !mp_wlan())
        return;
    wr32(g + G_GRID_CARS, (u32)slots);
    u32 info = rd32(m + MGR_INFO);
    if (info && rd32(m + MGR_INFO_LEN) >= INFO_SIZE) {
        static u8 buf[INFO_SIZE + 1] __attribute__((aligned(4)));
        memcpy(buf, GP(info + 4), INFO_SIZE);
        buf[INFO_MAX] = (u8)slots;
        rt_call4(mfn(m, MGR_SET_INFO), m, GA(buf), INFO_SIZE, 0);
    }
    rt_call2(mfn(m, MGR_SET_CAP), m, (u32)(slots - 1));
    if (p2p_online)
        p2p_set_max_players(slots);
    rt_log("[lobby] the race is open for %d cars (fill with AI %s)\n", slots, fill_ai ? "on" : "off");
}

static void (*host_update_fn)(CPU *), (*host_event_fn)(CPU *);
static void host_update_hook(CPU *c)
{
    u32 self = c->r[0];
    host_update_fn(c);
    u32 pl = rd32(self + 4);
    if (!pl)
        return;
    rows_draw(pl, mp_wlan());
    lobbyai_setup_page();
    if (p2p_online) {
        code_copy_once();
        if (p2p_hosting())
            p2p_set_max_players(slots);
    }
}

static void host_event_hook(CPU *c)
{
    u32 ev = c->r[1];
    const char *name = ev_name(ev);
    u32 type = rd32(ev + 8);
    int right = !strcmp(name, "btnRightArrow");
    if (right || !strcmp(name, "btnLeftArrow")) {
        int s = ev_under(ev, "SlotsNumber"), a = !s && ev_under(ev, "AINumber");
        if (s || a) {
            if (type == EV_PRESS && mp_wlan()) {
                if (s) {
                    int v = slots + (right ? 1 : -1);
                    slots = v < P2P_PLAYERS_MIN ? P2P_PLAYERS_MIN : v > grid_max ? grid_max : v;
                } else {
                    fill_ai = !fill_ai;
                }
            }
            ev_swallow(c, host_event_fn);
            return;
        }
    }
    host_event_fn(c);
    if (!strcmp(name, "btnCreate") && type == EV_RELEASE)
        slots_sync();
}

static char host_msg[P2P_STATUS_MAX + 32];
static void (*lobby_update_fn)(CPU *);
static void lobby_update_hook(CPU *c)
{
    u32 self = c->r[0];
    lobby_update_fn(c);
    lobbyai_update(self);
    u32 pl = rd32(self + 4);
    if (!pl || !p2p_online || p2p_state(NULL) == P2P_IDLE)
        return;
    join_phase = JOIN_IDLE;
    code_copy_once();
    char status[P2P_STATUS_MAX];
    p2p_status(status, sizeof status);
    snprintf(host_msg, sizeof host_msg, "ONLINE: %s%s", status, code_copied ? " - copied" : "");
    static char shown[sizeof host_msg];
    static u32 shown_pl;
    static const char box[] = "LobbyMenu.ServerMessage", field[] = "LobbyMenu.ServerMessage.txtField";
    if (!swf_has(pl, field))
        return;
    if (strcmp(shown, host_msg) || shown_pl != pl) {
        snprintf(shown, sizeof shown, "%s", host_msg);
        shown_pl = pl;
        rt_call4(GT_FN_SWF_SET_TEXT, pl, GA((void *)field), GA(shown), 0);
    }
    rt_call3(GT_FN_SWF_SET_VISIBLE, pl, GA((void *)box), 1);
}

static void (*lobby_event_fn)(CPU *);
static void lobby_event_hook(CPU *c)
{
    u32 self = c->r[0], ev = c->r[1];
    if (rd32(ev + 8) == EV_PRESS && !strcmp(ev_name(ev), "btnStart") && lobbyai_start(self)) {
        ev_swallow(c, lobby_event_fn);
        return;
    }
    lobby_event_fn(c);
}

void lobby_init(void)
{
    int g = (int)rd32(GRID_MAX_ADDR);
    grid_max = g >= P2P_PLAYERS_MIN && g <= P2P_PLAYERS_MAX ? g : P2P_PLAYERS_MAX;
    slots = grid_max;
    const char *e = getenv("GT_FILL_AI");
    fill_ai = !(e && *e == '0');
    rt_log("[lobby] grid %d cars: Slots 2-%d, fill with AI %s\n", grid_max, grid_max, fill_ai ? "on" : "off");
    gt_hook_slot(JOIN_VT + GT_VT_UPDATE, JOIN_UPDATE_FN, &join_update_fn, join_update_hook, "lobby join_update_hook");
    gt_hook_slot(JOIN_VT + GT_VT_EVENT, JOIN_EVENT_FN, &join_event_fn, join_event_hook, "lobby join_event_hook");
    gt_hook_slot(HOST_VT + GT_VT_UPDATE, HOST_UPDATE_FN, &host_update_fn, host_update_hook, "lobby host_update_hook");
    gt_hook_slot(HOST_VT + GT_VT_EVENT, HOST_EVENT_FN, &host_event_fn, host_event_hook, "lobby host_event_hook");
    gt_hook_slot(LOBBY_VT + GT_VT_UPDATE, LOBBY_UPDATE_FN, &lobby_update_fn, lobby_update_hook, "lobby lobby_update_hook");
    gt_hook_slot(LOBBY_VT + GT_VT_EVENT, LOBBY_EVENT_FN, &lobby_event_fn, lobby_event_hook, "lobby lobby_event_hook");
    lobbyai_init();
    mpreward_init();
}
