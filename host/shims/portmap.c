#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#else
#include "compat_net.h"
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rt.h"
#include "portmap.h"

#define NATPMP_PORT 5351
#define NATPMP_WAIT_MS 300
#define NATPMP_TRIES 3
#define NATPMP_OP_ADDR 0
#define NATPMP_OP_UDP 1
#define NATPMP_ANSWER 128
#define SSDP_ADDR "239.255.255.250"
#define SSDP_PORT 1900
#define SSDP_WAIT_MS 700
#define SSDP_ROUNDS 3
#define HTTP_WAIT_MS 3000
#define UNMAP_WAIT_MS 1000
#define LEASE_S 3600u
#define PORT_TRIES 10
#define DESC_MAX 65536
#define PROBE_IP "8.8.8.8"

static struct {
    int natpmp;
    uint32_t gw;
    uint16_t local, ext;
    uint32_t ctl_ip;
    uint16_t ctl_port;
    char path[256];
    const char *svc;
} mapped;

int portmap_addr_public(uint32_t ip_be)
{
    uint32_t h = ntohl(ip_be);
    return h && (h >> 24) != 10 && (h >> 24) != 127 && (h >> 20) != 0xac1 && (h >> 16) != 0xc0a8 &&
           (h >> 16) != 0xa9fe && (h >> 22) != (0x64400000u >> 22) && (h >> 28) < 0xe;
}

#ifdef _WIN32
static int default_route(uint32_t *gw_be, uint32_t *local_be)
{
    MIB_IPFORWARDROW r;
    if (GetBestRoute(inet_addr(PROBE_IP), 0, &r) != NO_ERROR)
        return 0;
    *gw_be = r.dwForwardNextHop;
    *local_be = 0;
    ULONG len = 16 * 1024;
    IP_ADAPTER_ADDRESSES *aa = malloc(len);
    if (aa && GetAdaptersAddresses(AF_INET, 0, NULL, aa, &len) == NO_ERROR)
        for (IP_ADAPTER_ADDRESSES *a = aa; a; a = a->Next)
            if (a->IfIndex == r.dwForwardIfIndex && a->FirstUnicastAddress)
                *local_be = ((struct sockaddr_in *)a->FirstUnicastAddress->Address.lpSockaddr)->sin_addr.s_addr;
    free(aa);
    return *gw_be != 0;
}
#else
static int default_route(uint32_t *gw_be, uint32_t *local_be)
{
    *gw_be = *local_be = 0;
    FILE *f = fopen("/proc/net/route", "r");
    if (!f)
        return 0;
    char line[256], dev[IFNAMSIZ] = "";
    unsigned long dst, gw, flags;
    while (fgets(line, sizeof line, f))
        if (sscanf(line, "%15s %lx %lx %lx", dev, &dst, &gw, &flags) == 4 && !dst && (flags & 3) == 3) {
            *gw_be = (uint32_t)gw;
            break;
        }
    fclose(f);
    struct ifaddrs *ia;
    if (*gw_be && !getifaddrs(&ia)) {
        for (struct ifaddrs *a = ia; a; a = a->ifa_next)
            if (a->ifa_addr && a->ifa_addr->sa_family == AF_INET && !strcmp(a->ifa_name, dev)) {
                *local_be = ((struct sockaddr_in *)a->ifa_addr)->sin_addr.s_addr;
                break;
            }
        freeifaddrs(ia);
    }
    return *gw_be != 0;
}
#endif

static int natpmp_call(uint32_t gw_be, const uint8_t *rq, int rn, uint8_t *rs, int cap, int op)
{
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET)
        return 0;
    DWORD to = NATPMP_WAIT_MS;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&to, sizeof to);
    struct sockaddr_in g = {0};
    g.sin_family = AF_INET;
    g.sin_addr.s_addr = gw_be;
    g.sin_port = htons(NATPMP_PORT);
    int got = 0;
    for (int t = 0; t < NATPMP_TRIES && !got; t++) {
        sendto(s, (const char *)rq, rn, 0, (struct sockaddr *)&g, sizeof g);
        int n = recv(s, (char *)rs, cap, 0);
        if (n >= 12 && rs[1] == NATPMP_ANSWER + op && !rs[2] && !rs[3])
            got = n;
    }
    closesocket(s);
    return got;
}

static int natpmp_map(uint32_t gw_be, uint16_t port, uint32_t lifetime, uint32_t *ext_ip, uint16_t *ext_port)
{
    uint8_t rq[12] = {0}, rs[16];
    if (ext_ip) {
        if (!natpmp_call(gw_be, rq, 2, rs, sizeof rs, NATPMP_OP_ADDR))
            return 0;
        memcpy(ext_ip, rs + 8, 4);
    }
    rq[1] = NATPMP_OP_UDP;
    rq[4] = (uint8_t)(port >> 8), rq[5] = (uint8_t)port;
    rq[6] = lifetime ? (uint8_t)(port >> 8) : 0, rq[7] = lifetime ? (uint8_t)port : 0;
    rq[8] = (uint8_t)(lifetime >> 24), rq[9] = (uint8_t)(lifetime >> 16);
    rq[10] = (uint8_t)(lifetime >> 8), rq[11] = (uint8_t)lifetime;
    if (natpmp_call(gw_be, rq, 12, rs, sizeof rs, NATPMP_OP_UDP) < 16)
        return 0;
    if (ext_port)
        *ext_port = (uint16_t)(rs[10] << 8 | rs[11]);
    return 1;
}

static int http_raw(uint32_t ip_be, uint16_t port, const char *req, char *out, int cap, uint32_t *local_be, DWORD wait)
{
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET)
        return 0;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&wait, sizeof wait);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&wait, sizeof wait);
    struct sockaddr_in a = {0};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = ip_be;
    a.sin_port = htons(port);
    int n = 0;
    if (!connect(s, (struct sockaddr *)&a, sizeof a)) {
        if (local_be) {
            struct sockaddr_in l;
            int ll = sizeof l;
            getsockname(s, (struct sockaddr *)&l, &ll);
            *local_be = l.sin_addr.s_addr;
        }
        send(s, req, (int)strlen(req), 0);
        for (int r; n < cap - 1 && (r = recv(s, out + n, cap - 1 - n, 0)) > 0;)
            n += r;
    }
    closesocket(s);
    out[n] = 0;
    return n;
}

static int url_split(const char *url, uint32_t *ip_be, uint16_t *port, char *path, size_t cap)
{
    char host[64];
    unsigned long p = 80;
    const char *h = strstr(url, "://");
    h = h ? h + 3 : url;
    size_t i = 0;
    while (h[i] && h[i] != ':' && h[i] != '/' && i < sizeof host - 1)
        host[i] = h[i], i++;
    host[i] = 0;
    h += i;
    if (*h == ':') {
        char *end;
        p = strtoul(h + 1, &end, 10);
        h = end;
    }
    snprintf(path, cap, "%s", *h ? h : "/");
    *port = (uint16_t)p;
    return p && p <= 0xffff && inet_pton(AF_INET, host, ip_be) == 1;
}

static const char *tag(const char *x, const char *name, char *out, size_t cap)
{
    char open[64];
    snprintf(open, sizeof open, "<%s>", name);
    const char *p = x ? strstr(x, open) : NULL;
    if (!p)
        return NULL;
    p += strlen(open);
    const char *e = strchr(p, '<');
    size_t n = e ? (size_t)(e - p) : strlen(p);
    if (n >= cap)
        n = cap - 1;
    memcpy(out, p, n);
    out[n] = 0;
    return p;
}

static int soap(uint32_t ip_be, uint16_t port, const char *path, const char *svc, const char *action, const char *args,
                char *out, int cap, DWORD wait)
{
    char body[1536], req[2560], a[16];
    snprintf(body, sizeof body,
             "<?xml version=\"1.0\"?>\r\n<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
             "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body><u:%s xmlns:u=\"%s\">%s</u:%s>"
             "</s:Body></s:Envelope>\r\n", action, svc, args, action);
    inet_ntop(AF_INET, &ip_be, a, sizeof a);
    snprintf(req, sizeof req,
             "POST %s HTTP/1.1\r\nHost: %s:%u\r\nContent-Type: text/xml; charset=\"utf-8\"\r\n"
             "SOAPAction: \"%s#%s\"\r\nContent-Length: %u\r\nConnection: close\r\n\r\n%s",
             path, a, port, svc, action, (unsigned)strlen(body), body);
    int n = http_raw(ip_be, port, req, out, cap, NULL, wait);
    return n > 0 && strstr(out, " 200 ");
}

static int ssdp_find(uint32_t gw_be, char *loc, size_t cap)
{
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET)
        return 0;
    DWORD to = SSDP_WAIT_MS;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&to, sizeof to);
    struct sockaddr_in m = {0};
    m.sin_family = AF_INET;
    m.sin_addr.s_addr = inet_addr(SSDP_ADDR);
    m.sin_port = htons(SSDP_PORT);
    static const char *const st[] = {"urn:schemas-upnp-org:device:InternetGatewayDevice:1",
                                     "urn:schemas-upnp-org:device:InternetGatewayDevice:2",
                                     "urn:schemas-upnp-org:service:WANIPConnection:1"};
    char buf[2048];
    loc[0] = 0;
    for (int round = 0; round < SSDP_ROUNDS && !loc[0]; round++)
        for (int k = 0; k < 3 && !loc[0]; k++) {
            char q[256];
            snprintf(q, sizeof q, "M-SEARCH * HTTP/1.1\r\nHOST: " SSDP_ADDR ":%d\r\nMAN: \"ssdp:discover\"\r\n"
                                  "MX: 1\r\nST: %s\r\n\r\n", SSDP_PORT, st[k]);
            sendto(s, q, (int)strlen(q), 0, (struct sockaddr *)&m, sizeof m);
            struct sockaddr_in g = m;
            g.sin_addr.s_addr = gw_be;
            sendto(s, q, (int)strlen(q), 0, (struct sockaddr *)&g, sizeof g);
            for (;;) {
                struct sockaddr_in from;
                int fl = sizeof from;
                int n = recvfrom(s, buf, sizeof buf - 1, 0, (struct sockaddr *)&from, &fl);
                if (n <= 0)
                    break;
                buf[n] = 0;
                if (from.sin_addr.s_addr != gw_be)
                    continue;
                for (char *l = buf; l && *l; l = strstr(l, "\r\n") ? strstr(l, "\r\n") + 2 : NULL)
                    if (!_strnicmp(l, "LOCATION:", 9)) {
                        const char *v = l + 9;
                        while (*v == ' ')
                            v++;
                        size_t i = 0;
                        while (v[i] && v[i] != '\r' && i < cap - 1)
                            loc[i] = v[i], i++;
                        loc[i] = 0;
                        break;
                    }
                if (loc[0])
                    break;
            }
        }
    closesocket(s);
    return loc[0] != 0;
}

static int upnp_map(uint32_t gw_be, uint16_t local, uint32_t *ext_ip, uint16_t *ext_port)
{
    char loc[256], path[256], req[512], dh[16];
    uint32_t dip, here = 0;
    uint16_t dport;
    if (!ssdp_find(gw_be, loc, sizeof loc)) {
        rt_log("[p2p] UPnP: no answer from the router\n");
        return 0;
    }
    if (!url_split(loc, &dip, &dport, path, sizeof path))
        return 0;
    static char desc[DESC_MAX];
    inet_ntop(AF_INET, &dip, dh, sizeof dh);
    snprintf(req, sizeof req, "GET %s HTTP/1.1\r\nHost: %s:%u\r\nConnection: close\r\n\r\n", path, dh, dport);
    if (http_raw(dip, dport, req, desc, sizeof desc, &here, HTTP_WAIT_MS) <= 0)
        return 0;
    static const char *const svcs[] = {"urn:schemas-upnp-org:service:WANIPConnection:2",
                                       "urn:schemas-upnp-org:service:WANIPConnection:1",
                                       "urn:schemas-upnp-org:service:WANPPPConnection:1"};
    for (int k = 0; k < 3; k++) {
        const char *sv = strstr(desc, svcs[k]);
        char ctl[256], cpath[256], out[4096], args[768], lip[16], ip[32], owner[32];
        if (!sv || !tag(sv, "controlURL", ctl, sizeof ctl))
            continue;
        uint32_t cip = dip;
        uint16_t cport = dport;
        if (strstr(ctl, "://")) {
            if (!url_split(ctl, &cip, &cport, cpath, sizeof cpath))
                continue;
        } else if (snprintf(cpath, sizeof cpath, "%s%s", ctl[0] == '/' ? "" : "/", ctl) >= (int)sizeof cpath) {
            continue;
        }
        inet_ntop(AF_INET, &here, lip, sizeof lip);
        if (!soap(cip, cport, cpath, svcs[k], "GetExternalIPAddress", "", out, sizeof out, HTTP_WAIT_MS) ||
            !tag(out, "NewExternalIPAddress", ip, sizeof ip) || inet_pton(AF_INET, ip, ext_ip) != 1)
            continue;
        for (int t = 0; t < PORT_TRIES; t++) {
            uint16_t p = (uint16_t)(local + t);
            snprintf(args, sizeof args, "<NewRemoteHost></NewRemoteHost><NewExternalPort>%u</NewExternalPort>"
                                        "<NewProtocol>UDP</NewProtocol>", p);
            if (soap(cip, cport, cpath, svcs[k], "GetSpecificPortMappingEntry", args, out, sizeof out, HTTP_WAIT_MS) &&
                tag(out, "NewInternalClient", owner, sizeof owner) && strcmp(owner, lip)) {
                rt_log("[p2p] UPnP: UDP %u is another PC's, trying the next port\n", p);
                continue;
            }
            for (int lease = 0; lease < 2; lease++) {
                snprintf(args, sizeof args,
                         "<NewRemoteHost></NewRemoteHost><NewExternalPort>%u</NewExternalPort><NewProtocol>UDP</NewProtocol>"
                         "<NewInternalPort>%u</NewInternalPort><NewInternalClient>%s</NewInternalClient>"
                         "<NewEnabled>1</NewEnabled><NewPortMappingDescription>GT Racing online</NewPortMappingDescription>"
                         "<NewLeaseDuration>%u</NewLeaseDuration>", p, local, lip, lease ? 0u : LEASE_S);
                if (soap(cip, cport, cpath, svcs[k], "AddPortMapping", args, out, sizeof out, HTTP_WAIT_MS)) {
                    *ext_port = p;
                    mapped.ctl_ip = cip, mapped.ctl_port = cport, mapped.ext = p;
                    snprintf(mapped.path, sizeof mapped.path, "%s", cpath);
                    mapped.svc = svcs[k];
                    rt_log("[p2p] UPnP: UDP %u mapped on the router to the tunnel's UDP %u\n", p, local);
                    return 1;
                }
            }
            rt_log("[p2p] UPnP: the router refused UDP %u, trying the next port\n", p);
        }
        rt_log("[p2p] UPnP: the router refused the mapping\n");
        return 0;
    }
    rt_log("[p2p] UPnP: no WAN connection service in the router's description\n");
    return 0;
}

int portmap_open(uint16_t local_port, uint32_t *ext_ip_be, uint16_t *ext_port)
{
    uint32_t gw = 0, local = 0;
    *ext_ip_be = 0;
    *ext_port = 0;
    if (!default_route(&gw, &local)) {
        rt_log("[p2p] port mapping: no default route\n");
        return 0;
    }
    if (natpmp_map(gw, local_port, LEASE_S, ext_ip_be, ext_port) && *ext_port) {
        mapped.natpmp = 1, mapped.gw = gw, mapped.local = local_port, mapped.ext = *ext_port;
        rt_log("[p2p] NAT-PMP: the tunnel's UDP %u open as UDP %u on the gateway\n", local_port, *ext_port);
        return 1;
    }
    *ext_ip_be = 0;
    if (upnp_map(gw, local_port, ext_ip_be, ext_port))
        return 1;
    *ext_ip_be = 0;
    *ext_port = 0;
    return 0;
}

void portmap_close(void)
{
    if (mapped.natpmp) {
        mapped.natpmp = 0;
        natpmp_map(mapped.gw, mapped.local, 0, NULL, NULL);
        rt_log("[p2p] NAT-PMP: mapping removed\n");
    }
    if (mapped.svc) {
        char args[256], out[2048];
        snprintf(args, sizeof args, "<NewRemoteHost></NewRemoteHost><NewExternalPort>%u</NewExternalPort>"
                                    "<NewProtocol>UDP</NewProtocol>", mapped.ext);
        int ok = soap(mapped.ctl_ip, mapped.ctl_port, mapped.path, mapped.svc, "DeletePortMapping", args, out, sizeof out,
                      UNMAP_WAIT_MS);
        mapped.svc = NULL;
        rt_log("[p2p] UPnP: mapping %s\n", ok ? "removed" : "left to its lease (the router did not answer)");
    }
}
