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
#include <winsock2.h>
#include <windows.h>
#include <wlanapi.h>
#include <wlantypes.h>
#include <netioapi.h>
#include <iphlpapi.h>
#include <ws2tcpip.h>
#include <objbase.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "join.h"

#ifndef IF_TYPE_IEEE80211
#define IF_TYPE_IEEE80211 71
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

int mic_join_enum(MicJoinIface *out, int cap)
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
        if (a->IfType != IF_TYPE_IEEE80211) continue;
        {
            /* The Microsoft Wi-Fi Direct Virtual Adapter is not a real radio
             * (it stays disconnected); never offer it as a P2P candidate. */
            char desc[256];
            to_utf8(a->Description, desc, (int)sizeof(desc));
            if (strstr(desc, "Virtual") || strstr(desc, "virtual") || strstr(desc, "虚拟"))
                continue;
        }
        it = &out[n];
        memset(it, 0, sizeof(*it));
        to_utf8(a->FriendlyName, it->name, (int)sizeof(it->name));
        snprintf(it->guid, sizeof(it->guid), "%s", a->AdapterName);
        it->index = a->IfIndex;
        it->wireless = 1;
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
        it->carries_default_route = selfhas;
        it->internet = selfhas && selfm <= other;
        n++;
    }
    free(buf);
    return n;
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
        /* A valid P2P NIC may also carry a higher-metric default route from the
         * phone's DHCP.  Only refuse the NIC that currently carries the best
         * (internet) default route. */
        if (list[i].internet && !allow_internet_override)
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

int mic_join_profile_xml(const char *ssid, const char *passphrase, int non_broadcast,
                         char *xml, int cap)
{
    char esc_ssid[512], esc_pass[512];
    size_t sl, pl;
    int n;
    const char *p;

    if (!ssid || !passphrase || !xml || cap <= 0) return -1;
    sl = strlen(ssid);
    pl = strlen(passphrase);
    if (sl < 1 || sl > 32) return -2;
    if (pl < 8 || pl > 63) return -3;
    for (p = passphrase; *p; p++)
        if ((unsigned char)*p < 0x20 || (unsigned char)*p > 0x7E) return -3;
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
        esc_ssid, esc_ssid,
        non_broadcast ? "<nonBroadcast>true</nonBroadcast>" : "",
        esc_pass);
    if (n < 0 || n >= cap) return -5;
    return 0;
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

static int run_cmd(const wchar_t *cmd)
{
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    wchar_t buf[1024];
    DWORD code = 1;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    memset(&pi, 0, sizeof(pi));
    wcsncpy(buf, cmd, 1023);
    buf[1023] = 0;
    if (!CreateProcessW(NULL, buf, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi))
        return -1;
    WaitForSingleObject(pi.hProcess, 15000);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return (int)code;
}

int mic_join_firewall_apply(const char *subnet, unsigned port, int add,
                            char *error, int cap)
{
    char name[128], scope[64];
    wchar_t wname[128], wscope[64], cmd[1024];
    int rc;
    if (error && cap > 0) error[0] = 0;
    if (mic_join_firewall_rule_name(port, name, (int)sizeof(name))) {
        snprintf(error, cap, "防火墙规则名/端口无效");
        return -1;
    }
    if (mic_join_firewall_scope(subnet, scope, (int)sizeof(scope))) {
        snprintf(error, cap, "防火墙远端作用域必须是私网/组子网（例如 192.168.49.0/24）");
        return -2;
    }
    to_wide(name, wname, 128);
    to_wide(scope, wscope, 64);
    if (add)
        swprintf(cmd, 1024,
            L"netsh advfirewall firewall add rule name=\"%ls\" dir=in action=allow "
            L"protocol=UDP localport=%u remoteip=%ls",
            wname, port, wscope);
    else
        swprintf(cmd, 1024,
            L"netsh advfirewall firewall delete rule name=\"%ls\"", wname);
    rc = run_cmd(cmd);
    if (rc != 0) {
        snprintf(error, cap, "%s防火墙规则失败（需要管理员权限？退出码 %d）",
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

int mic_join_connect(const MicJoinIface *nic, const char *ssid, const char *passphrase,
                     int non_broadcast, int allow_internet_override, MicJoinChanges *changes,
                     char *ipv4, int ipv4cap, char *error, int cap)
{
    char xml[2048];
    wchar_t wxml[2048], wssid[64];
    GUID g;
    HANDLE h = NULL;
    DWORD neg = 0, r, reason = 0;
    DOT11_SSID dot;
    WLAN_CONNECTION_PARAMETERS p;
    int got = 0, i, k;

    if (error && cap > 0) error[0] = 0;
    if (ipv4 && ipv4cap > 0) ipv4[0] = 0;
    if (!nic || !ssid || !passphrase || !changes) {
        snprintf(error, cap, "参数错误");
        return -1;
    }
    memset(changes, 0, sizeof(*changes));
    if (!nic->wireless) {
        snprintf(error, cap, "所选接口不是无线网卡");
        return -10;
    }
    if (nic->internet && !allow_internet_override) {
        snprintf(error, cap,
            "拒绝在承载默认路由/上网的网卡上加入：单网卡加入 P2P 会中断上网；"
            "如确需覆盖请显式标记 internet_nic_override=true");
        return -11;
    }
    if (mic_join_profile_xml(ssid, passphrase, non_broadcast, xml, (int)sizeof(xml))) {
        snprintf(error, cap, "WPA2-PSK profile XML 生成失败（SSID 或口令不合法）");
        return -2;
    }
    if (parse_guid(nic->guid, &g)) {
        snprintf(error, cap, "接口 GUID 无效");
        return -3;
    }
    r = g_wlan.open(2, NULL, &neg, &h);
    if (r != ERROR_SUCCESS || !h) {
        snprintf(error, cap, "WLAN 服务不可用 (%lu)", (unsigned long)r);
        return -4;
    }
    to_wide(xml, wxml, 2048);
    to_wide(ssid, wssid, 64);

    /* Official signature: ..., bOverwrite, pReserved, pdwReasonCode.  The last
     * two arguments were previously swapped, which made WlanSetProfile return
     * ERROR_INVALID_PARAMETER every time. */
    r = g_wlan.set_profile(h, &g, 0, wxml, NULL, TRUE, NULL, &reason);
    if (r != ERROR_SUCCESS) {
        snprintf(error, cap, "添加 profile 到所选接口失败 (%lu, reason=%lu)",
                 (unsigned long)r, (unsigned long)reason);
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
    p.strProfile = wssid;
    p.pDot11Ssid = &dot;
    p.dot11BssType = dot11_BSS_type_any;
    r = g_wlan.connect(h, &g, &p, NULL);
    if (r != ERROR_SUCCESS) {
        snprintf(error, cap, "发起 WPA2-PSK 关联失败 (%lu)", (unsigned long)r);
        g_wlan.close(h, NULL);
        return -6;
    }

    /* Bounded wait for an IPv4 address on the selected interface (20 s). */
    for (i = 0; i < 100 && !got; i++) {
        MicJoinIface list[32];
        int n = mic_join_enum(list, 32);
        for (k = 0; k < n; k++) {
            if (list[k].index == nic->index && list[k].has_ipv4) {
                got = 1;
                if (ipv4 && ipv4cap > 0) snprintf(ipv4, ipv4cap, "%s", list[k].ipv4);
                break;
            }
        }
        if (!got) Sleep(200);
    }
    if (!got) {
        int connected = 0;
        WLAN_CONNECTION_ATTRIBUTES *ca = NULL;
        DWORD sz = sizeof(*ca);
        WLAN_OPCODE_VALUE_TYPE vt;
        for (i = 0; i < 50 && !connected; i++) {
            r = g_wlan.query_interface(h, &g, wlan_intf_opcode_current_connection, NULL, &sz,
                                       (PVOID *)&ca, &vt);
            if (r == ERROR_SUCCESS && ca) {
                if (ca->isState == wlan_interface_state_connected) connected = 1;
                g_wlan.free_memory(ca);
                ca = NULL;
            }
            if (!connected) Sleep(200);
        }
        snprintf(error, cap, connected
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
        default_routes(nic->index, &other, &selfm, &selfhas);
        if (selfhas && mic_join_route_needs_metric(other, selfm, &nm) == 1) {
            MIB_IPINTERFACE_ROW row;
            memset(&row, 0, sizeof(row));
            row.Family = AF_INET;
            row.InterfaceIndex = nic->index;
            if (GetIpInterfaceEntry(&row) == NO_ERROR) {
                unsigned orig = row.Metric;
                row.Metric = nm;
                if (SetIpInterfaceEntry(&row) == NO_ERROR) {
                    changes->metric_changed = 1;
                    changes->original_metric = orig;
                } else {
                    snprintf(error, cap,
                        "P2P 默认路由 metric 低于上网主路由，且调整所选接口 metric 失败 (%lu)",
                        GetLastError());
                    g_wlan.close(h, NULL);
                    return -9;
                }
            }
        }
    }
    g_wlan.close(h, NULL);
    return 0;
}

int mic_join_rollback(const MicJoinIface *nic, const char *ssid,
                      const MicJoinChanges *changes, char *error, int cap)
{
    int rc = 0;
    GUID g;
    if (error && cap > 0) error[0] = 0;
    if (!nic || !changes) return -1;
    if (parse_guid(nic->guid, &g)) {
        snprintf(error, cap, "接口 GUID 无效");
        return -2;
    }
    if (changes->profile_added) {
        HANDLE h = NULL;
        DWORD neg = 0;
        if (g_wlan.open(2, NULL, &neg, &h) == ERROR_SUCCESS) {
            wchar_t wssid[64];
            to_wide(ssid ? ssid : "", wssid, 64);
            g_wlan.disconnect(h, &g, NULL);            /* selected interface only */
            g_wlan.delete_profile(h, &g, wssid, NULL);  /* selected interface only */
            g_wlan.close(h, NULL);
        } else {
            rc = -3;
        }
    }
    if (changes->firewall_added && changes->media_port) {
        char e[128] = {0};
        if (mic_join_firewall_apply(changes->firewall_subnet, changes->media_port, 0,
                                    e, (int)sizeof(e))) rc = -4;
    }
    if (changes->metric_changed) {
        MIB_IPINTERFACE_ROW row;
        memset(&row, 0, sizeof(row));
        row.Family = AF_INET;
        row.InterfaceIndex = nic->index;
        if (GetIpInterfaceEntry(&row) == NO_ERROR) {
            row.Metric = changes->original_metric;
            if (SetIpInterfaceEntry(&row) != NO_ERROR) rc = -5;
        } else {
            rc = -5;
        }
    }
    if (rc && error && cap > 0) snprintf(error, cap, "定向回滚部分失败（%d）", rc);
    return rc;
}
