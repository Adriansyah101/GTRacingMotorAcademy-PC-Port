#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include "compat_net.h"
#endif
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rt.h"
#include "http.h"
#include "p2pnet.h"
#include "portmap.h"

#define VIP_NET 0x0afefe00u
#define VIP_MASK 0xffffff00u
#define VIP_BROADCAST 0x0afefeffu
#define LIMITED_BROADCAST 0xffffffffu
#define LOOPBACK_IP 0x7f000001u
#define OCTET_MASK 0xffu

#define TUN_M0 'G'
#define TUN_M1 'T'
#define TUN_VERSION 3
#define TUN_HDR 12
#define TUN_KIND 3
#define TUN_KEY 4
#define TUN_SPORT 8
#define TUN_DPORT 10
enum { TUN_PUNCH = 1, TUN_ACK, TUN_KEEP, TUN_DATA, TUN_BYE, TUN_BOARD };

#define PACKET_MAX 4096
#define QUEUE_MAX 256
#define POLL_MS 20
#define PUNCH_EVERY_MS 100
#define PUNCH_TIMEOUT_MS 20000
#define KEEP_EVERY_MS 2000
#define PEER_SILENT_MS 30000
#define HEARTBEAT_MS 20000
#define HEARTBEAT_EMPTY_MS 8000
#define GUEST_PUNCH_MS (HEARTBEAT_MS + PUNCH_TIMEOUT_MS)
#define RESTUN_MS 20000
#define MAP_WAIT_MS 3000
#define JOIN_TRIES 10
#define JOIN_RETRY_MS 1000
#define HTTP_TIMEOUT_MS 8000
#define CLOSE_TIMEOUT_MS 2000
#define HTTP_BODY_MAX 8192
#define STUN_TRIES 3
#define STUN_WAIT_MS 600
#define WAIT_SLICE_MS 20
#define MISSES_MAX 3
#define TUN_PORT_DEFAULT 28200

#define STUN_HDR 20
#define STUN_BINDING_REQ 0x0001
#define STUN_BINDING_OK 0x0101
#define STUN_COOKIE 0x2112a442u
#define STUN_ATTR_MAPPED 0x0001
#define STUN_ATTR_XOR 0x0020
#define STUN_ATTR_XOR_OLD 0x8020
#define STUN_FAMILY_V4 0x01
#define STUN_TXID 12
#define STUN_PORT_DEFAULT "3478"

#define FNV_BASIS 0x811c9dc5u
#define FNV_PRIME 0x01000193u

#define ROUTE_LIST "/rooms"
#define ROUTE_HOST "/rooms/host"
#define ROUTE_HEARTBEAT "/rooms/heartbeat"
#define ROUTE_JOIN "/rooms/join"
#define ROUTE_CLOSE "/rooms/close"
#define USER_AGENT "GTRacing-PC-Port"
#define DEFAULT_NAME "Player"

static const struct { const char *host; const char *port; } stun_servers[] = {
    {"stun.l.google.com", "19302"},
    {"stun.cloudflare.com", "3478"},
};
#define NSTUN (sizeof stun_servers / sizeof *stun_servers)

typedef struct {
    int used, locked, ncand, known;
    uint32_t cand_ip[2];
    uint16_t cand_port[2];
    uint32_t ip;
    uint16_t port;
    DWORD since, last_rx, last_keep, last_punch;
} peer;

typedef struct {
    int kind, peer;
    uint16_t dport, sport;
    uint32_t src;
    int len;
    uint8_t *data;
} packet;

enum { PEER_NEW, PEER_ASKED, PEER_COUNTED };
enum { MAP_NONE, MAP_BUSY, MAP_OK, MAP_FAILED };

static CRITICAL_SECTION g_lock;
static INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;
static SOCKET g_tun = INVALID_SOCKET;
static uint16_t g_tun_port;
static HANDLE g_tun_thread;
static volatile LONG g_gen;
static volatile int g_state = P2P_IDLE, g_err, g_hosting, g_private, g_active;
static volatile int g_max_players = P2P_PLAYERS_MAX;
static volatile LONG g_lobby_pending;
static uint32_t g_key;
static char g_closed_id[P2P_ID_LEN + 1], g_room_id[P2P_ID_LEN + 1], g_code[P2P_CODE_MAX + 1], g_token[40];
static char g_host_name[P2P_NAME_MAX + 1], g_name[P2P_NAME_MAX + 1];
static peer g_peers[P2P_PEERS_MAX];
static packet g_queue[QUEUE_MAX];
static int g_qhead, g_qcount;
static uint8_t g_stun_tx[STUN_TXID];
static volatile int g_stun_wait, g_stun_done;
static uint32_t g_stun_ip;
static uint16_t g_stun_port;
static volatile int g_nat = P2P_NAT_UNKNOWN, g_cgnat;
static volatile LONG g_map = MAP_NONE;
static uint32_t g_map_ip;
static uint16_t g_map_port;
static p2p_room g_rooms[P2P_ROOMS_MAX];
static int g_nrooms;
static volatile int g_list_state = P2P_LIST_IDLE;
static volatile LONG g_list_busy;
static uint32_t g_rng;

static BOOL CALLBACK init_once(INIT_ONCE *o, void *p, void **c)
{
    (void)o, (void)p, (void)c;
    InitializeCriticalSection(&g_lock);
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    g_rng = (uint32_t)t.QuadPart ^ (uint32_t)GetTickCount() ^ (uint32_t)(uintptr_t)&t;
    return TRUE;
}
static void once(void) { InitOnceExecuteOnce(&g_once, init_once, NULL, NULL); }

static uint32_t rnd(void)
{
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    g_rng ^= (uint32_t)t.QuadPart;
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 17;
    g_rng ^= g_rng << 5;
    return g_rng;
}

int p2p_net_startup(void)
{
#ifdef _WIN32
    static int done, ok;
    if (!done) {
        WSADATA w;
        ok = !WSAStartup(MAKEWORD(2, 2), &w);
        done = 1;
    }
    return ok;
#else
    return 1;
#endif
}

int p2p_enabled(void)
{
    const char *e = getenv("GT_MULTIPLAYER");
    if (!e || !*e)
        e = getenv("GT_LAN_MULTIPLAYER");
    return !(e && *e == '0');
}

static int name_char_ok(int c) { return c >= 0x20 && c < 0x7f && !strchr("<>&\"\\", c); }

static void name_clean(char *out, size_t n, const char *s)
{
    size_t k = 0;
    while (s && *s == ' ')
        s++;
    for (; s && *s && k + 1 < n && k < P2P_NAME_MAX; s++)
        if (name_char_ok((unsigned char)*s))
            out[k++] = *s;
    while (k && out[k - 1] == ' ')
        k--;
    out[k] = 0;
}

void p2p_set_player_name(const char *name)
{
    once();
    EnterCriticalSection(&g_lock);
    name_clean(g_name, sizeof g_name, name);
    LeaveCriticalSection(&g_lock);
}

void p2p_player_name(char *out, size_t n)
{
    once();
    EnterCriticalSection(&g_lock);
    snprintf(out, n, "%s", g_name);
    LeaveCriticalSection(&g_lock);
    if (!out[0])
        name_clean(out, n, getenv("GT_PLAYER_NAME"));
    if (!out[0])
        snprintf(out, n, "%s", DEFAULT_NAME);
}

static void lobby_url(char *out, size_t n)
{
    const char *e = getenv("GT_LOBBY_URL");
    snprintf(out, n, "%s", e ? e : "");
    size_t k = strlen(out);
    while (k && (out[k - 1] == '/' || out[k - 1] == ' '))
        out[--k] = 0;
    if (k >= strlen(ROUTE_LIST) && !strcmp(out + k - strlen(ROUTE_LIST), ROUTE_LIST))
        out[k - strlen(ROUTE_LIST)] = 0;
}

static void ip_text(uint32_t be, char *out, size_t n)
{
    const uint8_t *b = (const uint8_t *)&be;
    snprintf(out, n, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
}

static int ip_parse(const char *s, uint32_t *be)
{
    unsigned a[4];
    int used = 0;
    if (sscanf(s, "%u.%u.%u.%u%n", &a[0], &a[1], &a[2], &a[3], &used) != 4 || s[used])
        return 0;
    for (int i = 0; i < 4; i++)
        if (a[i] > OCTET_MASK)
            return 0;
    uint8_t b[4] = {(uint8_t)a[0], (uint8_t)a[1], (uint8_t)a[2], (uint8_t)a[3]};
    memcpy(be, b, 4);
    return 1;
}

static uint32_t fnv(const char *s)
{
    uint32_t h = FNV_BASIS;
    for (; *s; s++)
        h = (h ^ (uint8_t)*s) * FNV_PRIME;
    return h ? h : 1;
}

static int stale(LONG gen) { return gen != g_gen; }

static void set_state(LONG gen, int st)
{
    EnterCriticalSection(&g_lock);
    if (!stale(gen))
        g_state = st;
    LeaveCriticalSection(&g_lock);
}

int p2p_stun_encode(uint8_t *out, const uint8_t txid[STUN_TXID])
{
    out[0] = STUN_BINDING_REQ >> 8;
    out[1] = STUN_BINDING_REQ & OCTET_MASK;
    out[2] = out[3] = 0;
    out[4] = STUN_COOKIE >> 24;
    out[5] = (STUN_COOKIE >> 16) & OCTET_MASK;
    out[6] = (STUN_COOKIE >> 8) & OCTET_MASK;
    out[7] = STUN_COOKIE & OCTET_MASK;
    memcpy(out + 8, txid, STUN_TXID);
    return STUN_HDR;
}

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }

int p2p_stun_decode(const uint8_t *p, int n, const uint8_t txid[STUN_TXID], uint32_t *ip_be, uint16_t *port_be)
{
    if (n < STUN_HDR || be16(p) != STUN_BINDING_OK || be32(p + 4) != STUN_COOKIE || memcmp(p + 8, txid, STUN_TXID))
        return 0;
    int len = be16(p + 2);
    if (len + STUN_HDR > n)
        return 0;
    int found = 0;
    const uint8_t *a = p + STUN_HDR, *end = p + STUN_HDR + len;
    while (a + 4 <= end) {
        int type = be16(a), alen = be16(a + 2);
        const uint8_t *v = a + 4;
        if (v + alen > end)
            break;
        if (alen >= 8 && v[1] == STUN_FAMILY_V4) {
            uint16_t port = be16(v + 2);
            uint32_t ip = be32(v + 4);
            if (type == STUN_ATTR_XOR || type == STUN_ATTR_XOR_OLD) {
                port ^= (uint16_t)(STUN_COOKIE >> 16);
                ip ^= STUN_COOKIE;
                found = 2;
            } else if (type == STUN_ATTR_MAPPED && found < 2) {
                found = 1;
            } else {
                a = v + ((alen + 3) & ~3);
                continue;
            }
            *ip_be = htonl(ip);
            *port_be = htons(port);
            if (found == 2)
                return 1;
        }
        a = v + ((alen + 3) & ~3);
    }
    return found;
}

static void tun_header(uint8_t *b, int kind, uint16_t sport, uint16_t dport)
{
    b[0] = TUN_M0;
    b[1] = TUN_M1;
    b[2] = TUN_VERSION;
    b[TUN_KIND] = (uint8_t)kind;
    uint32_t k = htonl(g_key);
    memcpy(b + TUN_KEY, &k, 4);
    memcpy(b + TUN_SPORT, &sport, 2);
    memcpy(b + TUN_DPORT, &dport, 2);
}

static void tun_to(uint32_t ip, uint16_t port, const void *p, int n)
{
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = ip;
    a.sin_port = port;
    sendto(g_tun, (const char *)p, n, 0, (struct sockaddr *)&a, sizeof a);
}

static void tun_ctl(uint32_t ip, uint16_t port, int kind)
{
    uint8_t b[TUN_HDR];
    tun_header(b, kind, 0, 0);
    tun_to(ip, port, b, sizeof b);
}

static int peer_free_slot(void)
{
    for (int i = 0; i < P2P_PEERS_MAX; i++)
        if (!g_peers[i].used)
            return i;
    return -1;
}

static int peer_by_addr(uint32_t ip, uint16_t port)
{
    for (int i = 0; i < P2P_PEERS_MAX; i++) {
        peer *q = &g_peers[i];
        if (!q->used)
            continue;
        if (q->locked && q->ip == ip && q->port == port)
            return i;
        for (int c = 0; c < q->ncand; c++)
            if (q->cand_ip[c] == ip && q->cand_port[c] == port)
                return i;
    }
    return -1;
}

static int used_peers(void)
{
    int n = 0;
    for (int i = 0; i < P2P_PEERS_MAX; i++)
        n += g_peers[i].used;
    return n;
}

static int counted_peers(void)
{
    int n = 0;
    for (int i = 0; i < P2P_PEERS_MAX; i++)
        n += g_peers[i].used && g_peers[i].known == PEER_COUNTED;
    return n;
}

static int locked_peers(void)
{
    int n = 0;
    for (int i = 0; i < P2P_PEERS_MAX; i++)
        n += g_peers[i].used && g_peers[i].locked;
    return n;
}

static void peers_known(int was, int now)
{
    for (int i = 0; i < P2P_PEERS_MAX; i++)
        if (g_peers[i].used && g_peers[i].known == was)
            g_peers[i].known = now;
}

static int room_has_space(void) { return 1 + used_peers() < g_max_players; }

static int peer_add(uint32_t pub_ip, uint16_t pub_port, uint32_t lan_ip, uint16_t lan_port)
{
    int i = peer_by_addr(pub_ip, pub_port);
    if (i < 0 && lan_ip && lan_port)
        i = peer_by_addr(lan_ip, lan_port);
    if (i >= 0)
        return i;
    i = peer_free_slot();
    if (i < 0)
        return -1;
    peer *q = &g_peers[i];
    memset(q, 0, sizeof *q);
    q->used = 1;
    q->cand_ip[q->ncand] = pub_ip;
    q->cand_port[q->ncand++] = pub_port;
    if (lan_ip && lan_port && (lan_ip != pub_ip || lan_port != pub_port)) {
        q->cand_ip[q->ncand] = lan_ip;
        q->cand_port[q->ncand++] = lan_port;
    }
    q->since = q->last_rx = GetTickCount();
    rt_log("[p2p] player %d: punching %d address%s\n", i + 1, q->ncand, q->ncand > 1 ? "es (public, LAN)" : "");
    return i;
}

static void peer_lock(int i, uint32_t ip, uint16_t port, const char *how)
{
    peer *q = &g_peers[i];
    if (q->locked && q->ip == ip && q->port == port)
        return;
    int lan = (q->ncand > 1 && q->cand_ip[1] == ip && q->cand_port[1] == port) || !portmap_addr_public(ip);
    q->locked = 1;
    q->ip = ip;
    q->port = port;
    q->last_rx = GetTickCount();
    for (int j = 0; j < P2P_PEERS_MAX; j++) {
        peer *o = &g_peers[j];
        if (j == i || !o->used || o->locked)
            continue;
        for (int c = 0; c < o->ncand; c++)
            if (o->cand_ip[c] == ip && o->cand_port[c] == port)
                o->used = 0;
    }
    rt_log("[p2p] player %d connected (%s address, %s) in %u ms: 10.254.254.%d to the game\n", i + 1,
           lan ? "LAN" : "public", how, (unsigned)(q->last_rx - q->since), i + 1);
}

static int peer_unknown(uint32_t ip)
{
    int best = -1;
    for (int i = 0; i < P2P_PEERS_MAX; i++) {
        peer *q = &g_peers[i];
        if (!q->used || q->locked)
            continue;
        if (best < 0)
            best = i;
        for (int c = 0; c < q->ncand; c++)
            if (q->cand_ip[c] == ip)
                return i;
    }
    return best;
}

static void queue_put(int kind, int who, uint16_t dport, uint32_t src, uint16_t sport, const uint8_t *p, int n)
{
    if (g_qcount == QUEUE_MAX) {
        free(g_queue[g_qhead].data);
        g_qhead = (g_qhead + 1) % QUEUE_MAX;
        g_qcount--;
    }
    packet *k = &g_queue[(g_qhead + g_qcount) % QUEUE_MAX];
    k->data = malloc(n ? (size_t)n : 1);
    if (!k->data)
        return;
    memcpy(k->data, p, (size_t)n);
    k->kind = kind;
    k->peer = who;
    k->len = n;
    k->dport = dport;
    k->sport = sport;
    k->src = src;
    g_qcount++;
}

static void queue_clear(void)
{
    for (int i = 0; i < g_qcount; i++)
        free(g_queue[(g_qhead + i) % QUEUE_MAX].data);
    g_qhead = g_qcount = 0;
}

static void queue_take(int at)
{
    free(g_queue[at].data);
    if (at == g_qhead) {
        g_qhead = (g_qhead + 1) % QUEUE_MAX;
        g_qcount--;
        return;
    }
    for (int j = (at - g_qhead + QUEUE_MAX) % QUEUE_MAX; j + 1 < g_qcount; j++)
        g_queue[(g_qhead + j) % QUEUE_MAX] = g_queue[(g_qhead + j + 1) % QUEUE_MAX];
    g_qcount--;
}

static uint32_t vip_of(int i) { return htonl(VIP_NET + (uint32_t)i + 1); }

static void tun_packet(const uint8_t *b, int n, uint32_t ip, uint16_t port)
{
    if (g_stun_wait && n >= STUN_HDR && !(b[0] & 0xc0)) {
        uint32_t mip;
        uint16_t mport;
        if (p2p_stun_decode(b, n, g_stun_tx, &mip, &mport)) {
            g_stun_ip = mip;
            g_stun_port = mport;
            g_stun_done = 1;
            g_stun_wait = 0;
        }
        return;
    }
    if (n < TUN_HDR || b[0] != TUN_M0 || b[1] != TUN_M1 || b[2] != TUN_VERSION || !g_active)
        return;
    uint32_t k;
    memcpy(&k, b + TUN_KEY, 4);
    if (ntohl(k) != g_key)
        return;
    int kind = b[TUN_KIND], i = peer_by_addr(ip, port);
    if (kind == TUN_PUNCH || kind == TUN_ACK) {
        if (i < 0 && g_hosting) {
            i = peer_unknown(ip);
            if (i < 0 && room_has_space())
                i = peer_add(ip, port, 0, 0);
        }
        if (i < 0 && !g_hosting)
            i = peer_unknown(ip);
        if (i < 0)
            return;
        if (kind == TUN_PUNCH)
            tun_ctl(ip, port, TUN_ACK);
        peer_lock(i, ip, port, kind == TUN_PUNCH ? "its punch" : "our punch answered");
        if (!g_hosting && g_state == P2P_PUNCHING)
            g_state = P2P_CONNECTED;
        return;
    }
    if (i < 0 || !g_peers[i].locked || g_peers[i].ip != ip || g_peers[i].port != port)
        return;
    g_peers[i].last_rx = GetTickCount();
    if (kind == TUN_DATA || kind == TUN_BOARD) {
        uint16_t sport, dport;
        memcpy(&sport, b + TUN_SPORT, 2);
        memcpy(&dport, b + TUN_DPORT, 2);
        queue_put(kind == TUN_DATA ? P2P_RX_DATA : P2P_RX_BOARD, i, dport, vip_of(i), sport, b + TUN_HDR, n - TUN_HDR);
    } else if (kind == TUN_BYE) {
        rt_log("[p2p] player %d left\n", i + 1);
        g_peers[i].used = 0;
        if (!g_hosting) {
            g_state = P2P_FAILED;
            g_err = P2P_ERR_LOST;
        }
    }
}

static void tun_timers(void)
{
    DWORD now = GetTickCount(), limit = g_hosting ? PUNCH_TIMEOUT_MS : GUEST_PUNCH_MS;
    for (int i = 0; i < P2P_PEERS_MAX; i++) {
        peer *q = &g_peers[i];
        if (!q->used)
            continue;
        if (!q->locked) {
            if (now - q->since > limit) {
                rt_log("[p2p] player %d: no answer to the punches in %u s (NAT: %s%s)\n", i + 1, (unsigned)(limit / 1000),
                       g_nat == P2P_NAT_SYMMETRIC ? "symmetric here" : g_nat == P2P_NAT_CONE ? "cone here" : "unknown",
                       g_cgnat ? ", carrier-grade NAT here" : "");
                q->used = 0;
                if (!g_hosting && g_state == P2P_PUNCHING) {
                    g_state = P2P_FAILED;
                    g_err = P2P_ERR_PUNCH;
                }
                continue;
            }
            if (now - q->last_punch >= PUNCH_EVERY_MS) {
                q->last_punch = now;
                for (int c = 0; c < q->ncand; c++)
                    tun_ctl(q->cand_ip[c], q->cand_port[c], TUN_PUNCH);
            }
            continue;
        }
        if (now - q->last_rx > PEER_SILENT_MS) {
            rt_log("[p2p] player %d silent for %d s, dropped\n", i + 1, PEER_SILENT_MS / 1000);
            q->used = 0;
            if (!g_hosting) {
                g_state = P2P_FAILED;
                g_err = P2P_ERR_LOST;
            }
            continue;
        }
        if (now - q->last_keep >= KEEP_EVERY_MS) {
            q->last_keep = now;
            tun_ctl(q->ip, q->port, TUN_KEEP);
        }
    }
}

static DWORD WINAPI tun_main(void *arg)
{
    (void)arg;
    static uint8_t buf[PACKET_MAX + TUN_HDR];
    for (;;) {
        fd_set r;
        FD_ZERO(&r);
        FD_SET(g_tun, &r);
        struct timeval tv = {0, POLL_MS * 1000};
        int k = select((int)g_tun + 1, &r, NULL, NULL, &tv);
        EnterCriticalSection(&g_lock);
        while (k > 0) {
            struct sockaddr_in from;
            int fl = sizeof from;
            int n = recvfrom(g_tun, (char *)buf, sizeof buf, 0, (struct sockaddr *)&from, &fl);
            if (n < 0) {
#ifdef _WIN32
                if (WSAGetLastError() == WSAECONNRESET || WSAGetLastError() == WSAEMSGSIZE)
                    continue;
#endif
                break;
            }
            tun_packet(buf, n, from.sin_addr.s_addr, from.sin_port);
        }
        if (g_active)
            tun_timers();
        LeaveCriticalSection(&g_lock);
    }
    return 0;
}

static int portmap_allowed(void)
{
    const char *e = dev_getenv("GT_PORTMAP"), *s = dev_getenv("GT_STUN_SERVER");
    return !(e && *e == '0') && !(s && *s);
}

static DWORD WINAPI map_main(void *arg)
{
    (void)arg;
    uint32_t ip;
    uint16_t port;
    int ok = portmap_open(ntohs(g_tun_port), &ip, &port);
    EnterCriticalSection(&g_lock);
    if (ok) {
        g_map_ip = ip;
        g_map_port = htons(port);
    }
    g_map = ok ? MAP_OK : MAP_FAILED;
    LeaveCriticalSection(&g_lock);
    if (ok && !portmap_addr_public(ip)) {
        g_cgnat = 1;
        rt_log("[p2p] NAT: the router's outside address is not public (carrier-grade NAT or a second router): "
               "its port mapping cannot help\n");
    } else if (!ok)
        rt_log("[p2p] port mapping: none (UPnP and NAT-PMP off or not answering); punching only\n");
    return 0;
}

static int tun_bind(SOCKET s, uint16_t port)
{
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    return !bind(s, (struct sockaddr *)&a, sizeof a);
}

static int tun_open(void)
{
    if (g_tun != INVALID_SOCKET)
        return 1;
    if (!p2p_net_startup())
        return 0;
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET)
        return 0;
    const char *e = getenv("GT_P2P_PORT");
    long want = e && *e ? strtol(e, NULL, 10) : TUN_PORT_DEFAULT;
    if (want < 0 || want > 0xffff)
        want = TUN_PORT_DEFAULT;
    struct sockaddr_in a;
    int al = sizeof a;
    if ((!tun_bind(s, (uint16_t)want) && !tun_bind(s, 0)) || getsockname(s, (struct sockaddr *)&a, &al)) {
        closesocket(s);
        return 0;
    }
    BOOL off = FALSE;
    DWORD got = 0;
    WSAIoctl(s, _WSAIOW(IOC_VENDOR, 12), &off, sizeof off, NULL, 0, &got, NULL, NULL);
    u_long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);
    g_tun = s;
    g_tun_port = a.sin_port;
    g_tun_thread = CreateThread(NULL, 0, tun_main, NULL, 0, NULL);
    if (!g_tun_thread) {
        closesocket(s);
        g_tun = INVALID_SOCKET;
        return 0;
    }
    rt_log("[p2p] tunnel on UDP %u%s\n", ntohs(g_tun_port), want && ntohs(g_tun_port) != want ? " (its usual port is taken)" : "");
    if (portmap_allowed() && InterlockedCompareExchange(&g_map, MAP_BUSY, MAP_NONE) == MAP_NONE) {
        HANDLE h = CreateThread(NULL, 0, map_main, NULL, 0, NULL);
        if (h)
            CloseHandle(h);
        else
            g_map = MAP_FAILED;
    }
    return 1;
}

static int resolve(const char *host, const char *port, struct sockaddr_in *out)
{
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(host, port, &hints, &res) || !res)
        return 0;
    memcpy(out, res->ai_addr, sizeof *out);
    freeaddrinfo(res);
    return 1;
}

static uint32_t local_ip(const struct sockaddr_in *toward)
{
    uint32_t ip = htonl(LOOPBACK_IP);
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET)
        return ip;
    struct sockaddr_in a;
    int al = sizeof a;
    if (!connect(s, (const struct sockaddr *)toward, sizeof *toward) && !getsockname(s, (struct sockaddr *)&a, &al) &&
        a.sin_addr.s_addr)
        ip = a.sin_addr.s_addr;
    closesocket(s);
    return ip;
}

static int stun_one(const struct sockaddr_in *srv, uint32_t *ip, uint16_t *port, LONG gen)
{
    for (int t = 0; t < STUN_TRIES && !stale(gen); t++) {
        uint8_t req[STUN_HDR];
        EnterCriticalSection(&g_lock);
        for (int i = 0; i < STUN_TXID; i++)
            g_stun_tx[i] = (uint8_t)rnd();
        p2p_stun_encode(req, g_stun_tx);
        g_stun_done = 0;
        g_stun_wait = 1;
        sendto(g_tun, (const char *)req, sizeof req, 0, (const struct sockaddr *)srv, sizeof *srv);
        LeaveCriticalSection(&g_lock);
        DWORD t0 = GetTickCount();
        while (!g_stun_done && GetTickCount() - t0 < (DWORD)(STUN_WAIT_MS * (t + 1)))
            Sleep(10);
        if (g_stun_done) {
            *ip = g_stun_ip;
            *port = g_stun_port;
            return 1;
        }
    }
    g_stun_wait = 0;
    return 0;
}

static void nat_seen(int type)
{
    if (g_nat == type)
        return;
    g_nat = type;
    rt_log(type == P2P_NAT_SYMMETRIC ? "[p2p] NAT: symmetric (two STUN servers see two ports): punching may fail; "
                                       "a router port mapping or the other player hosting helps\n"
                                     : "[p2p] NAT: cone (both STUN servers see one port): punching should work\n");
}

static int stun(uint32_t *pub_ip, uint16_t *pub_port, uint32_t *lan_ip, LONG gen)
{
    struct sockaddr_in srv;
    const char *dev = dev_getenv("GT_STUN_SERVER");
    if (dev && *dev) {
        char host[128];
        snprintf(host, sizeof host, "%s", dev);
        char *colon = strrchr(host, ':');
        const char *port = STUN_PORT_DEFAULT;
        if (colon) {
            *colon = 0;
            port = colon + 1;
        }
        if (resolve(host, port, &srv) && stun_one(&srv, pub_ip, pub_port, gen)) {
            *lan_ip = local_ip(&srv);
            return 1;
        }
        return 0;
    }
    int got = 0;
    for (size_t i = 0; i < NSTUN && !stale(gen); i++) {
        if (!resolve(stun_servers[i].host, stun_servers[i].port, &srv)) {
            rt_log("[p2p] STUN %s: name not found\n", stun_servers[i].host);
            continue;
        }
        if (got) {
            uint32_t ip2;
            uint16_t port2;
            if (stun_one(&srv, &ip2, &port2, gen)) {
                nat_seen(ip2 == *pub_ip && port2 == *pub_port ? P2P_NAT_CONE : P2P_NAT_SYMMETRIC);
                break;
            }
            continue;
        }
        if (stun_one(&srv, pub_ip, pub_port, gen)) {
            *lan_ip = local_ip(&srv);
            got = 1;
            continue;
        }
        rt_log("[p2p] STUN %s: no answer\n", stun_servers[i].host);
    }
    return got;
}

static void use_mapping(uint32_t *pub_ip, uint16_t *pub_port, LONG gen)
{
    if (g_nat == P2P_NAT_SYMMETRIC && g_map == MAP_BUSY)
        for (DWORD t0 = GetTickCount(); g_map == MAP_BUSY && GetTickCount() - t0 < MAP_WAIT_MS && !stale(gen);)
            Sleep(WAIT_SLICE_MS);
    EnterCriticalSection(&g_lock);
    int ok = g_map == MAP_OK, same = g_map_ip == *pub_ip;
    uint16_t port = g_map_port;
    LeaveCriticalSection(&g_lock);
    if (!ok)
        return;
    if (!same) {
        if (!g_cgnat) {
            g_cgnat = 1;
            rt_log("[p2p] NAT: the router's outside address is not the address the internet sees (carrier-grade NAT "
                   "or a second router): its port mapping is not used\n");
        }
        return;
    }
    if (*pub_port != port)
        rt_log("[p2p] the router's port mapping is offered to the other players (UDP %u)\n", ntohs(port));
    *pub_port = port;
}

static int lobby_within(const char *method, const char *route, const char *body, char *out, int cap, int timeout_ms)
{
    char url[512], base[400];
    lobby_url(base, sizeof base);
    if (!base[0])
        return HTTP_FAILED;
    snprintf(url, sizeof url, "%s%s", base, route);
    out[0] = 0;
    if (!http_load())
        return HTTP_FAILED;
    http_body b;
    memset(&b, 0, sizeof b);
    b.buf = out;
    b.cap = cap;
    http_options o = {USER_AGENT, NULL, timeout_ms, timeout_ms, 0};
    return http_do(method, url, body, &b, &o);
}

static int lobby(const char *method, const char *route, const char *body, char *out, int cap)
{
    return lobby_within(method, route, body, out, cap, HTTP_TIMEOUT_MS);
}

static const char *jkey(const char *s, const char *end, const char *key)
{
    size_t k = strlen(key);
    for (const char *p = s; p && p + k + 2 < end; p++) {
        if (*p == '"' && !strncmp(p + 1, key, k) && p[k + 1] == '"') {
            const char *v = p + k + 2;
            while (v < end && (*v == ' ' || *v == ':'))
                v++;
            return v;
        }
    }
    return NULL;
}

static int jstr(const char *s, const char *end, const char *key, char *out, size_t cap)
{
    const char *v = jkey(s, end, key);
    if (!v || *v != '"')
        return 0;
    size_t k = 0;
    for (v++; v < end && *v != '"' && k + 1 < cap; v++)
        out[k++] = *v;
    out[k] = 0;
    return 1;
}

static int jint(const char *s, const char *end, const char *key, long *out)
{
    const char *v = jkey(s, end, key);
    if (!v || !(isdigit((unsigned char)*v) || *v == '-'))
        return 0;
    *out = strtol(v, NULL, 10);
    return 1;
}

static int jendpoint(const char *s, const char *end, const char *ipk, const char *portk, uint32_t *ip, uint16_t *port)
{
    char t[32];
    long p;
    if (!jstr(s, end, ipk, t, sizeof t) || !ip_parse(t, ip) || !jint(s, end, portk, &p) || p <= 0 || p > 0xffff)
        return 0;
    *port = htons((uint16_t)p);
    return 1;
}

static void endpoint_json(char *out, size_t n, uint32_t pub_ip, uint16_t pub_port, uint32_t lan_ip)
{
    char a[20], b[20];
    ip_text(pub_ip, a, sizeof a);
    ip_text(lan_ip, b, sizeof b);
    snprintf(out, n, "\"pub_ip\":\"%s\",\"pub_port\":%u,\"lan_ip\":\"%s\",\"lan_port\":%u", a, ntohs(pub_port), b,
             ntohs(g_tun_port));
}

static void fail_with(LONG gen, int err)
{
    EnterCriticalSection(&g_lock);
    if (!stale(gen)) {
        g_state = P2P_FAILED;
        g_err = err;
    }
    LeaveCriticalSection(&g_lock);
}

static int wait_ms(LONG gen, DWORD ms)
{
    for (DWORD t0 = GetTickCount(); GetTickCount() - t0 < ms; Sleep(WAIT_SLICE_MS))
        if (stale(gen))
            return 0;
    return !stale(gen);
}

static int heartbeat_due(LONG gen, DWORD ms, int sent_count, int sent_max)
{
    for (DWORD t0 = GetTickCount(); GetTickCount() - t0 < ms; Sleep(WAIT_SLICE_MS)) {
        if (stale(gen))
            return 0;
        if (1 + used_peers() != sent_count || g_max_players != sent_max)
            break;
    }
    return !stale(gen);
}

static int ready_to_start(LONG gen, uint32_t *pub_ip, uint16_t *pub_port, uint32_t *lan_ip)
{
    char base[400];
    lobby_url(base, sizeof base);
    if (!base[0]) {
        fail_with(gen, P2P_ERR_NO_URL);
        return 0;
    }
    if (!http_load()) {
        fail_with(gen, P2P_ERR_NO_HTTP);
        return 0;
    }
    if (!tun_open()) {
        fail_with(gen, P2P_ERR_SOCKET);
        return 0;
    }
    if (!stun(pub_ip, pub_port, lan_ip, gen)) {
        fail_with(gen, P2P_ERR_STUN);
        return 0;
    }
    use_mapping(pub_ip, pub_port, gen);
    return !stale(gen);
}

typedef struct {
    LONG gen;
    int kind;
    char arg[P2P_ID_LEN + 1];
} flow_arg;
enum { FLOW_HOST, FLOW_JOIN_ID, FLOW_JOIN_CODE };

static void close_body(char *out, size_t n, const char *id, const char *token)
{
    snprintf(out, n, "{\"room_id\":\"%s\",\"host_token\":\"%s\"}", id, token);
}

static void host_guests(LONG gen, const char *out)
{
    const char *end = out + strlen(out);
    const char *g = jkey(out, end, "guests");
    for (const char *o = g ? strchr(g, '{') : NULL; o && o < end; o = strchr(o + 1, '{')) {
        const char *close = strchr(o, '}');
        if (!close)
            break;
        uint32_t gp, gl;
        uint16_t gpp, glp;
        if (!jendpoint(o, close, "pub_ip", "pub_port", &gp, &gpp))
            continue;
        if (!jendpoint(o, close, "lan_ip", "lan_port", &gl, &glp))
            gl = glp = 0;
        EnterCriticalSection(&g_lock);
        int at = !stale(gen) && (peer_by_addr(gp, gpp) >= 0 || room_has_space()) ? peer_add(gp, gpp, gl, glp) : -1;
        if (at >= 0)
            g_peers[at].known = PEER_COUNTED;
        else if (!stale(gen))
            rt_log("[p2p] the room is full (%d players); a guest was turned away\n", g_max_players);
        LeaveCriticalSection(&g_lock);
    }
}

static void host_flow(LONG gen)
{
    uint32_t pub_ip, lan_ip;
    uint16_t pub_port;
    if (!ready_to_start(gen, &pub_ip, &pub_port, &lan_ip))
        return;
    char name[P2P_NAME_MAX + 1], ep[160], body[384], out[HTTP_BODY_MAX];
    p2p_player_name(name, sizeof name);
    endpoint_json(ep, sizeof ep, pub_ip, pub_port, lan_ip);
    set_state(gen, P2P_REGISTER);
    int sent_max = g_max_players, sent_count = 1;
    snprintf(body, sizeof body, "{\"is_private\":%d,\"host_name\":\"%s\",%s,\"max_players\":%d}", g_private, name, ep,
             sent_max);
    InterlockedIncrement(&g_lobby_pending);
    int st = lobby("POST", ROUTE_HOST, body, out, sizeof out);
    const char *end = out + strlen(out);
    char id[P2P_ID_LEN + 1], code[P2P_CODE_MAX + 1], token[40];
    if (st != HTTP_OK || !jstr(out, end, "room_id", id, sizeof id) || !jstr(out, end, "room_code", code, sizeof code) ||
        !jstr(out, end, "host_token", token, sizeof token)) {
        InterlockedDecrement(&g_lobby_pending);
        rt_log("[p2p] the lobby did not open the room (HTTP %d)\n", st);
        fail_with(gen, P2P_ERR_LOBBY);
        return;
    }
    EnterCriticalSection(&g_lock);
    int late = stale(gen);
    if (!late) {
        snprintf(g_room_id, sizeof g_room_id, "%s", id);
        snprintf(g_code, sizeof g_code, "%s", code);
        snprintf(g_token, sizeof g_token, "%s", token);
        snprintf(g_host_name, sizeof g_host_name, "%s", name);
        g_key = fnv(g_room_id);
        g_active = 1;
        g_state = P2P_WAITING;
    }
    LeaveCriticalSection(&g_lock);
    if (late) {
        close_body(body, sizeof body, id, token);
        rt_log("[p2p] the room opened after the player left: closed on the lobby (HTTP %d)\n",
               lobby_within("POST", ROUTE_CLOSE, body, out, sizeof out, CLOSE_TIMEOUT_MS));
    }
    InterlockedDecrement(&g_lobby_pending);
    if (late)
        return;
    rt_log("[p2p] %s room open for %d players\n", g_private ? "private" : "public", sent_max);
    DWORD last_stun = GetTickCount();
    int misses = 0;
    while (!stale(gen)) {
        if (!heartbeat_due(gen, locked_peers() ? HEARTBEAT_MS : HEARTBEAT_EMPTY_MS, sent_count, sent_max))
            break;
        if (GetTickCount() - last_stun > RESTUN_MS) {
            uint32_t ip2, lan2;
            uint16_t port2;
            if (stun(&ip2, &port2, &lan2, gen)) {
                pub_ip = ip2;
                pub_port = port2;
            }
            last_stun = GetTickCount();
        }
        use_mapping(&pub_ip, &pub_port, gen);
        char a[20];
        ip_text(pub_ip, a, sizeof a);
        EnterCriticalSection(&g_lock);
        int here = 1 + used_peers(), count = 1 + counted_peers(), max = g_max_players;
        peers_known(PEER_NEW, PEER_ASKED);
        LeaveCriticalSection(&g_lock);
        snprintf(body, sizeof body,
                 "{\"room_id\":\"%s\",\"host_token\":\"%s\",\"pub_ip\":\"%s\",\"pub_port\":%u,\"player_count\":%d,"
                 "\"max_players\":%d}",
                 id, token, a, ntohs(pub_port), count, max < count ? count : max);
        if (here != sent_count || max != sent_max)
            rt_log("[p2p] heartbeat: %d/%d players\n", here, max < here ? here : max);
        sent_count = here;
        sent_max = max;
        st = lobby("POST", ROUTE_HEARTBEAT, body, out, sizeof out);
        if (st != HTTP_OK) {
            rt_log("[p2p] heartbeat: HTTP %d\n", st);
            if (++misses >= MISSES_MAX && !locked_peers()) {
                fail_with(gen, P2P_ERR_LOBBY);
                return;
            }
            continue;
        }
        misses = 0;
        EnterCriticalSection(&g_lock);
        if (!stale(gen))
            peers_known(PEER_ASKED, PEER_COUNTED);
        LeaveCriticalSection(&g_lock);
        host_guests(gen, out);
    }
}

static void join_flow(LONG gen, int by_code, const char *what)
{
    uint32_t pub_ip, lan_ip;
    uint16_t pub_port;
    if (!ready_to_start(gen, &pub_ip, &pub_port, &lan_ip))
        return;
    set_state(gen, P2P_JOINING);
    char ep[160], body[320], out[HTTP_BODY_MAX];
    endpoint_json(ep, sizeof ep, pub_ip, pub_port, lan_ip);
    snprintf(body, sizeof body, "{\"%s\":\"%s\",%s}", by_code ? "room_code" : "room_id", what, ep);
    int st = HTTP_FAILED;
    for (int t = 0; t < JOIN_TRIES && !stale(gen); t++) {
        st = lobby("POST", ROUTE_JOIN, body, out, sizeof out);
        if (st != HTTP_CONFLICT || !strstr(out, "busy"))
            break;
        if (!wait_ms(gen, JOIN_RETRY_MS))
            return;
    }
    const char *end = out + strlen(out);
    char id[P2P_ID_LEN + 1], name[P2P_NAME_MAX + 1];
    uint32_t hp, hl;
    uint16_t hpp, hlp;
    if (st == HTTP_NOT_FOUND) {
        fail_with(gen, P2P_ERR_NO_ROOM);
        return;
    }
    if (st == HTTP_CONFLICT) {
        fail_with(gen, P2P_ERR_FULL);
        return;
    }
    if (st != HTTP_OK || !jstr(out, end, "room_id", id, sizeof id) || !jendpoint(out, end, "pub_ip", "pub_port", &hp, &hpp)) {
        rt_log("[p2p] the lobby did not let us join (HTTP %d)\n", st);
        fail_with(gen, P2P_ERR_LOBBY);
        return;
    }
    if (!jendpoint(out, end, "lan_ip", "lan_port", &hl, &hlp))
        hl = hlp = 0;
    if (!jstr(out, end, "host_name", name, sizeof name))
        name[0] = 0;
    EnterCriticalSection(&g_lock);
    if (!stale(gen)) {
        snprintf(g_room_id, sizeof g_room_id, "%s", id);
        snprintf(g_host_name, sizeof g_host_name, "%s", name);
        g_key = fnv(g_room_id);
        g_active = 1;
        g_state = P2P_PUNCHING;
        peer_add(hp, hpp, hl, hlp);
    }
    LeaveCriticalSection(&g_lock);
    rt_log("[p2p] joined a room %s, punching the host\n", by_code ? "by its code" : "from the list");
}

static DWORD WINAPI flow_main(void *p)
{
    flow_arg a = *(flow_arg *)p;
    free(p);
    if (a.kind == FLOW_HOST)
        host_flow(a.gen);
    else
        join_flow(a.gen, a.kind == FLOW_JOIN_CODE, a.arg);
    return 0;
}

static DWORD WINAPI close_main(void *p)
{
    char out[256];
    lobby("POST", ROUTE_CLOSE, p, out, sizeof out);
    free(p);
    InterlockedDecrement(&g_lobby_pending);
    return 0;
}

static int spawn(DWORD (WINAPI *fn)(void *), void *arg)
{
    HANDLE h = CreateThread(NULL, 0, fn, arg, 0, NULL);
    if (h)
        CloseHandle(h);
    else
        free(arg);
    return h != NULL;
}

static void reset_locked(void)
{
    if (g_active)
        for (int i = 0; i < P2P_PEERS_MAX; i++)
            if (g_peers[i].used && g_peers[i].locked)
                tun_ctl(g_peers[i].ip, g_peers[i].port, TUN_BYE);
    if (g_hosting && g_token[0]) {
        char *body = malloc(160);
        if (body) {
            close_body(body, 160, g_room_id, g_token);
            InterlockedIncrement(&g_lobby_pending);
            if (!spawn(close_main, body))
                InterlockedDecrement(&g_lobby_pending);
        }
    }
    if (g_hosting && g_room_id[0])
        memcpy(g_closed_id, g_room_id, sizeof g_closed_id);
    memset(g_peers, 0, sizeof g_peers);
    queue_clear();
    g_active = g_hosting = 0;
    g_room_id[0] = g_code[0] = g_token[0] = g_host_name[0] = 0;
    g_key = 0;
    g_max_players = P2P_PLAYERS_MAX;
    g_state = P2P_IDLE;
    g_err = P2P_ERR_NONE;
    InterlockedIncrement(&g_gen);
}

static void start(int kind, int hosting, int is_private, const char *arg)
{
    once();
    EnterCriticalSection(&g_lock);
    reset_locked();
    if (!p2p_enabled()) {
        g_state = P2P_FAILED;
        g_err = P2P_ERR_OFF;
        LeaveCriticalSection(&g_lock);
        return;
    }
    g_hosting = hosting;
    g_private = is_private;
    g_state = P2P_DISCOVER;
    flow_arg *a = malloc(sizeof *a);
    if (a) {
        a->gen = g_gen;
        a->kind = kind;
        snprintf(a->arg, sizeof a->arg, "%s", arg ? arg : "");
    }
    LeaveCriticalSection(&g_lock);
    if (a)
        spawn(flow_main, a);
}

void p2p_host(int is_private) { start(FLOW_HOST, 1, is_private, NULL); }

void p2p_join_room(const char *room_id)
{
    char id[P2P_ID_LEN + 1];
    size_t k = 0;
    for (; room_id && *room_id && k < P2P_ID_LEN; room_id++)
        if (isxdigit((unsigned char)*room_id))
            id[k++] = (char)tolower((unsigned char)*room_id);
    id[k] = 0;
    start(FLOW_JOIN_ID, 0, 0, id);
}

void p2p_join_code(const char *code)
{
    char c[P2P_CODE_MAX + 1];
    size_t k = 0;
    for (; code && *code && k < P2P_CODE_MAX; code++)
        if (isalnum((unsigned char)*code))
            c[k++] = (char)toupper((unsigned char)*code);
    c[k] = 0;
    start(FLOW_JOIN_CODE, 0, 0, c);
}

void p2p_shutdown(void)
{
    once();
    char body[160], out[256];
    body[0] = 0;
    DWORD t0 = GetTickCount();
    EnterCriticalSection(&g_lock);
    int was = g_state != P2P_IDLE, pending = g_lobby_pending > 0;
    if (g_hosting && g_token[0])
        close_body(body, sizeof body, g_room_id, g_token);
    g_token[0] = 0;
    reset_locked();
    int mapped = g_map == MAP_OK;
    if (mapped)
        g_map = MAP_FAILED;
    LeaveCriticalSection(&g_lock);
    if (body[0])
        rt_log("[p2p] the game closes: room closed on the lobby (HTTP %d)\n",
               lobby_within("POST", ROUTE_CLOSE, body, out, sizeof out, CLOSE_TIMEOUT_MS));
    else if (was)
        rt_log("[p2p] the game closes: connection ended%s\n", pending ? ", a room still being opened is closed" : "");
    if (mapped)
        portmap_close();
    while (g_lobby_pending > 0 && GetTickCount() - t0 < CLOSE_TIMEOUT_MS)
        Sleep(WAIT_SLICE_MS);
    if (g_lobby_pending > 0)
        rt_log("[p2p] the game closes: the lobby did not answer in %d s\n", CLOSE_TIMEOUT_MS / 1000);
}

void p2p_stop(void)
{
    once();
    EnterCriticalSection(&g_lock);
    int was = g_state != P2P_IDLE;
    reset_locked();
    LeaveCriticalSection(&g_lock);
    if (was)
        rt_log("[p2p] stopped\n");
}

static DWORD WINAPI list_main(void *p)
{
    (void)p;
    static char out[HTTP_BODY_MAX];
    int st = lobby("GET", ROUTE_LIST, NULL, out, sizeof out);
    p2p_room rooms[P2P_ROOMS_MAX];
    memset(rooms, 0, sizeof rooms);
    int n = 0;
    const char *end = out + strlen(out);
    const char *r = st == HTTP_OK ? jkey(out, end, "rooms") : NULL;
    EnterCriticalSection(&g_lock);
    char closed[P2P_ID_LEN + 1];
    memcpy(closed, g_closed_id, sizeof closed);
    LeaveCriticalSection(&g_lock);
    for (const char *o = r ? strchr(r, '{') : NULL; o && o < end && n < P2P_ROOMS_MAX; o = strchr(o + 1, '{')) {
        const char *close = strchr(o, '}');
        if (!close)
            break;
        p2p_room *q = &rooms[n];
        long pl = 0, mx = 0;
        if (jstr(o, close, "room_id", q->id, sizeof q->id) && jstr(o, close, "host_name", q->name, sizeof q->name) &&
            jint(o, close, "player_count", &pl) && jint(o, close, "max_players", &mx) && strcmp(q->id, closed)) {
            q->players = (int)pl;
            q->max = (int)mx;
            n++;
        }
    }
    EnterCriticalSection(&g_lock);
    memcpy(g_rooms, rooms, sizeof rooms);
    g_nrooms = n;
    g_list_state = r ? P2P_LIST_READY : P2P_LIST_FAILED;
    LeaveCriticalSection(&g_lock);
    if (!r)
        rt_log("[p2p] room list: HTTP %d\n", st);
    InterlockedExchange(&g_list_busy, 0);
    return 0;
}

void p2p_refresh_rooms(void)
{
    once();
    char base[400];
    lobby_url(base, sizeof base);
    if (!p2p_enabled() || !base[0] || !http_load()) {
        g_list_state = P2P_LIST_FAILED;
        return;
    }
    if (InterlockedCompareExchange(&g_list_busy, 1, 0))
        return;
    g_list_state = P2P_LIST_LOADING;
    HANDLE h = CreateThread(NULL, 0, list_main, NULL, 0, NULL);
    if (h)
        CloseHandle(h);
    else {
        g_list_state = P2P_LIST_FAILED;
        InterlockedExchange(&g_list_busy, 0);
    }
}

int p2p_rooms(p2p_room *out, int max, int *list_state)
{
    once();
    EnterCriticalSection(&g_lock);
    int n = g_nrooms < max ? g_nrooms : max;
    memcpy(out, g_rooms, (size_t)n * sizeof *out);
    if (list_state)
        *list_state = g_list_state;
    LeaveCriticalSection(&g_lock);
    return n;
}

int p2p_state(int *err)
{
    if (err)
        *err = g_err;
    return g_state;
}

int p2p_hosting(void) { return g_hosting; }
int p2p_nat_type(void) { return g_nat; }

void p2p_code(char *out, size_t n)
{
    once();
    EnterCriticalSection(&g_lock);
    snprintf(out, n, "%s", g_code);
    LeaveCriticalSection(&g_lock);
}

int p2p_peer_count(void)
{
    once();
    EnterCriticalSection(&g_lock);
    int n = locked_peers();
    LeaveCriticalSection(&g_lock);
    return n;
}

static const char *punch_text(void)
{
    if (g_cgnat)
        return "No direct route: carrier-grade NAT here. Let the other player host";
    if (g_nat == P2P_NAT_SYMMETRIC && g_map != MAP_OK)
        return "NAT punch timeout - symmetric NAT here and no UPnP. Let the other player host";
    return "NAT punch timeout - symmetric NAT or CGNAT on the other side";
}

void p2p_status(char *out, size_t n)
{
    once();
    EnterCriticalSection(&g_lock);
    int peers = locked_peers();
    switch (g_state) {
    case P2P_IDLE: snprintf(out, n, "Not connected"); break;
    case P2P_DISCOVER: snprintf(out, n, "Discovering NAT..."); break;
    case P2P_REGISTER: snprintf(out, n, "Opening the room..."); break;
    case P2P_WAITING:
        if (peers)
            snprintf(out, n, "%d/%d players in (Code: %s)", peers + 1, g_max_players, g_code);
        else
            snprintf(out, n, "Waiting for players (Code: %s)...", g_code);
        break;
    case P2P_JOINING: snprintf(out, n, "Joining the room..."); break;
    case P2P_PUNCHING: snprintf(out, n, "Connecting to the host..."); break;
    case P2P_CONNECTED: snprintf(out, n, "Connected to %s", g_host_name[0] ? g_host_name : "the host"); break;
    default:
        switch (g_err) {
        case P2P_ERR_OFF: snprintf(out, n, "Multiplayer is off (GT_MULTIPLAYER=0)"); break;
        case P2P_ERR_NO_URL: snprintf(out, n, "No lobby server: set GT_LOBBY_URL"); break;
        case P2P_ERR_NO_HTTP: snprintf(out, n, "No HTTPS library for the lobby (libcurl)"); break;
        case P2P_ERR_SOCKET: snprintf(out, n, "No UDP socket for the tunnel"); break;
        case P2P_ERR_STUN: snprintf(out, n, "NAT discovery failed (no STUN answer)"); break;
        case P2P_ERR_NO_ROOM: snprintf(out, n, "No room with that code"); break;
        case P2P_ERR_FULL: snprintf(out, n, "The room is full"); break;
        case P2P_ERR_PUNCH: snprintf(out, n, "%s", punch_text()); break;
        case P2P_ERR_LOST: snprintf(out, n, "Connection to the other player lost"); break;
        default: snprintf(out, n, "Lobby server unreachable"); break;
        }
    }
    LeaveCriticalSection(&g_lock);
}

void p2p_set_max_players(int max_players)
{
    int m = max_players < P2P_PLAYERS_MIN ? P2P_PLAYERS_MIN : max_players > P2P_PLAYERS_MAX ? P2P_PLAYERS_MAX : max_players;
    if (m != g_max_players) {
        g_max_players = m;
        if (g_hosting)
            rt_log("[p2p] room size: %d players\n", m);
    }
}

int p2p_max_players(void) { return g_max_players; }

int p2p_tunnel_active(void) { return g_active; }

int p2p_is_virtual(uint32_t addr_be) { return (ntohl(addr_be) & VIP_MASK) == VIP_NET; }

int p2p_is_broadcast(uint32_t addr_be)
{
    uint32_t a = ntohl(addr_be);
    return a == LIMITED_BROADCAST || a == VIP_BROADCAST;
}

static int vip_index(uint32_t addr_be)
{
    if (!p2p_is_virtual(addr_be))
        return -1;
    int i = (int)(ntohl(addr_be) & OCTET_MASK) - 1;
    return i >= 0 && i < P2P_PEERS_MAX ? i : -1;
}

int p2p_vip_up(uint32_t addr_be)
{
    int i = vip_index(addr_be);
    if (i < 0 || !g_active)
        return 0;
    EnterCriticalSection(&g_lock);
    int up = g_peers[i].used && g_peers[i].locked;
    LeaveCriticalSection(&g_lock);
    return up;
}

static int send_kind(int kind, int want, uint16_t sport_be, uint16_t dport_be, const void *data, int n)
{
    if (!g_active || n < 0 || n > PACKET_MAX)
        return -1;
    uint8_t buf[PACKET_MAX + TUN_HDR];
    int sent = 0;
    EnterCriticalSection(&g_lock);
    tun_header(buf, kind, sport_be, dport_be);
    memcpy(buf + TUN_HDR, data, (size_t)n);
    for (int i = 0; i < P2P_PEERS_MAX; i++) {
        peer *q = &g_peers[i];
        if (q->used && q->locked && (want < 0 || i == want)) {
            tun_to(q->ip, q->port, buf, n + TUN_HDR);
            sent++;
        }
    }
    LeaveCriticalSection(&g_lock);
    return sent;
}

int p2p_send(uint32_t dst_be, uint16_t sport_be, uint16_t dport_be, const void *data, int n)
{
    int bc = p2p_is_broadcast(dst_be), want = bc ? -1 : vip_index(dst_be);
    if (!bc && want < 0)
        return -1;
    int sent = send_kind(TUN_DATA, want, sport_be, dport_be, data, n);
    return sent > 0 || (bc && sent == 0) ? n : -1;
}

int p2p_send_board(int peer_index, const void *data, int n)
{
    if (peer_index < 0 || peer_index >= P2P_PEERS_MAX)
        return -1;
    return send_kind(TUN_BOARD, peer_index, 0, 0, data, n) > 0 ? n : -1;
}

int p2p_ready(uint16_t dport_be)
{
    if (!g_active)
        return 0;
    EnterCriticalSection(&g_lock);
    int r = 0;
    for (int i = 0; i < g_qcount && !r; i++) {
        packet *k = &g_queue[(g_qhead + i) % QUEUE_MAX];
        r = k->kind == P2P_RX_DATA && k->dport == dport_be;
    }
    LeaveCriticalSection(&g_lock);
    return r;
}

int p2p_pop(uint16_t dport_be, void *buf, int cap, uint32_t *src_be, uint16_t *sport_be)
{
    if (!g_active)
        return -1;
    int got = -1;
    EnterCriticalSection(&g_lock);
    for (int i = 0; i < g_qcount; i++) {
        int at = (g_qhead + i) % QUEUE_MAX;
        packet *k = &g_queue[at];
        if (k->kind != P2P_RX_DATA || k->dport != dport_be)
            continue;
        got = k->len < cap ? k->len : cap;
        memcpy(buf, k->data, (size_t)got);
        *src_be = k->src;
        *sport_be = k->sport;
        queue_take(at);
        break;
    }
    LeaveCriticalSection(&g_lock);
    return got;
}

int p2p_pop_any(p2p_rx *rx, void *buf, int cap)
{
    if (!g_qcount)
        return -1;
    int got = -1;
    EnterCriticalSection(&g_lock);
    if (g_qcount) {
        packet *k = &g_queue[g_qhead];
        got = k->len < cap ? k->len : cap;
        memcpy(buf, k->data, (size_t)got);
        rx->kind = k->kind;
        rx->peer = k->peer;
        rx->src_be = k->src;
        rx->sport_be = k->sport;
        rx->dport_be = k->dport;
        queue_take(g_qhead);
    }
    LeaveCriticalSection(&g_lock);
    return got;
}
