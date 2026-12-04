#ifdef _WIN32
#include <winsock2.h>
#else
#include "compat_net.h"
#endif
#include <stdio.h>
#include <string.h>

#include "features.h"
#include "game.h"
#include "net.h"
#include "p2pnet.h"
#include "p2pui.h"

#define MGR_STATE 0x34
#define MGR_STATE_LOBBY 8
#define MGR_CONNECTED 0x54
#define MGR_LOCAL 0x74
#define MGR_FN_IS_HOST 0x24
#define MGR_FN_SEND 0x30
#define MGR_FN_USED 0x48
#define MGR_FN_SET_DATA 0x50
#define MGR_FN_STATUS 0x54
#define MGR_FN_DROP 0x78
#define MGR_FN_SET_CAP 0x9c
#define MGR_KIND_OFF 0x4390u
#define MP_KIND_WLAN 1

#define PEER_STRIDE 0x5cu
#define PEER_TIMEOUT 0x50ecu
#define PEER_DATA 0x50f4u
#define PEER_DATA_LEN 0x50f8u
#define PEER_TX 0x50fcu
#define PEER_RX 0x5100u
#define PEER_ACKED 0x5118u
#define PEER_NAME 0x511cu
#define PEER_STATUS 0x5140u
#define PEER_USED 0x5144u
#define PEER_SLOTS 16
#define PEER_NAME_MAX 0x20
#define NEVER_TIMES_OUT 0x7fffffffu
#define ACKED_ALL 0xffffffffu
#define NO_SOCKET 0xffffffffu
#define STATUS_WAITING 2
#define STATUS_READY 3

#define BLOB_SIZE 0x30
#define BLOB_CAR 0x20
#define BLOB_LOOK 0x24
#define BLOB_LOOK_MAX 9
#define BLOB_MARK 0x2d

#define G_RACERS 0x1174u
#define G_OPPONENTS 0x17ccu
#define G_TRACK 0x17bcu
#define G_CAR_CLASS 0x17b4u
#define RACER_STRIDE 0x84u
#define RACER_SLOTS 12
#define RACER_CAR 0x28
#define RACER_COLOUR 0x2c
#define RACER_LOOK 0x30
#define RACER_SKILL 0x5c
#define NO_CAR 0xffffffffu

#define FN_LOBBY_LIST 0x2183c8u
#define FN_LOBBY_START 0x1d47c8u
#define FN_PICK_CARS 0x172a7cu
#define FN_CAR_FIELD 0x2b689cu
#define CAR_FIELD_ID 0
#define FN_MSG_INIT 0x297e28u
#define FN_MSG_BYTE 0x297f74u
#define FN_MSG_BYTES 0x297ed8u
#define MSG_SIZE 0x2820
#define PICKER_RACE_G 0x5b0
#define LM_START_SHOWN 0x4ee

#define CAR_DATA 0x7a255cu
#define TRACK_DATA 0x7a2560u
#define TRACK_STRIDE 80
#define TRACK_SPECIAL 0xe
#define SKILL_STRIDE 20
#define SKILL_VALUE 0xa04

#define RACE_G 0x5b0
#define RACE_MGR 0x10acu
#define RACE_PEER_STRIDE 0x34u
#define RACE_PING_LEFT 0x10dcu
#define RACE_LOADED 0x10e0u
#define RACE_SETUP_IN 0x10e1u
#define RACE_CAR_COUNT 0x15f4u
#define RACE_CARS 0x15f8u
#define RACE_STATE 0x1d84u
#define RACE_STATE_COUNTDOWN 3
#define RACE_STATE_FINISHED 9
#define RACE_LOCAL_CAR 0x15f0u
#define RACE_TRACK 0x15e8u
#define RACE_ORDER 0x1658u
#define RACE_ROAD_ORDER 0x1688u
#define TRACK_LAPS 0x4c
#define CAR_RANK 0x2fc
#define CAR_ROAD_RANK 0x300
#define CAR_FINISHED 0x304
#define CAR_LAP 0x4a8
#define CAR_RACE_TIME 0x4b8
#define FN_RANK_CARS 0x160a48u
#define FN_MSG_INT 0x297f18u
#define MSG_STANDINGS 0x17

#define CAR_INIT_SLOT 0x783660u
#define CAR_INIT_FN 0x1929d8u
#define CAR_FLAG_REMOTE 0x200000u
#define CAR_FLAG_AI 0x400000u
#define CAR_GEAR_STEP 0x134
#define CAR_THROTTLE 0x2dc
#define CAR_BRAKE 0x2e0
#define CAR_POS 0x3f8
#define CAR_SPEED 0x414
#define CAR_HEADING 0x420
#define CAR_FLAGS 0x8d0
#define CAR_YAW_RATE 0x8d8
#define CAR_WHEEL 0x8e0
#define CAR_VELOCITY 0x994
#define CAR_GEAR 0xa3c
#define CAR_GEAR_NEXT 0xa40
#define CAR_GEAR_ASK 0xa44

#define NET_CTRL_SLOT 0x789664u
#define NET_CTRL_FN 0x29bc04u
#define CTRL_CAR 0x18
#define CTRL_WHEEL 0xa8
#define CTRL_THROTTLE 0xac
#define CTRL_BRAKE 0xb0
#define CTRL_PACKED 0xd0

#define MSG_SNAPSHOT 0x13
#define MSG_CONTROLS 0x14
#define SNAPSHOT_MS 500
#define CONTROLS_MS 100
#define GEAR_BIAS 2
#define GEAR_UNIT 65536
#define FLAGS_MASK 0xffffu

#define FILL_WAIT_MS 700
#define START_GUARD_MS 20000

static const u8 mark[3] = {0xa1, 0x7e, 0x5c};
static const char start_btn[] = "LobbyMenu.btnStart";

static u32 ai_mgr, ai_fd[PEER_SLOTS];
static int ai_count, race_seen;
static DWORD start_at, started_at;

static u32 mgr(void)
{
    u32 g = gt_game();
    return g && rd32(g + MGR_KIND_OFF) == MP_KIND_WLAN ? rd32(g + G_ONLINE_REQ) : 0;
}

static u32 mfn(u32 m, u32 slot) { return rd32(rd32(m) + slot); }

static int is_host(u32 m) { return m && (rt_call1(mfn(m, MGR_FN_IS_HOST), m) & 0xff); }

static u8 *peer(u32 m, int slot) { return (u8 *)GP(m + (u32)slot * PEER_STRIDE); }

static u32 *peer32(u32 m, int slot, u32 field) { return (u32 *)(void *)(peer(m, slot) + field); }

static int slot_used(u32 m, int slot) { return peer(m, slot)[PEER_USED] != 0; }

static int slot_is_ai(u32 m, int slot)
{
    if (!m || slot < 1 || slot >= PEER_SLOTS || !slot_used(m, slot))
        return 0;
    u32 data = *peer32(m, slot, PEER_DATA);
    return data && *peer32(m, slot, PEER_DATA_LEN) >= BLOB_SIZE &&
           !memcmp((const u8 *)GP(data) + BLOB_MARK, mark, sizeof mark);
}

static int humans(u32 m)
{
    int n = 0;
    for (int s = 0; s < PEER_SLOTS; s++)
        n += slot_used(m, s) && !slot_is_ai(m, s);
    return n;
}

static u32 racer(u32 g, int slot) { return g + G_RACERS + (u32)slot * RACER_STRIDE; }

static void ai_remove(const char *why)
{
    u32 m = mgr();
    start_at = started_at = 0;
    race_seen = 0;
    if (!ai_count)
        return;
    if (m && m == ai_mgr) {
        for (int s = 1; s < PEER_SLOTS; s++) {
            if (!ai_fd[s] || !slot_is_ai(m, s))
                continue;
            if (*peer32(m, s, PEER_RX) == ai_fd[s])
                net_close(ai_fd[s]);
            *peer32(m, s, PEER_TX) = NO_SOCKET;
            *peer32(m, s, PEER_RX) = NO_SOCKET;
            u32 connected = rd32(m + MGR_CONNECTED);
            rt_call2(mfn(m, MGR_FN_DROP), m, (u32)s);
            wr32(m + MGR_CONNECTED, connected);
        }
        rt_call2(mfn(m, MGR_FN_SET_CAP), m, (u32)(lobby_slots() - 1));
    }
    memset(ai_fd, 0, sizeof ai_fd);
    ai_mgr = 0;
    ai_count = 0;
    rt_log("[ai] the AI drivers left the lobby (%s)\n", why);
}

static void pick_cars(u32 g, int n, u32 *car, u8 (*look)[BLOB_LOOK_MAX])
{
    static u8 table[G_RACERS + RACER_SLOTS * RACER_STRIDE] __attribute__((aligned(8)));
    static u8 picker[PICKER_RACE_G + 8] __attribute__((aligned(8)));
    memcpy(table, GP(g), sizeof table);
    u32 fake = GA(table);
    wr32(racer(fake, 0) + RACER_CAR, rd32(racer(g, 0) + RACER_CAR));
    for (int s = 1; s < RACER_SLOTS; s++) {
        wr32(racer(fake, s) + RACER_CAR, NO_CAR);
        wr32(racer(fake, s) + RACER_COLOUR, NO_CAR);
    }
    wr32(GA(picker) + PICKER_RACE_G, fake);
    u32 opponents = rd32(g + G_OPPONENTS);
    wr32(g + G_OPPONENTS, (u32)n);
    rt_call1(FN_PICK_CARS, GA(picker));
    wr32(g + G_OPPONENTS, opponents);
    for (int i = 0; i < n; i++) {
        car[i] = rd32(racer(fake, i + 1) + RACER_CAR);
        memset(look[i], 0, BLOB_LOOK_MAX);
        memcpy(look[i], GP(racer(fake, i + 1) + RACER_LOOK), 6);
    }
}

static int ai_add(u32 m, int slot, int number, u32 car, const u8 *look)
{
    u32 fd = h_socket(2, 2, 17);
    if (fd == NO_SOCKET)
        return 0;
    static u8 blob[BLOB_SIZE] __attribute__((aligned(4)));
    memset(blob, 0, sizeof blob);
    snprintf((char *)blob, PEER_NAME_MAX, "AI %d", number);
    wr32(GA(blob) + BLOB_CAR, rt_call3(FN_CAR_FIELD, gt_car_table(), car, CAR_FIELD_ID));
    memcpy(blob + BLOB_LOOK, look, BLOB_LOOK_MAX);
    memcpy(blob + BLOB_MARK, mark, sizeof mark);
    u8 *p = peer(m, slot);
    ai_fd[slot] = fd;
    *peer32(m, slot, PEER_TX) = fd;
    *peer32(m, slot, PEER_RX) = fd;
    *peer32(m, slot, PEER_ACKED) = ACKED_ALL;
    *peer32(m, slot, PEER_STATUS) = STATUS_READY;
    memset(p + PEER_NAME, 0, PEER_NAME_MAX);
    snprintf((char *)p + PEER_NAME, PEER_NAME_MAX, "AI %d", number);
    p[PEER_USED] = 1;
    rt_call4(mfn(m, MGR_FN_SET_DATA), m, (u32)slot, GA(blob), BLOB_SIZE);
    *peer32(m, slot, PEER_TIMEOUT) = NEVER_TIMES_OUT;
    return 1;
}

static int ai_fill(u32 m)
{
    u32 g = gt_game();
    u32 car[PEER_SLOTS] = {0};
    u8 look[PEER_SLOTS][BLOB_LOOK_MAX];
    int free_slots[PEER_SLOTS], n = 0, want = lobby_slots() - humans(m);
    for (int s = 1; s < PEER_SLOTS && n < want; s++)
        if (!slot_used(m, s))
            free_slots[n++] = s;
    if (!n)
        return 0;
    pick_cars(g, n, car, look);
    ai_mgr = m;
    for (int i = 0; i < n; i++)
        if (ai_add(m, free_slots[i], i + 1, car[i], look[i]))
            ai_count++;
    rt_log("[ai] %d players and %d AI drivers on the grid\n", humans(m), ai_count);
    return ai_count;
}

int lobbyai_start(u32 menu)
{
    u32 m = mgr(), g = gt_game();
    if (start_at)
        return 1;
    if (!m || !g || !menu || !lobby_fill() || !is_host(m) || rd32(m + MGR_STATE) != MGR_STATE_LOBBY)
        return 0;
    if (ai_count)
        ai_remove("a new start");
    if (rd32(racer(g, (int)rd32(m + MGR_LOCAL)) + RACER_CAR) == NO_CAR)
        return 0;
    for (int s = 1; s < PEER_SLOTS; s++)
        if (slot_used(m, s) && rt_call2(mfn(m, MGR_FN_STATUS), m, (u32)s) == STATUS_WAITING)
            return 0;
    if (humans(m) >= lobby_slots() || !ai_fill(m))
        return 0;
    rt_call2(mfn(m, MGR_FN_SET_CAP), m, rd32(m + MGR_CONNECTED));
    start_at = GetTickCount() + FILL_WAIT_MS;
    if (!start_at)
        start_at = 1;
    return 1;
}

static void start_button(u32 menu, u32 pl, u32 m, u32 g)
{
    u8 *shown = (u8 *)GP(menu + LM_START_SHOWN);
    if (*shown || start_at || humans(m) != 1 || lobby_slots() < 2)
        return;
    if (rd32(racer(g, (int)rd32(m + MGR_LOCAL)) + RACER_CAR) == NO_CAR)
        return;
    *shown = 1;
    rt_call4(GT_FN_SWF_GOTO_LABEL, pl, GA((void *)start_btn), GA((void *)"Show"), 1);
    rt_call3(GT_FN_SWF_SET_VISIBLE, pl, GA((void *)start_btn), 1);
}

void lobbyai_update(u32 menu)
{
    u32 m = mgr(), g = gt_game(), pl = rd32(menu + 4);
    DWORD now = GetTickCount();
    if (!m || !g || !pl)
        return;
    int before = ai_count;
    if (ai_count && m != ai_mgr)
        ai_remove("a new lobby");
    if (started_at && ((race_seen && !rd32(g + G_RACE)) || now - started_at > START_GUARD_MS))
        ai_remove(race_seen ? "the race is over" : "the race did not start");
    if (before && !ai_count)
        rt_call1(FN_LOBBY_LIST, menu);
    if (!is_host(m) || rd32(m + MGR_STATE) != MGR_STATE_LOBBY)
        return;
    if (!start_at) {
        if (lobby_fill() && !started_at)
            start_button(menu, pl, m, g);
        return;
    }
    if ((int)(now - start_at) < 0)
        return;
    start_at = 0;
    for (int s = 1; s < PEER_SLOTS; s++)
        if (slot_used(m, s) && rt_call2(mfn(m, MGR_FN_STATUS), m, (u32)s) == STATUS_WAITING) {
            ai_remove("a player is not ready");
            rt_call1(FN_LOBBY_LIST, menu);
            return;
        }
    started_at = now ? now : 1;
    rt_call1(FN_LOBBY_LIST, menu);
    rt_call2(FN_LOBBY_START, menu, 0);
    rt_log("[ai] race start\n");
}

void lobbyai_setup_page(void)
{
    if (ai_count)
        ai_remove("the host setup page");
}

static int race_slot_is_ai(u32 m, u32 rec)
{
    u32 g = gt_game(), base = g + G_RACERS;
    if (!m || rec < base || rec >= base + RACER_SLOTS * RACER_STRIDE)
        return 0;
    int slot = (int)((rec - base) / RACER_STRIDE);
    return slot_is_ai(m, slot) ? slot : 0;
}

static u32 ai_skill(u32 g, int slot)
{
    u32 tracks = rd32(rd32(TRACK_DATA));
    int special = *(const u8 *)GP(tracks + rd32(g + G_TRACK) * TRACK_STRIDE + TRACK_SPECIAL);
    u32 row = special ? 0x39u : (slot & 3) == 3 ? 7u : slot & 1 ? 0x12u : 0x13u;
    return rd32(rd32(CAR_DATA) + row * SKILL_STRIDE + SKILL_VALUE);
}

static void (*car_init_fn)(CPU *);
static void car_init_hook(CPU *c)
{
    u32 m = mgr();
    if (m && c->r[2] == CAR_FLAG_REMOTE) {
        u32 rec = rd32(c->r[1]), g = gt_game();
        int slot = race_slot_is_ai(m, rec);
        if (slot) {
            if (rd32(rec + RACER_CAR) == NO_CAR)
                wr32(rec + RACER_CAR, rd32(racer(g, (int)rd32(m + MGR_LOCAL)) + RACER_CAR));
            int host = is_host(m);
            if (host)
                wr32(rec + RACER_SKILL, ai_skill(g, slot));
            c->r[2] = host ? CAR_FLAG_AI : CAR_FLAG_REMOTE | CAR_FLAG_AI;
        }
    }
    car_init_fn(c);
}

static void mark_ready(u32 race, u32 m)
{
    for (int s = 1; s < RACER_SLOTS; s++) {
        if (!slot_is_ai(m, s))
            continue;
        u32 at = race + (u32)s * RACE_PEER_STRIDE;
        *(u8 *)GP(at + RACE_LOADED) = 1;
        *(u8 *)GP(at + RACE_SETUP_IN) = 1;
        wr32(at + RACE_PING_LEFT, 0);
    }
}

static u32 race_car(u32 race, int slot)
{
    return (u32)slot < rd32(race + RACE_CAR_COUNT) ? rd32(race + RACE_CARS + (u32)slot * 4) : 0;
}

static void race_send(u32 m, int type, int slot, const void *data, u32 n)
{
    static u8 msg[MSG_SIZE] __attribute__((aligned(8)));
    static u8 body[0x40] __attribute__((aligned(8)));
    memcpy(body, data, n);
    rt_call2(FN_MSG_INIT, GA(msg), 1);
    rt_call2(FN_MSG_BYTE, GA(msg), (u32)type);
    rt_call2(FN_MSG_BYTE, GA(msg), (u32)slot);
    rt_call3(FN_MSG_BYTES, GA(msg), GA(body), n);
    rt_call2(mfn(m, MGR_FN_SEND), m, GA(msg));
}

static void send_snapshot(u32 m, int slot, u32 car)
{
    u32 d[8];
    for (u32 i = 0; i < 3; i++) {
        d[i] = rd32(car + CAR_POS + i * 4);
        d[3 + i] = rd32(car + CAR_VELOCITY + i * 4);
    }
    d[6] = rd32(car + CAR_HEADING);
    d[7] = rd32(car + CAR_YAW_RATE);
    race_send(m, MSG_SNAPSHOT, slot, d, sizeof d);
}

static void send_controls(u32 m, int slot, u32 car)
{
    u32 d[9] = {0};
    d[2] = rd32(car + CAR_WHEEL);
    d[3] = rd32(car + CAR_THROTTLE);
    d[4] = rd32(car + CAR_BRAKE);
    float packed = (float)(((int)rd32(car + CAR_GEAR) + GEAR_BIAS) * GEAR_UNIT + (int)(rd32(car + CAR_FLAGS) & FLAGS_MASK));
    memcpy(&d[7], &packed, sizeof packed);
    d[8] = rd32(car + CAR_SPEED);
    race_send(m, MSG_CONTROLS, slot, d, sizeof d);
}

static void send_cars(u32 race, u32 m)
{
    static DWORD snap_at[RACER_SLOTS], ctl_at[RACER_SLOTS];
    DWORD now = GetTickCount();
    for (int s = 1; s < RACER_SLOTS; s++) {
        u32 car = slot_is_ai(m, s) ? race_car(race, s) : 0;
        if (!car)
            continue;
        if (now - snap_at[s] >= SNAPSHOT_MS) {
            snap_at[s] = now;
            send_snapshot(m, s, car);
        }
        if (now - ctl_at[s] >= CONTROLS_MS) {
            ctl_at[s] = now;
            send_controls(m, s, car);
        }
    }
}

static void send_standings(u32 race, u32 m)
{
    static u8 msg[MSG_SIZE] __attribute__((aligned(8)));
    u32 to = GA(msg), n = rd32(race + RACE_CAR_COUNT);
    rt_call2(FN_MSG_INIT, to, 0);
    rt_call2(FN_MSG_BYTE, to, MSG_STANDINGS);
    for (u32 k = 0; k < n && k < RACER_SLOTS; k++) {
        u32 car = race_car(race, (int)k);
        int done = car && *(const u8 *)GP(car + CAR_FINISHED);
        rt_call2(FN_MSG_BYTE, to, (u32)done);
        if (!done)
            continue;
        rt_call2(FN_MSG_INT, to, rd32(car + CAR_RACE_TIME));
        rt_call2(FN_MSG_BYTE, to, rd32(car + CAR_RANK) & 0xff);
        rt_call2(FN_MSG_BYTE, to, rd32(car + CAR_ROAD_RANK) & 0xff);
        rt_call2(FN_MSG_BYTE, to, rd32(race + RACE_ORDER + k * 4) & 0xff);
        rt_call2(FN_MSG_BYTE, to, rd32(race + RACE_ROAD_ORDER + k * 4) & 0xff);
    }
    rt_call2(mfn(m, MGR_FN_SEND), m, to);
}

static void finish_cars(u32 race, u32 m)
{
    u32 track = rd32(race + RACE_TRACK);
    int fresh = 0;
    for (int s = 1; track && s < RACER_SLOTS; s++) {
        u32 car = slot_is_ai(m, s) ? race_car(race, s) : 0;
        if (!car || *(u8 *)GP(car + CAR_FINISHED) || (int)rd32(car + CAR_LAP) <= (int)rd32(track + TRACK_LAPS))
            continue;
        *(u8 *)GP(car + CAR_FINISHED) = 1;
        fresh = 1;
        rt_log("[ai] an AI driver finished in %u ms\n", rd32(car + CAR_RACE_TIME));
    }
    if (!fresh)
        return;
    rt_call1(FN_RANK_CARS, race);
    if (humans(m) > 1)
        send_standings(race, m);
}

static void keep_own_finish(u32 race)
{
    static u32 done_race;
    int n = (int)rd32(race + RACE_LOCAL_CAR);
    u32 car = n >= 0 ? race_car(race, n) : 0;
    if (!car || rd32(race + RACE_STATE) < RACE_STATE_FINISHED) {
        done_race = 0;
        return;
    }
    u8 *done = GP(car + CAR_FINISHED);
    if (*done)
        done_race = race;
    else if (done_race == race)
        *done = 1;
}

void __real_F_170bbc(CPU *c);
void __wrap_F_170bbc(CPU *c)
{
    u32 race = c->r[0], m = rd32(race + RACE_MGR);
    int ours = m && m == ai_mgr && ai_count;
    if (ours) {
        race_seen = 1;
        mark_ready(race, m);
    }
    __real_F_170bbc(c);
    if (m && !ours && mgr() == m)
        keep_own_finish(race);
    if (!ours || rd32(race + RACE_STATE) < RACE_STATE_COUNTDOWN)
        return;
    finish_cars(race, m);
    if (humans(m) > 1)
        send_cars(race, m);
}

static int car_is_ai(u32 m, u32 car)
{
    u32 g = gt_game(), race = g ? rd32(g + G_RACE) : 0;
    if (!race)
        return 0;
    for (int s = 1; s < RACER_SLOTS; s++)
        if (race_car(race, s) == car)
            return slot_is_ai(m, s);
    return 0;
}

static void (*net_ctrl_fn)(CPU *);
static void net_ctrl_hook(CPU *c)
{
    u32 ctrl = c->r[0], m = mgr(), car = rd32(ctrl + CTRL_CAR);
    if (!m || !car || !car_is_ai(m, car)) {
        net_ctrl_fn(c);
        return;
    }
    u32 gear_ask = rd32(car + CAR_GEAR_ASK);
    net_ctrl_fn(c);
    float packed;
    u32 raw = rd32(ctrl + CTRL_PACKED);
    memcpy(&packed, &raw, sizeof packed);
    int v = packed >= 0 && packed < 16 * GEAR_UNIT ? (int)packed : 0;
    wr32(car + CAR_WHEEL, rd32(ctrl + CTRL_WHEEL));
    wr32(car + CAR_THROTTLE, rd32(ctrl + CTRL_THROTTLE));
    wr32(car + CAR_BRAKE, rd32(ctrl + CTRL_BRAKE));
    wr32(car + CAR_FLAGS, (u32)v & FLAGS_MASK);
    wr32(car + CAR_GEAR_ASK, gear_ask);
    int want = v / GEAR_UNIT - GEAR_BIAS, gear = (int)rd32(car + CAR_GEAR);
    if (v && !gear_ask && gear == (int)rd32(car + CAR_GEAR_NEXT) && want != gear) {
        u32 step = rd32(car + CAR_GEAR_STEP);
        wr32(car + CAR_GEAR_ASK, want > gear ? step : 0u - step);
    }
}

void lobbyai_init(void)
{
    gt_hook_slot(CAR_INIT_SLOT, CAR_INIT_FN, &car_init_fn, car_init_hook, "lobbyai car_init_hook");
    gt_hook_slot(NET_CTRL_SLOT, NET_CTRL_FN, &net_ctrl_fn, net_ctrl_hook, "lobbyai net_ctrl_hook");
}
