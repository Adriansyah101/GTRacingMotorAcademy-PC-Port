#include <stdio.h>
#include <string.h>

#include "rt.h"
#include "features.h"
#include "game.h"

#define FINISH_SLOT       0x788cecu
#define FINISH_FN         0x27f164u
#define FN_COINS_TEXT     0x13c82cu
#define FN_SAVE_PROFILE   0x26b154u
#define FN_CHAR_TEXT      0x50bfb8u
#define G_MP_KIND         0x4390u
#define MP_KIND_BLUETOOTH 2
#define PRIZE_COINS_BT    0x2c0u
#define PRIZE_COINS_LAN   0x2d0u
#define RACE_LOCAL_CAR    0x15f0u
#define RACE_CAR_COUNT    0x15f4u
#define RACE_CARS         0x15f8u
#define CAR_RANK          0x2fcu
#define CAR_FINISHED      0x304u
#define CAR_RACE_TIME     0x4b8u
#define CHAR_VISIBLE      0xabu
#define CHAR_DEF          0xb0u
#define DEF_SCAN_FROM     0x8u
#define DEF_SCAN_TO       0x34u
#define TWIPS             20
#define BOX_LEFT          (-2 * TWIPS)
#define BOX_WIDTH_MIN     (200 * TWIPS)
#define BOX_WIDTH_MAX     (240 * TWIPS)
#define BOX_WIDTH         (360 * TWIPS)
#define PLACES            6
#define PERCENT           100
#define WIDE_UNITS        128
#define POPUP             "LowBarMenu.FinishLinePopup.files.Finished"

static const int coin_share[PLACES] = {100, 80, 65, 50, 40, 30};
static const int cash_prize[PLACES] = {6, 5, 4, 3, 2, 1};

static void (*finish_fn)(CPU *);
static u32 paid_race, paid_time;

int mpreward_coins(int base, int place, int mult)
{
    s64 n = (s64)base * coin_share[place - 1] * mult / PERCENT;
    return n < 0 ? 0 : n > 10000000 ? 10000000 : (int)n;
}

int mpreward_cash(int place) { return cash_prize[place - 1]; }

static int enabled(void)
{
    static int on = -1;
    if (on < 0) {
        on = rt_setting_int("GT_MULTIPLAYER_CASH", 1, 0, 1);
        rt_log("[prize] multiplayer races pay %s\n", on ? "coins and cash to every place" : "the winner only, as in the original");
    }
    return on;
}

static u32 local_car(u32 race)
{
    s32 n = race ? (s32)rd32(race + RACE_LOCAL_CAR) : -1;
    return n >= 0 && n < (s32)rd32(race + RACE_CAR_COUNT) ? rd32(race + RACE_CARS + (u32)n * 4) : 0;
}

static int base_coins(u32 g)
{
    u32 t = rd32(rd32(GT_LICENCES_SLOT)), rec = t ? rd32(t) : 0;
    s32 n = rec ? (s32)rd32(rec + (rd32(g + G_MP_KIND) == MP_KIND_BLUETOOTH ? PRIZE_COINS_BT : PRIZE_COINS_LAN)) : 0;
    return n > 0 && n <= 1000000 ? n : 0;
}

static u32 popup_part(u32 pl, u32 popup, const char *name)
{
    u32 ch = rt_call3(GT_FN_SWF_CHILD, pl, GA((void *)name), popup);
    if (ch)
        *(u8 *)GP(ch + CHAR_VISIBLE) = 1;
    return ch;
}

static void widen(u32 field)
{
    u32 def = rd32(field + CHAR_DEF);
    for (u32 at = def + DEF_SCAN_FROM; def && at < def + DEF_SCAN_TO; at += 4) {
        float *r = (float *)GP(at);
        if (r[0] == BOX_LEFT && r[2] == BOX_LEFT && r[1] > BOX_WIDTH_MIN && r[1] < BOX_WIDTH_MAX) {
            dev_log("[prize] text box at +0x%x widened\n", at - def);
            r[1] = BOX_WIDTH;
            return;
        }
    }
}

static size_t narrow(const u16 *w, size_t units, char *out, size_t n)
{
    size_t k = 0;
    for (size_t i = 0; i < units && w[i] && k + 5 < n; i++) {
        u32 c = w[i];
        if (c < 0x80) {
            out[k++] = (char)c;
        } else if (c < 0x800) {
            out[k++] = (char)(0xc0 | c >> 6);
            out[k++] = (char)(0x80 | (c & 0x3f));
        } else {
            out[k++] = (char)(0xe0 | (c >> 12 & 0xf));
            out[k++] = (char)(0x80 | (c >> 6 & 0x3f));
            out[k++] = (char)(0x80 | (c & 0x3f));
        }
    }
    out[k] = 0;
    return k;
}

static void show(u32 g, int coins, int cash)
{
    u16 wide[WIDE_UNITS];
    char text[WIDE_UNITS * 3 + 32];
    u32 pl = rd32(g + G_RACE_MENUS), popup = pl ? rt_call2(GT_FN_SWF_FIND, pl, GA((void *)POPUP)) : 0;
    u32 field = popup ? popup_part(pl, popup, "Texts.txtCr") : 0;
    if (!field)
        return;
    popup_part(pl, popup, "Texts.crbar");
    widen(field);
    u32 args[5] = {g, (u32)coins, GA(wide), 0, 1};
    memset(wide, 0, sizeof wide);
    rt_guest_call(rt_cpu(), FN_COINS_TEXT, 5, args);
    size_t n = narrow(wide, WIDE_UNITS, text, sizeof text - 32);
    snprintf(text + n, sizeof text - n, "   +%d Cash", cash);
    rt_call4(FN_CHAR_TEXT, pl, field, GA(text), 0);
    dev_log("[prize] popup: %s\n", text);
}

static void pay(u32 g, u32 race, u32 car)
{
    s32 place = (s32)rd32(car + CAR_RANK);
    u32 time = rd32(car + CAR_RACE_TIME);
    if (place < 1 || place > PLACES || (race == paid_race && time == paid_time))
        return;
    paid_race = race;
    paid_time = time;
    int won = place == 1 && *(u8 *)GP(car + CAR_FINISHED);
    int coins = mpreward_coins(base_coins(g), place, prize_factor()), cash = mpreward_cash(place);
    if (!won)
        rt_call2(GT_FN_ADD_COINS, gt_profile(), (u32)coins);
    rt_call2(GT_FN_ADD_CASH, gt_profile(), (u32)cash);
    show(g, coins, cash);
    rt_call2(FN_SAVE_PROFILE, gt_profile(), 0);
    rt_log("[prize] multiplayer place %d of %d: %d coins, %d cash\n", place, (int)rd32(race + RACE_CAR_COUNT), coins, cash);
}

static void finish_hook(CPU *c)
{
    finish_fn(c);
    u32 g = gt_game(), race = g ? rd32(g + G_RACE) : 0, car = local_car(race);
    if (car && rd32(g + G_ONLINE_REQ) && rd32(g + G_MP_KIND) && enabled())
        pay(g, race, car);
}

void mpreward_init(void)
{
    gt_hook_slot(FINISH_SLOT, FINISH_FN, &finish_fn, finish_hook, "mpreward finish_hook");
}
