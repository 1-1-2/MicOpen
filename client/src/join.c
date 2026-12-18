/* join.c — phone group-owner + PC second-NIC WPA2-PSK join path.
 *
 * Plain Win32 C: WLAN API (profile add/connect/disconnect/delete) and IP
 * helper API (adapter/default-route inspection, interface metric).  No WinRT,
 * no C++/WinRT, no miclink-direct.dll, and no change to MIC_DIRECT_ABI (3).
 *
 * Verified baseline (WorkBuddy 2026-12-08): the phone creates a P2P group and
 * the PC joins it with an ordinary WPA2PSK/AES STA profile on the second
 * wireless NIC, while the internet NIC keeps the original default route.
 */
#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <winsock2.h>
#include <windows.h>
#include <wlanapi.h>
#include <wlantypes.h>
#include <netioapi.h>
#include <iphlpapi.h>
#include <ws2tcpip.h>
#include <objbase.h>
#include <oleauto.h>
#include <initguid.h>
#include <netfw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "join.h"

#ifndef IF_TYPE_IEEE80211
#define IF_TYPE_IEEE80211 71
#endif
#ifndef IF_TYPE_ETHERNET_CSMACD
#define IF_TYPE_ETHERNET_CSMACD 6
#endif

/* ------------------------------------------------------------ helpers */

static int to_wide(const char *s, wchar_t *out, int cap)
{
    if (!s || !out || cap <= 0) return -1;
    return MultiByteToWideChar(CP_UTF8, 0, s, -1, out, cap) > 0 ? 0 : -1;
}

static int to_utf8(const wchar_t *s, char *out, int cap)
{
    if (!s || !out || cap <= 0) return -1;
    return WideCharToMultiByte(CP_UTF8, 0, s, -1, out, cap, NULL, NULL) > 0 ? 0 : -1;
}

static int parse_ipv4(const char *s, unsigned *v)
{
    unsigned a, b, c, d;
    char tail;
    if (!s || !v) return 0;
    if (sscanf(s, "%u.%u.%u.%u%c", &a, &b, &c, &d, &tail) != 4) return 0;
    if (a > 255 || b > 255 || c > 255 || d > 255) return 0;
    *v = (a << 24) | (b << 16) | (c << 8) | d;
    return 1;
}

/* Effective route metric = route metric + interface metric.  On this platform
 * the DHCP default route's route metric is 0 and the interface metric decides
 * the preference (e.g. internet 35 vs P2P 55). */
static unsigned interface_metric(unsigned index)
{
    MIB_IPINTERFACE_ROW row;
    memset(&row, 0, sizeof(row));
    row.Family = AF_INET;
    row.InterfaceIndex = index;
    if (GetIpInterfaceEntry(&row) != NO_ERROR) return 0;
    return row.Metric;
}

/* Default IPv4 routes.  self_index selects the P2P interface; other_metric is
 * the best effective default route on any other interface (0xFFFFFFFF when
 * none). */
static int default_routes(unsigned self_index, unsigned *other_metric,
                          unsigned *self_metric, int *self_has)
{
    PMIB_IPFORWARD_TABLE2 table = NULL;
    unsigned best_other = 0xFFFFFFFFu, best_self = 0xFFFFFFFFu;
    int has_self = 0;
    ULONG i;
    if (GetIpForwardTable2(AF_INET, &table) != NO_ERROR || !table) return -1;
    for (i = 0; i < table->NumEntries; i++) {
        MIB_IPFORWARD_ROW2 *r = &table->Table[i];
        unsigned effective;
        if (r->DestinationPrefix.PrefixLength != 0) continue;
        if (r->NextHop.si_family != AF_INET) continue;
        if (r->NextHop.Ipv4.sin_addr.S_un.S_addr == 0) continue; /* on-link */
        effective = r->Metric + interface_metric(r->InterfaceIndex);
        if (self_index && r->InterfaceIndex == self_index) {
            has_self = 1;
            if (effective < best_self) best_self = effective;
        } else if (effective < best_other) {
            best_other = effective;
        }
    }
    FreeMibTable(table);
    if (other_metric) *other_metric = best_other;
    if (self_metric) *self_metric = best_self;
    if (self_has) *self_has = has_self;
    return 0;
}

/* ------------------------------------------------------------ pure policy */

int mic_join_abi(void) { return MICLINK_JOIN_ABI; }

static int join_iface_is_virtual(const char *desc)
{
    if (!desc) return 0;
    return strstr(desc, "Virtual") || strstr(desc, "virtual") ||
           strstr(desc, "Hyper-V") || strstr(desc, "vEthernet") ||
           strstr(desc, "Pseudo") || strstr(desc, "Loopback") ||
           strstr(desc, "Teredo") || strstr(desc, "Tunnel") ||
           strstr(desc, "Bluetooth") || strstr(desc, "虚拟");
}

static int enum_join_ifaces(MicJoinIface *out, int cap, int include_ethernet)
{
    ULONG size = 0;
    IP_ADAPTER_ADDRESSES *buf;
    IP_ADAPTER_ADDRESSES *a;
    DWORD r;
    int n = 0;

    if (!out || cap <= 0) return -1;
    GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                                GAA_FLAG_SKIP_DNS_SERVER, NULL, NULL, &size);
    if (size == 0) return -1;
    buf = (IP_ADAPTER_ADDRESSES *)malloc(size);
    if (!buf) return -1;
    r = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                                        GAA_FLAG_SKIP_DNS_SERVER, NULL, buf, &size);
    if (r != NO_ERROR) { free(buf); return -1; }

    for (a = buf; a && n < cap; a = a->Next) {
        MicJoinIface *it;
        IP_ADAPTER_UNICAST_ADDRESS *u;
        unsigned other = 0xFFFFFFFFu, selfm = 0xFFFFFFFFu;
        int selfhas = 0;
        int wireless;
        if (a->IfType == IF_TYPE_IEEE80211) wireless = 1;
        else if (include_ethernet && a->IfType == IF_TYPE_ETHERNET_CSMACD) wireless = 0;
        else continue;
        {
            /* Virtual/tunnel/Bluetooth-PAN adapters are not real wired or
             * wireless radios; never list them as join candidates. */
            char desc[256];
            desc[0] = 0;
            to_utf8(a->Description, desc, (int)sizeof(desc));
            if (join_iface_is_virtual(desc)) continue;
        }
        it = &out[n];
        memset(it, 0, sizeof(*it));
        to_utf8(a->FriendlyName, it->name, (int)sizeof(it->name));
        snprintf(it->guid, sizeof(it->guid), "%s", a->AdapterName);
        it->index = a->IfIndex;
        it->wireless = wireless;
        it->connected = (a->OperStatus == IfOperStatusUp);
        for (u = a->FirstUnicastAddress; u; u = u->Next) {
            SOCKADDR_IN *sin;
            char ip[16];
            if (!u->Address.lpSockaddr || u->Address.lpSockaddr->sa_family != AF_INET) continue;
            sin = (SOCKADDR_IN *)u->Address.lpSockaddr;
            if (!InetNtopA(AF_INET, &sin->sin_addr, ip, sizeof(ip))) continue;
            if (strncmp(ip, "169.254.", 8) == 0) continue;
            snprintf(it->ipv4, sizeof(it->ipv4), "%s", ip);
            it->has_ipv4 = 1;
            break;
        }
        default_routes(a->IfIndex, &other, &selfm, &selfhas);
        /* A disconnected NIC cannot carry traffic.  Windows can leave a stale
         * default route behind after a Wi-Fi Direct session is rolled back;
         * that inert route must not permanently make the dedicated P2P NIC
         * unselectable (the user needs to be able to join again). */
        if (!it->connected) selfhas = 0;
        it->carries_default_route = selfhas;
        it->internet = selfhas && selfm <= other;
        n++;
    }
    free(buf);
    return n;
}

int mic_join_enum(MicJoinIface *out, int cap)
{
    return enum_join_ifaces(out, cap, 0);
}

int mic_join_enum_all(MicJoinIface *out, int cap)
{
    return enum_join_ifaces(out, cap, 1);
}

int mic_join_pick(const MicJoinIface *list, int count, const char *requested,
                  int allow_internet_override, int *out_index)
{
    int i;
    if (!list || count <= 0 || !requested || !*requested || !out_index)
        return MIC_JOIN_PICK_BAD_ARG;
    for (i = 0; i < count; i++) {
        if (strcmp(list[i].name, requested) != 0) continue;
        if (!list[i].wireless) return MIC_JOIN_PICK_NOT_WIRELESS;
        /* The product never selects a NIC that already carries any default
         * route (not merely the best/internet route): joining must not change
         * the current default route or touch the internet NIC.  The explicit
         * override exists only for the historical diagnostic CLI. */
        if ((list[i].carries_default_route || list[i].internet) &&
            !allow_internet_override)
            return MIC_JOIN_PICK_INTERNET_NIC;
        *out_index = i;
        return MIC_JOIN_PICK_OK;
    }
    return MIC_JOIN_PICK_NOT_FOUND;
}

static int xml_escape(const char *src, char *dst, int cap)
{
    int n = 0;
    const char *p;
    if (!src || !dst || cap <= 0) return -1;
    for (p = src; *p; p++) {
        const char *rep = NULL;
        switch (*p) {
        case '&': rep = "&amp;"; break;
        case '<': rep = "&lt;"; break;
        case '>': rep = "&gt;"; break;
        case '"': rep = "&quot;"; break;
        case '\'': rep = "&apos;"; break;
        default: break;
        }
        if (rep) {
            for (; *rep; rep++) { if (n + 1 >= cap) return -1; dst[n++] = *rep; }
        } else {
            if (n + 1 >= cap) return -1;
            dst[n++] = *p;
        }
    }
    dst[n] = 0;
    return 0;
}

int mic_join_profile_xml_named(const char *profile_name, const char *ssid,
                               const char *passphrase, int non_broadcast,
                               char *xml, int cap)
{
    char esc_name[1024], esc_ssid[512], esc_pass[512];
    size_t nl, sl, pl;
    int n;
    const char *p;

    if (!profile_name || !ssid || !passphrase || !xml || cap <= 0) return -1;
    nl = strlen(profile_name);
    sl = strlen(ssid);
    pl = strlen(passphrase);
    if (nl < 1 || nl > 255) return -1;
    if (sl < 1 || sl > 32) return -2;
    if (pl < 8 || pl > 63) return -3;
    for (p = passphrase; *p; p++)
        if ((unsigned char)*p < 0x20 || (unsigned char)*p > 0x7E) return -3;
    if (xml_escape(profile_name, esc_name, (int)sizeof(esc_name))) return -4;
    if (xml_escape(ssid, esc_ssid, (int)sizeof(esc_ssid))) return -4;
    if (xml_escape(passphrase, esc_pass, (int)sizeof(esc_pass))) return -4;

    n = snprintf(xml, cap,
        "<?xml version=\"1.0\"?>\r\n"
        "<WLANProfile xmlns=\"http://www.microsoft.com/networking/WLAN/profile/v1\">\r\n"
        "  <name>%s</name>\r\n"
        "  <SSIDConfig><SSID><name>%s</name></SSID>%s</SSIDConfig>\r\n"
        "  <connectionType>ESS</connectionType>\r\n"
        "  <connectionMode>manual</connectionMode>\r\n"
        "  <autoSwitch>false</autoSwitch>\r\n"
        "  <MSM><security>\r\n"
        "    <authEncryption>\r\n"
        "      <authentication>WPA2PSK</authentication>\r\n"
        "      <encryption>AES</encryption>\r\n"
        "      <useOneX>false</useOneX>\r\n"
        "    </authEncryption>\r\n"
        "    <sharedKey>\r\n"
        "      <keyType>passPhrase</keyType>\r\n"
        "      <protected>false</protected>\r\n"
        "      <keyMaterial>%s</keyMaterial>\r\n"
        "    </sharedKey>\r\n"
        "  </security></MSM>\r\n"
        "</WLANProfile>\r\n",
        esc_name, esc_ssid,
        non_broadcast ? "<nonBroadcast>true</nonBroadcast>" : "",
        esc_pass);
    if (n < 0 || n >= cap) return -5;
    return 0;
}

int mic_join_profile_xml(const char *ssid, const char *passphrase, int non_broadcast,
                         char *xml, int cap)
{
    /* Legacy callers used the SSID as the profile name.  The product path uses
     * mic_join_profile_xml_named() with its own per-attempt profile name. */
    return mic_join_profile_xml_named(ssid, ssid, passphrase, non_broadcast, xml, cap);
}

int mic_join_route_needs_metric(unsigned primary_metric, unsigned p2p_metric,
                                unsigned *new_metric)
{
    unsigned m;
    if (!new_metric) return -1;
    if (primary_metric == 0xFFFFFFFFu) { *new_metric = p2p_metric; return 0; }
    if (p2p_metric > primary_metric) { *new_metric = p2p_metric; return 0; }
    m = (primary_metric > p2p_metric ? primary_metric : p2p_metric) + 50;
    if (m <= primary_metric) { /* overflow guard */
        m = (primary_metric < 0xFFFFFFFFu) ? primary_metric + 1 : primary_metric;
    }
    *new_metric = m;
    return 1;
}

int mic_join_firewall_rule_name(unsigned port, char *name, int cap)
{
    int n;
    if (!name || cap <= 0 || port < 1 || port > 65535) return -1;
    n = snprintf(name, cap, "MicLink-Direct-UDP-%u", port);
    if (n < 0 || n >= cap) return -1;
    return 0;
}

int mic_join_firewall_scope(const char *subnet, char *out, int cap)
{
    char ip[32];
    const char *slash;
    size_t n;
    unsigned addr, a, b;
    int prefix;
    if (!subnet || !out || cap <= 0) return -1;
    if (!strcmp(subnet, "any") || !strcmp(subnet, "*") ||
        !strcmp(subnet, "0.0.0.0/0") || !strcmp(subnet, "0.0.0.0")) return -2;
    slash = strchr(subnet, '/');
    if (!slash) return -3;
    n = (size_t)(slash - subnet);
    if (n == 0 || n >= sizeof(ip)) return -3;
    memcpy(ip, subnet, n);
    ip[n] = 0;
    if (!parse_ipv4(ip, &addr)) return -3;
    prefix = atoi(slash + 1);
    if (prefix < 8 || prefix > 32) return -4;
    a = (addr >> 24) & 0xFFu;
    b = (addr >> 16) & 0xFFu;
    /* Restrict the rule to a private/group subnet, never a public address. */
    if (!(a == 10 || (a == 172 && b >= 16 && b <= 31) || (a == 192 && b == 168))) return -5;
    if ((int)strlen(subnet) >= cap) return -6;
    strcpy(out, subnet);
    return 0;
}

int mic_join_rollback_plan(const MicJoinChanges *changes, int *actions, int cap)
{
    int n = 0;
    if (!changes || !actions || cap <= 0) return -1;
    if (changes->profile_added) {
        if (n < cap) actions[n++] = MIC_JOIN_RB_DISCONNECT;
        if (n < cap) actions[n++] = MIC_JOIN_RB_DELETE_PROFILE;
    }
    if (changes->firewall_added && n < cap) actions[n++] = MIC_JOIN_RB_DELETE_FIREWALL;
    if (changes->metric_changed && n < cap) actions[n++] = MIC_JOIN_RB_RESTORE_METRIC;
    return n;
}

/* ------------------------------------------------------------ runtime */

/* ---- Real system seam: IPv4/prefix/gateway, route metric, firewall ---- */

static int real_query_ipv4(unsigned index, char *ipv4, int ipv4cap, unsigned *prefix,
                           char *gateway, int gatewaycap)
{
    ULONG size = 0;
    IP_ADAPTER_ADDRESSES *buf, *a;
    DWORD r;
    int found = 0;

    if (ipv4 && ipv4cap > 0) ipv4[0] = 0;
    if (gateway && gatewaycap > 0) gateway[0] = 0;
    if (prefix) *prefix = 0;
    r = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                                     GAA_FLAG_SKIP_DNS_SERVER, NULL, NULL, &size);
    if (r != ERROR_BUFFER_OVERFLOW || size == 0) return 0;
    buf = (IP_ADAPTER_ADDRESSES *)malloc(size);
    if (!buf) return -1;
    r = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                                     GAA_FLAG_SKIP_DNS_SERVER, NULL, buf, &size);
    if (r != NO_ERROR) { free(buf); return -1; }
    for (a = buf; a; a = a->Next) {
        IP_ADAPTER_UNICAST_ADDRESS *u;
        if (a->IfIndex != index) continue;
        for (u = a->FirstUnicastAddress; u; u = u->Next) {
            SOCKADDR_IN *sin;
            char ip[16];
            if (!u->Address.lpSockaddr || u->Address.lpSockaddr->sa_family != AF_INET) continue;
            sin = (SOCKADDR_IN *)u->Address.lpSockaddr;
            if (!InetNtopA(AF_INET, &sin->sin_addr, ip, sizeof(ip))) continue;
            if (strncmp(ip, "169.254.", 8) == 0) continue;
            if (ipv4 && ipv4cap > 0) snprintf(ipv4, (size_t)ipv4cap, "%s", ip);
            if (prefix) *prefix = (unsigned)u->OnLinkPrefixLength;
            found = 1;
            break;
        }
        break;
    }
    free(buf);
    if (found && gateway && gatewaycap > 0) {
        PMIB_IPFORWARD_TABLE2 table = NULL;
        if (GetIpForwardTable2(AF_INET, &table) == NO_ERROR && table) {
            unsigned best = 0xFFFFFFFFu;
            char bestgw[16] = {0};
            ULONG i;
            for (i = 0; i < table->NumEntries; i++) {
                MIB_IPFORWARD_ROW2 *row = &table->Table[i];
                unsigned eff;
                char gws[16];
                if (row->DestinationPrefix.PrefixLength != 0) continue;
                if (row->NextHop.si_family != AF_INET) continue;
                if (row->NextHop.Ipv4.sin_addr.S_un.S_addr == 0) continue;
                if (row->InterfaceIndex != index) continue;
                if (!InetNtopA(AF_INET, &row->NextHop.Ipv4.sin_addr, gws, sizeof(gws))) continue;
                eff = row->Metric + interface_metric(row->InterfaceIndex);
                if (eff < best) {
                    best = eff;
                    snprintf(bestgw, sizeof(bestgw), "%s", gws);
                }
            }
            FreeMibTable(table);
            if (bestgw[0]) snprintf(gateway, (size_t)gatewaycap, "%s", bestgw);
        }
    }
    return found ? 1 : 0;
}

static int real_default_routes(unsigned self_index, unsigned *other_metric,
                               unsigned *self_metric, int *self_has)
{
    return default_routes(self_index, other_metric, self_metric, self_has);
}

static int real_get_metric(unsigned index, unsigned *metric)
{
    MIB_IPINTERFACE_ROW row;
    if (!metric) return -1;
    memset(&row, 0, sizeof(row));
    row.Family = AF_INET;
    row.InterfaceIndex = index;
    if (GetIpInterfaceEntry(&row) != NO_ERROR) return -1;
    *metric = row.Metric;
    return 0;
}

static int real_set_metric(unsigned index, unsigned metric)
{
    MIB_IPINTERFACE_ROW row;
    memset(&row, 0, sizeof(row));
    row.Family = AF_INET;
    row.InterfaceIndex = index;
    if (GetIpInterfaceEntry(&row) != NO_ERROR) return -1;
    row.Metric = metric;
    return SetIpInterfaceEntry(&row) == NO_ERROR ? 0 : -1;
}

static void real_sleep_ms(unsigned ms) { Sleep(ms); }

static BSTR bstr_from_utf8(const char *s)
{
    int n;
    wchar_t *w;
    BSTR b = NULL;
    if (!s) return NULL;
    n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (n <= 0) return NULL;
    w = (wchar_t *)malloc((size_t)n * sizeof(wchar_t));
    if (!w) return NULL;
    if (MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n) > 0) b = SysAllocString(w);
    free(w);
    return b;
}

static int firewall_get_rules(INetFwRules **out, int *com_inited, char *error, int cap)
{
    HRESULT hr;
    INetFwPolicy2 *policy = NULL;
    *out = NULL;
    *com_inited = 0;
    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (SUCCEEDED(hr)) *com_inited = 1;
    else if (hr != RPC_E_CHANGED_MODE) {
        snprintf(error, (size_t)cap, "COM 初始化失败 HRESULT=0x%08lX", (unsigned long)hr);
        return -1;
    }
    hr = CoCreateInstance(&CLSID_NetFwPolicy2, NULL, CLSCTX_INPROC_SERVER,
                          &IID_INetFwPolicy2, (void **)&policy);
    if (FAILED(hr) || !policy) {
        if (*com_inited) CoUninitialize();
        *com_inited = 0;
        snprintf(error, (size_t)cap, "无法访问 Windows 防火墙策略 HRESULT=0x%08lX",
                 (unsigned long)hr);
        return -1;
    }
    hr = policy->lpVtbl->get_Rules(policy, out);
    policy->lpVtbl->Release(policy);
    if (FAILED(hr) || !*out) {
        if (*com_inited) CoUninitialize();
        *com_inited = 0;
        snprintf(error, (size_t)cap, "无法读取 Windows 防火墙规则 HRESULT=0x%08lX",
                 (unsigned long)hr);
        return -1;
    }
    return 0;
}

static void firewall_put_rules(INetFwRules *rules, int com_inited)
{
    if (rules) rules->lpVtbl->Release(rules);
    if (com_inited) CoUninitialize();
}

static int firewall_item_missing(HRESULT hr)
{
    return hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) ||
           hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND) ||
           hr == HRESULT_FROM_WIN32(ERROR_UNKNOWN_PROPERTY);
}

/* Windows Firewall COM API only: no netsh / PowerShell / helper process. */
static int real_firewall_exists(const char *rule_name, int *exists, char *error, int cap)
{
    INetFwRules *rules = NULL;
    INetFwRule *rule = NULL;
    BSTR name;
    HRESULT hr;
    int com_inited = 0;
    if (!rule_name || !exists) return -1;
    *exists = 0;
    if (firewall_get_rules(&rules, &com_inited, error, cap)) return -1;
    name = bstr_from_utf8(rule_name);
    if (!name) {
        snprintf(error, (size_t)cap, "防火墙规则名转换失败");
        firewall_put_rules(rules, com_inited);
        return -1;
    }
    hr = rules->lpVtbl->Item(rules, name, &rule);
    SysFreeString(name);
    if (SUCCEEDED(hr) && rule) {
        *exists = 1;
        rule->lpVtbl->Release(rule);
    } else if (firewall_item_missing(hr)) {
        *exists = 0;
    } else {
        snprintf(error, (size_t)cap, "读取防火墙规则失败 HRESULT=0x%08lX",
                 (unsigned long)hr);
        firewall_put_rules(rules, com_inited);
        return -1;
    }
    firewall_put_rules(rules, com_inited);
    return 0;
}

static int real_firewall_apply(const char *rule_name, const char *subnet,
                               unsigned port, int add, char *error, int cap)
{
    INetFwRules *rules = NULL;
    BSTR bname = NULL;
    HRESULT hr = S_OK;
    int com_inited = 0;
    if (!rule_name || !subnet) return -1;
    if (firewall_get_rules(&rules, &com_inited, error, cap)) return -1;
    bname = bstr_from_utf8(rule_name);
    if (!bname) {
        snprintf(error, (size_t)cap, "防火墙规则名转换失败");
        firewall_put_rules(rules, com_inited);
        return -1;
    }
    if (add) {
        INetFwRule *rule = NULL;
        BSTR bdesc = NULL, bports = NULL, bscope = NULL;
        char port_text[16];
        snprintf(port_text, sizeof(port_text), "%u", port);
        hr = CoCreateInstance(&CLSID_NetFwRule, NULL, CLSCTX_INPROC_SERVER,
                              &IID_INetFwRule, (void **)&rule);
        if (SUCCEEDED(hr) && rule) {
            bdesc = bstr_from_utf8("MicLink 无线直连加入（本次会话）");
            bports = bstr_from_utf8(port_text);
            bscope = bstr_from_utf8(subnet);
            if (!bdesc || !bports || !bscope) hr = E_OUTOFMEMORY;
        }
        if (SUCCEEDED(hr) && rule) hr = rule->lpVtbl->put_Name(rule, bname);
        if (SUCCEEDED(hr)) hr = rule->lpVtbl->put_Description(rule, bdesc);
        if (SUCCEEDED(hr)) hr = rule->lpVtbl->put_Enabled(rule, VARIANT_TRUE);
        if (SUCCEEDED(hr)) hr = rule->lpVtbl->put_Direction(rule, NET_FW_RULE_DIR_IN);
        if (SUCCEEDED(hr)) hr = rule->lpVtbl->put_Action(rule, NET_FW_ACTION_ALLOW);
        if (SUCCEEDED(hr)) hr = rule->lpVtbl->put_Protocol(rule, NET_FW_IP_PROTOCOL_UDP);
        if (SUCCEEDED(hr)) hr = rule->lpVtbl->put_LocalPorts(rule, bports);
        if (SUCCEEDED(hr)) hr = rule->lpVtbl->put_RemoteAddresses(rule, bscope);
        if (SUCCEEDED(hr)) hr = rule->lpVtbl->put_Profiles(rule, NET_FW_PROFILE2_ALL);
        if (SUCCEEDED(hr)) hr = rules->lpVtbl->Add(rules, rule);
        if (rule) rule->lpVtbl->Release(rule);
        if (bdesc) SysFreeString(bdesc);
        if (bports) SysFreeString(bports);
        if (bscope) SysFreeString(bscope);
        if (FAILED(hr)) {
            snprintf(error, (size_t)cap,
                     "添加防火墙规则 %s 失败（需要管理员权限？HRESULT=0x%08lX）",
                     rule_name, (unsigned long)hr);
            SysFreeString(bname);
            firewall_put_rules(rules, com_inited);
            return -3;
        }
    } else {
        INetFwRule *rule = NULL;
        hr = rules->lpVtbl->Item(rules, bname, &rule);
        if (SUCCEEDED(hr) && rule) {
            rule->lpVtbl->Release(rule);
            hr = rules->lpVtbl->Remove(rules, bname);
        } else if (firewall_item_missing(hr)) {
            hr = S_OK; /* already gone: directed cleanup is idempotent */
        }
        if (FAILED(hr)) {
            snprintf(error, (size_t)cap,
                     "删除防火墙规则 %s 失败（需要管理员权限？HRESULT=0x%08lX）",
                     rule_name, (unsigned long)hr);
            SysFreeString(bname);
            firewall_put_rules(rules, com_inited);
            return -3;
        }
    }
    SysFreeString(bname);
    firewall_put_rules(rules, com_inited);
    return 0;
}

static int real_iface_link_up(unsigned index, const char *guid);

#ifdef MICLINK_JOIN_TEST
static const MicJoinSystemApi k_real_system_api = {
    real_query_ipv4, real_default_routes, real_get_metric, real_set_metric,
    real_sleep_ms, real_firewall_apply, real_firewall_exists, mic_join_enum,
    real_iface_link_up
};
#endif
static MicJoinSystemApi g_sys = {
    real_query_ipv4, real_default_routes, real_get_metric, real_set_metric,
    real_sleep_ms, real_firewall_apply, real_firewall_exists, mic_join_enum,
    real_iface_link_up
};
#ifdef MICLINK_JOIN_TEST
void mic_join_set_system_api(const MicJoinSystemApi *api)
{
    g_sys = api ? *api : k_real_system_api;
}
#endif

int mic_join_enumerate(MicJoinIface *out, int cap)
{
    if (!g_sys.enum_ifaces) return -1;
    return g_sys.enum_ifaces(out, cap);
}

int mic_join_interface_info(unsigned index, char *ipv4, int ipv4cap,
                            unsigned *prefix, char *gateway, int gatewaycap)
{
    char ip[16] = {0}, gw[16] = {0};
    unsigned pfx = 0, parsed = 0;
    int r;
    if (!ipv4 || ipv4cap <= 0) return -1;
    ipv4[0] = 0;
    if (prefix) *prefix = 0;
    if (gateway && gatewaycap > 0) gateway[0] = 0;
    r = g_sys.query_ipv4(index, ip, (int)sizeof(ip), &pfx, gw, (int)sizeof(gw));
    if (r != 1) return r;
    if (!ip[0] || !parse_ipv4(ip, &parsed)) return -1;
    if ((int)strlen(ip) >= ipv4cap) return -1;
    strcpy(ipv4, ip);
    if (prefix) *prefix = pfx;
    if (gateway && gatewaycap > 0) {
        if ((int)strlen(gw) >= gatewaycap) return -1;
        strcpy(gateway, gw);
    }
    return 1;
}

const char *mic_join_pick_reason(int code)
{
    switch (code) {
    case MIC_JOIN_PICK_OK: return "可以使用所选无线网卡";
    case MIC_JOIN_PICK_BAD_ARG: return "请填写手机组名、口令并选择本机无线网卡";
    case MIC_JOIN_PICK_NOT_FOUND: return "找不到所选无线网卡";
    case MIC_JOIN_PICK_NOT_WIRELESS: return "所选网卡不是无线网卡";
    case MIC_JOIN_PICK_INTERNET_NIC: return "所选网卡承载默认路由或正在上网，不能用于加入手机组";
    default: return "无法使用所选无线网卡";
    }
}

int mic_join_subnet_cidr(const char *ipv4, unsigned prefix, char *out, int cap)
{
    unsigned addr, mask, net;
    int n;
    if (!ipv4 || !out || cap <= 0) return -1;
    if (!parse_ipv4(ipv4, &addr) || prefix < 8 || prefix > 32) return -1;
    mask = prefix == 32 ? 0xFFFFFFFFu : (0xFFFFFFFFu << (32 - prefix));
    net = addr & mask;
    n = snprintf(out, (size_t)cap, "%u.%u.%u.%u/%u",
                 (net >> 24) & 0xFFu, (net >> 16) & 0xFFu,
                 (net >> 8) & 0xFFu, net & 0xFFu, prefix);
    return (n >= 0 && n < cap) ? 0 : -2;
}

int mic_join_firewall_apply(const char *subnet, unsigned port, int add,
                            char *error, int cap)
{
    char name[128], scope[64];
    int exists = 0, rc;
    if (error && cap > 0) error[0] = 0;
    if (mic_join_firewall_rule_name(port, name, (int)sizeof(name))) {
        if (error && cap > 0) snprintf(error, (size_t)cap, "防火墙规则名/端口无效");
        return -1;
    }
    if (mic_join_firewall_scope(subnet, scope, (int)sizeof(scope))) {
        if (error && cap > 0)
            snprintf(error, (size_t)cap,
                     "防火墙远端作用域必须是私网/组子网（例如 192.168.49.0/24）");
        return -2;
    }
    if (add) {
        if (g_sys.firewall_exists(name, &exists, error, cap) != 0) return -3;
        if (exists) {
            if (error && cap > 0)
                snprintf(error, (size_t)cap, "防火墙规则 %s 已存在，未覆盖", name);
            return -4;
        }
    }
    rc = g_sys.firewall_apply(name, scope, port, add, error, cap);
    if (rc != 0) {
        if (error && cap > 0 && !error[0])
            snprintf(error, (size_t)cap, "%s防火墙规则失败（代码 %d）",
                     add ? "创建" : "删除", rc);
        return -3;
    }
    return 0;
}

static int parse_guid(const char *s, GUID *g)
{
    wchar_t w[64];
    if (!s || !g || to_wide(s, w, 64)) return -1;
    return CLSIDFromString(w, g) == S_OK ? 0 : -1;
}

/* 2.4 GHz-only radios report legacy 2.4 PHYs and possibly HT (802.11n).
 * Any 5 GHz-capable PHY (a/ac) or newer multi-band PHY (ax/be) makes the
 * answer UNKNOWN, never a compatibility claim. */
static int phy_is_24ghz_class(int phy)
{
    switch (phy) {
    case dot11_phy_type_fhss:
    case dot11_phy_type_dsss:
    case dot11_phy_type_irbaseband:
    case dot11_phy_type_hrdsss:
    case dot11_phy_type_erp:
    case dot11_phy_type_ht:
        return 1;
    default:
        /* VHT/HE/EHT etc. can operate on multiple bands; the WLAN API does
         * not say which ones this radio really supports, so stay unknown. */
        return 0;
    }
}

int mic_join_band_hint(const char *guid)
{
    GUID want;
    HANDLE h = NULL;
    DWORD neg = 0, r;
    PWLAN_INTERFACE_INFO_LIST list = NULL;
    int band = MIC_JOIN_BAND_UNKNOWN;
    if (!guid || parse_guid(guid, &want) != 0) return band;
    r = WlanOpenHandle(2, NULL, &neg, &h);
    if (r != ERROR_SUCCESS || !h) return band;
    r = WlanEnumInterfaces(h, NULL, &list);
    if (r == ERROR_SUCCESS && list) {
        DWORD i;
        for (i = 0; i < list->dwNumberOfItems; i++) {
            if (memcmp(&list->InterfaceInfo[i].InterfaceGuid, &want, sizeof(want)) == 0) {
                PWLAN_INTERFACE_CAPABILITY cap = NULL;
                if (WlanGetInterfaceCapability(h, &want, NULL, &cap) == ERROR_SUCCESS && cap) {
                    DWORD j;
                    if (cap->dwNumberOfSupportedPhys > 0 &&
                        cap->dwNumberOfSupportedPhys <=
                            (DWORD)(sizeof(cap->dot11PhyTypes) / sizeof(cap->dot11PhyTypes[0]))) {
                        int only24 = 1;
                        for (j = 0; j < cap->dwNumberOfSupportedPhys; j++) {
                            if (!phy_is_24ghz_class((int)cap->dot11PhyTypes[j])) {
                                only24 = 0;
                                break;
                            }
                        }
                        if (only24) band = MIC_JOIN_BAND_24_ONLY;
                    }
                    WlanFreeMemory(cap);
                }
                break;
            }
        }
    }
    if (list) WlanFreeMemory(list);
    WlanCloseHandle(h, NULL);
    return band;
}

/* A stale IPv4 address can survive a previous P2P disconnect.  Verify the
 * selected interface is actually link-up before accepting its address.  If the
 * interface cannot be matched (test doubles use synthetic GUIDs), stay
 * optimistic and keep the IPv4-only behavior. */
static int real_iface_link_up(unsigned index, const char *guid)
{
    ULONG size = 0;
    IP_ADAPTER_ADDRESSES *buf, *a;
    DWORD r;
    int up = 1;
    (void)index;
    if (!guid || !guid[0]) return 1;
    GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                                 GAA_FLAG_SKIP_DNS_SERVER, NULL, NULL, &size);
    if (!size) return 1;
    buf = (IP_ADAPTER_ADDRESSES *)malloc(size);
    if (!buf) return 1;
    r = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                                         GAA_FLAG_SKIP_DNS_SERVER, NULL, buf, &size);
    if (r != NO_ERROR) { free(buf); return 1; }
    for (a = buf; a; a = a->Next) {
        if (a->AdapterName && lstrcmpiA(a->AdapterName, guid) == 0) {
            up = (a->OperStatus == IfOperStatusUp);
            break;
        }
    }
    free(buf);
    return up;
}

/* Real WLAN API used by default.  A test may replace this through
 * mic_join_set_wlan_api() (compiled only with MICLINK_JOIN_TEST). */
#ifdef MICLINK_JOIN_TEST
static const MicJoinWlanApi k_real_wlan_api = {
    WlanOpenHandle, WlanCloseHandle, WlanSetProfile, WlanConnect,
    WlanQueryInterface, WlanDisconnect, WlanDeleteProfile, WlanFreeMemory
};
#endif
static MicJoinWlanApi g_wlan = {
    WlanOpenHandle, WlanCloseHandle, WlanSetProfile, WlanConnect,
    WlanQueryInterface, WlanDisconnect, WlanDeleteProfile, WlanFreeMemory
};
#ifdef MICLINK_JOIN_TEST
void mic_join_set_wlan_api(const MicJoinWlanApi *api)
{
    g_wlan = api ? *api : k_real_wlan_api;
}
#endif

static int join_cancel_pending(const volatile LONG *cancel)
{
    return cancel && InterlockedCompareExchange((volatile LONG *)cancel, 0, 0) != 0;
}

static void join_canceled_error(char *error, int cap)
{
    if (error && cap > 0) snprintf(error, (size_t)cap, "已取消加入");
}

int mic_join_connect_ex(const MicJoinIface *nic, const char *ssid, const char *passphrase,
                        int non_broadcast, int allow_internet_override,
                        const volatile LONG *cancel, MicJoinChanges *changes,
                        char *ipv4, int ipv4cap, char *error, int cap)
{
    char xml[2048];
    wchar_t wxml[2048], wprofile[128];
    static LONG profile_seq;
    GUID g;
    HANDLE h = NULL;
    DWORD neg = 0, r, reason = 0;
    DOT11_SSID dot;
    WLAN_CONNECTION_PARAMETERS p;
    int got = 0, i;

    if (error && cap > 0) error[0] = 0;
    if (ipv4 && ipv4cap > 0) ipv4[0] = 0;
    if (!nic || !ssid || !passphrase || !changes) {
        if (error && cap > 0) snprintf(error, (size_t)cap, "参数错误");
        return -1;
    }
    memset(changes, 0, sizeof(*changes));
    if (join_cancel_pending(cancel)) {
        join_canceled_error(error, cap);
        return -12;
    }
    if (!nic->wireless) {
        if (error && cap > 0) snprintf(error, (size_t)cap, "所选接口不是无线网卡");
        return -10;
    }
    if ((nic->carries_default_route || nic->internet) && !allow_internet_override) {
        if (error && cap > 0)
            snprintf(error, (size_t)cap,
                "所选网卡承载默认路由或正在上网，不能用于加入手机组"
                "（不会改变默认路由或断开上网网卡）");
        return -11;
    }

    /* Each attempt owns a fresh profile name: the SSID (and any pre-existing
     * profile with that name) is never overwritten or deleted by rollback. */
    {
        LONG seq = InterlockedIncrement(&profile_seq);
        snprintf(changes->profile_name, sizeof(changes->profile_name),
                 "MicLink-Join-%08lX-%08lX",
                 (unsigned long)GetCurrentProcessId(),
                 (unsigned long)(GetTickCount() ^ ((unsigned long)seq << 16)));
    }
    if (mic_join_profile_xml_named(changes->profile_name, ssid, passphrase, non_broadcast,
                                   xml, (int)sizeof(xml))) {
        if (error && cap > 0)
            snprintf(error, (size_t)cap, "WPA2-PSK profile XML 生成失败（SSID 或口令不合法）");
        return -2;
    }
    if (parse_guid(nic->guid, &g)) {
        if (error && cap > 0) snprintf(error, (size_t)cap, "接口 GUID 无效");
        return -3;
    }
    r = g_wlan.open(2, NULL, &neg, &h);
    if (r != ERROR_SUCCESS || !h) {
        if (error && cap > 0)
            snprintf(error, (size_t)cap, "WLAN 服务不可用 (%lu)", (unsigned long)r);
        return -4;
    }
    to_wide(xml, wxml, 2048);
    if (to_wide(changes->profile_name, wprofile, 128)) {
        if (error && cap > 0) snprintf(error, (size_t)cap, "profile 名称无效");
        g_wlan.close(h, NULL);
        return -3;
    }

    /* Official signature: ..., bOverwrite, pReserved, pdwReasonCode.  Use
     * bOverwrite=FALSE so a name collision can never overwrite a profile this
     * attempt does not own. */
    r = g_wlan.set_profile(h, &g, 0, wxml, NULL, FALSE, NULL, &reason);
    if (r != ERROR_SUCCESS) {
        if (error && cap > 0)
            snprintf(error, (size_t)cap,
                     "添加本次尝试的 profile 到所选接口失败 (%lu, reason=%lu)%s",
                     (unsigned long)r, (unsigned long)reason,
                     r == ERROR_ALREADY_EXISTS ? "；同名 profile 已存在，未覆盖" : "");
        g_wlan.close(h, NULL);
        return -5;
    }
    changes->profile_added = 1;

    memset(&dot, 0, sizeof(dot));
    {
        size_t sl = strlen(ssid);
        if (sl > 32) sl = 32;
        dot.uSSIDLength = (ULONG)sl;
        memcpy(dot.ucSSID, ssid, sl);
    }
    memset(&p, 0, sizeof(p));
    p.wlanConnectionMode = wlan_connection_mode_profile;
    p.strProfile = wprofile;
    p.pDot11Ssid = &dot;
    p.dot11BssType = dot11_BSS_type_any;
    r = g_wlan.connect(h, &g, &p, NULL);
    if (r != ERROR_SUCCESS) {
        if (error && cap > 0)
            snprintf(error, (size_t)cap, "发起 WPA2-PSK 关联失败 (%lu)", (unsigned long)r);
        g_wlan.close(h, NULL);
        return -6;
    }

    /* Bounded wait for an IPv4 address on the selected interface (20 s).
     * A stale IPv4 address can survive a previous P2P disconnect; require the
     * WLAN connection state to actually be connected before accepting it.
     * If the platform cannot report connection state (test doubles / old
     * drivers), keep the IPv4-only behavior. */
    for (i = 0; i < 100 && !got; i++) {
        char candidate[16] = {0}, gw[16] = {0};
        unsigned pfx = 0;
        int q;
        if (join_cancel_pending(cancel)) {
            join_canceled_error(error, cap);
            g_wlan.close(h, NULL);
            return -12;
        }
        if (g_sys.iface_link_up && !g_sys.iface_link_up(nic->index, nic->guid)) {
            g_sys.sleep_ms(200);
            continue;
        }
        q = g_sys.query_ipv4(nic->index, candidate, (int)sizeof(candidate),
                             &pfx, gw, (int)sizeof(gw));
        if (q == 1 && candidate[0]) {
            got = 1;
            if (ipv4 && ipv4cap > 0) snprintf(ipv4, (size_t)ipv4cap, "%s", candidate);
            break;
        }
        g_sys.sleep_ms(200);
    }
    if (join_cancel_pending(cancel)) {
        join_canceled_error(error, cap);
        g_wlan.close(h, NULL);
        return -12;
    }
    if (!got) {
        int connected = 0;
        WLAN_CONNECTION_ATTRIBUTES *ca = NULL;
        DWORD sz = sizeof(*ca);
        WLAN_OPCODE_VALUE_TYPE vt;
        for (i = 0; i < 50 && !connected; i++) {
            if (join_cancel_pending(cancel)) {
                join_canceled_error(error, cap);
                g_wlan.close(h, NULL);
                return -12;
            }
            sz = sizeof(*ca);
            r = g_wlan.query_interface(h, &g, wlan_intf_opcode_current_connection, NULL, &sz,
                                       (PVOID *)&ca, &vt);
            if (r == ERROR_SUCCESS && ca) {
                if (ca->isState == wlan_interface_state_connected) connected = 1;
                g_wlan.free_memory(ca);
                ca = NULL;
            }
            if (!connected) g_sys.sleep_ms(200);
        }
        if (error && cap > 0)
            snprintf(error, (size_t)cap, connected
                ? "已关联但未获得 IPv4（DHCP 失败）"
                : "扫描不到 SSID 或关联失败（频段/隐藏/口令/接口能力）");
        g_wlan.close(h, NULL);
        return connected ? -8 : -7;
    }

    /* Never touch the internet NIC.  Only when the P2P default route would
     * win (metric <= internet default metric) raise the selected NIC metric. */
    {
        unsigned other = 0xFFFFFFFFu, selfm = 0xFFFFFFFFu, nm = 0;
        int selfhas = 0;
        if (g_sys.default_routes(nic->index, &other, &selfm, &selfhas) != 0) {
            if (error && cap > 0)
                snprintf(error, (size_t)cap,
                         "无法检查默认路由，未继续加入（不会冒险改变默认路由）");
            g_wlan.close(h, NULL);
            return -13;
        }
        if (selfhas && mic_join_route_needs_metric(other, selfm, &nm) == 1) {
            unsigned orig = 0;
            if (g_sys.get_metric(nic->index, &orig) != 0 ||
                g_sys.set_metric(nic->index, nm) != 0) {
                if (error && cap > 0)
                    snprintf(error, (size_t)cap,
                        "P2P 默认路由 metric 低于上网主路由，且调整所选接口 metric 失败");
                g_wlan.close(h, NULL);
                return -9;
            }
            changes->metric_changed = 1;
            changes->original_metric = orig;
        }
    }
    g_wlan.close(h, NULL);
    return 0;
}

int mic_join_connect(const MicJoinIface *nic, const char *ssid, const char *passphrase,
                     int non_broadcast, int allow_internet_override, MicJoinChanges *changes,
                     char *ipv4, int ipv4cap, char *error, int cap)
{
    return mic_join_connect_ex(nic, ssid, passphrase, non_broadcast, allow_internet_override,
                               NULL, changes, ipv4, ipv4cap, error, cap);
}

int mic_join_rollback(const MicJoinIface *nic, const char *ssid,
                      const MicJoinChanges *changes, char *error, int cap)
{
    int rc = 0;
    GUID g;
    if (error && cap > 0) error[0] = 0;
    if (!nic || !changes) return -1;
    if (parse_guid(nic->guid, &g)) {
        if (error && cap > 0) snprintf(error, (size_t)cap, "接口 GUID 无效");
        return -2;
    }
    if (changes->profile_added) {
        HANDLE h = NULL;
        DWORD neg = 0;
        if (g_wlan.open(2, NULL, &neg, &h) == ERROR_SUCCESS && h) {
            wchar_t wname[256];
            const char *profile = changes->profile_name[0] ? changes->profile_name
                                                            : (ssid ? ssid : "");
            if (to_wide(profile, wname, 256)) {
                rc = -3;
            } else {
                DWORD dr = g_wlan.disconnect(h, &g, NULL);   /* selected interface only */
                DWORD rr;
                (void)dr; /* already disconnected is fine; deletion proves ownership */
                rr = g_wlan.delete_profile(h, &g, wname, NULL); /* only our profile */
                if (rr != ERROR_SUCCESS && rr != ERROR_NOT_FOUND) rc = -3;
            }
            g_wlan.close(h, NULL);
        } else {
            rc = -3;
        }
    }
    if (changes->firewall_added && changes->media_port) {
        char e[160] = {0};
        if (mic_join_firewall_apply(changes->firewall_subnet, changes->media_port, 0,
                                    e, (int)sizeof(e))) rc = -4;
    }
    if (changes->metric_changed) {
        if (g_sys.set_metric(nic->index, changes->original_metric) != 0) rc = -5;
    }
    if (rc && error && cap > 0)
        snprintf(error, (size_t)cap, "定向回滚部分失败（%d）", rc);
    return rc;
}
