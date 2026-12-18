/* join_test.c — hardware-independent native fixture for the Windows join path.
 *
 * Built as test_join.dll (see build_join.ps1).  Exercises the pure policy
 * helpers in ../src/join.c, the WLAN API injection seam (successful join,
 * association failure, cancellation, owned-profile rollback and repeat join)
 * and the injected IPv4/route/metric/firewall system seam.  It never opens a
 * real WLAN handle or a socket, so no radio or physical link success is
 * implied.  pairing_tested is always false; a real RF join on Windows
 * hardware remains an ENV boundary, not covered here.
 */
#include <windows.h>
#include <objbase.h>
#include <string.h>
#include <stdio.h>
#include <wchar.h>
#include "../src/join.h"

__declspec(dllexport) int __cdecl ml_join_test_abi(void)
{
    return mic_join_abi();
}

/* Explicit interface selection: any NIC carrying a default route (not only the
 * best/internet route) and non-wireless NICs are refused; no auto-pick.  The
 * historical CLI opt-in override is still checked separately so it cannot be
 * reached accidentally by the product path (which always passes 0). */
__declspec(dllexport) int __cdecl ml_join_test_pick(void)
{
    MicJoinIface list[4];
    int idx = -1, bits = 0;

    memset(list, 0, sizeof(list));
    strcpy(list[0].name, "WLAN");
    list[0].wireless = 1; list[0].connected = 1; list[0].has_ipv4 = 1;
    strcpy(list[0].ipv4, "192.168.2.12");
    list[0].carries_default_route = 1; list[0].internet = 1;

    strcpy(list[1].name, "WLAN 2");
    list[1].wireless = 1;
    /* Even a higher-metric default route on a second WLAN is refused: the
     * product never selects a NIC that currently carries a default route. */
    list[1].carries_default_route = 1;
    list[1].internet = 0;

    strcpy(list[2].name, "Ethernet");
    list[2].wireless = 0;

    strcpy(list[3].name, "WLAN 3");
    list[3].wireless = 1;

    if (mic_join_pick(list, 4, "WLAN", 0, &idx) == MIC_JOIN_PICK_INTERNET_NIC) bits |= 1;
    if (mic_join_pick(list, 4, "WLAN", 1, &idx) == MIC_JOIN_PICK_OK && idx == 0) bits |= 2;
    if (mic_join_pick(list, 4, "WLAN 2", 0, &idx) == MIC_JOIN_PICK_INTERNET_NIC) bits |= 4;
    if (mic_join_pick(list, 4, "Ethernet", 0, &idx) == MIC_JOIN_PICK_NOT_WIRELESS) bits |= 8;
    if (mic_join_pick(list, 4, "WLAN 3", 0, &idx) == MIC_JOIN_PICK_OK && idx == 3) bits |= 16;
    if (mic_join_pick(list, 4, "WLAN 3", 1, &idx) == MIC_JOIN_PICK_OK && idx == 3) bits |= 32;
    if (mic_join_pick(list, 4, "", 0, &idx) == MIC_JOIN_PICK_BAD_ARG) bits |= 64;
    if (mic_join_pick(list, 4, "WLAN 9", 0, &idx) == MIC_JOIN_PICK_NOT_FOUND) bits |= 128;
    return bits; /* expected 255 */
}

/* WPA2PSK + AES, manual, autoSwitch=false, optional nonBroadcast, only the
 * SSID/passphrase supplied; invalid lengths are rejected. */
__declspec(dllexport) int __cdecl ml_join_test_profile(void)
{
    char xml[2048];
    int bits = 0;

    if (mic_join_profile_xml("DIRECT-4X-bbbb", "cVN2YHmq", 1, xml, (int)sizeof(xml)) == 0) {
        if (strstr(xml, "<authentication>WPA2PSK</authentication>")) bits |= 1;
        if (strstr(xml, "<encryption>AES</encryption>")) bits |= 2;
        if (strstr(xml, "<connectionMode>manual</connectionMode>")) bits |= 4;
        if (strstr(xml, "<autoSwitch>false</autoSwitch>")) bits |= 8;
        if (strstr(xml, "<nonBroadcast>true</nonBroadcast>")) bits |= 16;
        if (strstr(xml, "<name>DIRECT-4X-bbbb</name>")) bits |= 32;
        if (strstr(xml, "<keyMaterial>cVN2YHmq</keyMaterial>")) bits |= 64;
    }
    if (mic_join_profile_xml("DIRECT-4X-bbbb", "short", 0, xml, (int)sizeof(xml)) != 0) bits |= 128;
    if (mic_join_profile_xml("DIRECT-4X-bbbb", "cVN2YHmq", 0, xml, (int)sizeof(xml)) == 0 &&
        !strstr(xml, "<nonBroadcast>true</nonBroadcast>")) bits |= 256;
    return bits; /* expected 511 */
}

/* Default route policy: keep the internet default route preferred; raise the
 * selected NIC metric only when the P2P default route would hijack it. */
__declspec(dllexport) int __cdecl ml_join_test_route(void)
{
    unsigned nm = 0;
    int bits = 0;
    if (mic_join_route_needs_metric(35, 55, &nm) == 0) bits |= 1;
    if (mic_join_route_needs_metric(35, 55, &nm) == 0 && nm == 55) bits |= 2;
    if (mic_join_route_needs_metric(55, 35, &nm) == 1) bits |= 4;
    if (mic_join_route_needs_metric(55, 35, &nm) == 1 && nm > 55) bits |= 8;
    if (mic_join_route_needs_metric(55, 55, &nm) == 1) bits |= 16;
    return bits; /* expected 31 */
}

/* Firewall rule: scoped name prefix + private/group subnet only; any/public
 * scopes are rejected. */
__declspec(dllexport) int __cdecl ml_join_test_firewall(void)
{
    char name[64], out[64];
    int bits = 0;
    if (mic_join_firewall_rule_name(8900, name, (int)sizeof(name)) == 0 &&
        strncmp(name, "MicLink-Direct-", 15) == 0) bits |= 1;
    if (mic_join_firewall_scope("192.168.49.0/24", out, (int)sizeof(out)) == 0 &&
        strcmp(out, "192.168.49.0/24") == 0) bits |= 2;
    if (mic_join_firewall_scope("any", out, (int)sizeof(out)) != 0) bits |= 4;
    if (mic_join_firewall_scope("0.0.0.0/0", out, (int)sizeof(out)) != 0) bits |= 8;
    if (mic_join_firewall_scope("8.8.8.0/24", out, (int)sizeof(out)) != 0) bits |= 16;
    return bits; /* expected 31 */
}

/* Directed rollback: only this attempt's changes, in a fixed order, and never
 * an operation on the internet NIC. */
__declspec(dllexport) int __cdecl ml_join_test_rollback(void)
{
    MicJoinChanges c;
    int a[8], n, bits = 0;

    memset(&c, 0, sizeof(c));
    if (mic_join_rollback_plan(&c, a, 8) == 0) bits |= 1;

    c.profile_added = 1; c.firewall_added = 1; c.metric_changed = 1;
    n = mic_join_rollback_plan(&c, a, 8);
    if (n == 4) bits |= 2;
    if (n == 4 &&
        a[0] == MIC_JOIN_RB_DISCONNECT &&
        a[1] == MIC_JOIN_RB_DELETE_PROFILE &&
        a[2] == MIC_JOIN_RB_DELETE_FIREWALL &&
        a[3] == MIC_JOIN_RB_RESTORE_METRIC) bits |= 4;

    memset(&c, 0, sizeof(c));
    c.firewall_added = 1;
    n = mic_join_rollback_plan(&c, a, 8);
    if (n == 1 && a[0] == MIC_JOIN_RB_DELETE_FIREWALL) bits |= 8;
    return bits; /* expected 15 */
}

/* ---- WLAN API injection seam: parameter contract of mic_join_connect ----
 * The fake never opens a radio.  It records exactly what mic_join_connect
 * passes to WlanSetProfile, which is where the pReserved/pdwReasonCode swap
 * (WJ-01) used to make the whole join path return -5. */
static struct {
    int open_calls, close_calls, set_profile_calls, connect_calls;
    int query_calls, disconnect_calls, delete_profile_calls;
    DWORD set_flags;
    WINBOOL set_overwrite;
    LPCWSTR set_security;
    PVOID set_reserved;
    DWORD *set_reason_ptr;
    wchar_t set_xml[4096];
    GUID set_guid;
    DWORD set_rc;
    DWORD connect_rc;
    DWORD disconnect_rc;
    DWORD delete_rc;
    GUID disconnect_guid;
    GUID delete_guid;
    wchar_t delete_name[256];
} g_fake;

static DWORD WINAPI fake_open(DWORD version, PVOID reserved, PDWORD negotiated, PHANDLE handle)
{
    (void)version; (void)reserved;
    g_fake.open_calls++;
    if (negotiated) *negotiated = 2;
    if (handle) *handle = (HANDLE)(ULONG_PTR)0x4A4F494E; /* "JOIN" */
    return ERROR_SUCCESS;
}
static DWORD WINAPI fake_close(HANDLE h, PVOID reserved)
{
    (void)h; (void)reserved;
    g_fake.close_calls++;
    return ERROR_SUCCESS;
}
static DWORD WINAPI fake_set_profile(HANDLE h, const GUID *guid, DWORD flags, LPCWSTR xml,
                                     LPCWSTR security, WINBOOL overwrite, PVOID reserved,
                                     DWORD *reason)
{
    (void)h;
    g_fake.set_profile_calls++;
    if (guid) g_fake.set_guid = *guid;
    g_fake.set_flags = flags;
    g_fake.set_overwrite = overwrite;
    g_fake.set_security = security;
    g_fake.set_reserved = reserved;
    g_fake.set_reason_ptr = reason;
    if (xml) { wcsncpy(g_fake.set_xml, xml, 4095); g_fake.set_xml[4095] = 0; }
    if (reason) *reason = 0;
    return g_fake.set_rc;
}
static DWORD WINAPI fake_connect(HANDLE h, const GUID *guid,
                                 PWLAN_CONNECTION_PARAMETERS params, PVOID reserved)
{
    (void)h; (void)guid; (void)params; (void)reserved;
    g_fake.connect_calls++;
    return g_fake.connect_rc;
}
static DWORD WINAPI fake_query(HANDLE h, const GUID *guid, WLAN_INTF_OPCODE op, PVOID reserved,
                               PDWORD size, PVOID *data, WLAN_OPCODE_VALUE_TYPE *vt)
{
    (void)h; (void)guid; (void)op; (void)reserved; (void)size; (void)data; (void)vt;
    return ERROR_ACCESS_DENIED;
}
static DWORD WINAPI fake_disconnect(HANDLE h, const GUID *guid, PVOID reserved)
{
    (void)h; (void)reserved;
    g_fake.disconnect_calls++;
    if (guid) g_fake.disconnect_guid = *guid;
    return g_fake.disconnect_rc;
}
static DWORD WINAPI fake_delete_profile(HANDLE h, const GUID *guid, LPCWSTR name, PVOID reserved)
{
    (void)h; (void)reserved;
    g_fake.delete_profile_calls++;
    if (guid) g_fake.delete_guid = *guid;
    if (name) { wcsncpy(g_fake.delete_name, name, 255); g_fake.delete_name[255] = 0; }
    return g_fake.delete_rc;
}
static VOID WINAPI fake_free(PVOID p) { (void)p; }

__declspec(dllexport) int __cdecl ml_join_test_wlan_set_profile_args(void)
{
    MicJoinIface nic;
    MicJoinChanges changes;
    MicJoinWlanApi api;
    char ipv4[16], err[256];
    wchar_t expected_name[128];
    GUID expected_guid;
    int rc, bits = 0;

    memset(&nic, 0, sizeof(nic));
    strcpy(nic.name, "WLAN 2");
    nic.wireless = 1;
    nic.index = 4;
    strcpy(nic.guid, "{251fbe41-09f7-487e-b1df-48723c9fa875}");
    CLSIDFromString(L"{251fbe41-09f7-487e-b1df-48723c9fa875}", &expected_guid);

    memset(&api, 0, sizeof(api));
    api.open = fake_open;
    api.close = fake_close;
    api.set_profile = fake_set_profile;
    api.connect = fake_connect;
    api.query_interface = fake_query;
    api.disconnect = fake_disconnect;
    api.delete_profile = fake_delete_profile;
    api.free_memory = fake_free;

    memset(&g_fake, 0, sizeof(g_fake));
    g_fake.set_rc = ERROR_SUCCESS;
    g_fake.connect_rc = ERROR_ACCESS_DENIED; /* stop right after WlanSetProfile: no radio wait */
    g_fake.disconnect_rc = ERROR_SUCCESS;
    g_fake.delete_rc = ERROR_SUCCESS;

    mic_join_set_wlan_api(&api);
    rc = mic_join_connect(&nic, "DIRECT-4X-bbbb", "cVN2YHmq", 1, 0, &changes,
                          ipv4, (int)sizeof(ipv4), err, (int)sizeof(err));
    mic_join_set_wlan_api(NULL);

    if (g_fake.open_calls == 1) bits |= 1;
    if (g_fake.set_profile_calls == 1) bits |= 2;
    /* Never overwrite a pre-existing profile: the attempt owns a fresh name. */
    if (g_fake.set_overwrite == FALSE) bits |= 4;
    if (g_fake.set_reserved == NULL) bits |= 8;
    if (g_fake.set_reason_ptr != NULL) bits |= 16;
    if (g_fake.set_flags == 0 && g_fake.set_security == NULL) bits |= 32;
    if (g_fake.set_xml[0] &&
        wcsstr(g_fake.set_xml, L"<authentication>WPA2PSK</authentication>") &&
        wcsstr(g_fake.set_xml, L"<encryption>AES</encryption>") &&
        wcsstr(g_fake.set_xml, L"<connectionMode>manual</connectionMode>") &&
        wcsstr(g_fake.set_xml, L"<autoSwitch>false</autoSwitch>") &&
        wcsstr(g_fake.set_xml, L"<SSID><name>DIRECT-4X-bbbb</name></SSID>") &&
        wcsstr(g_fake.set_xml, L"<keyMaterial>cVN2YHmq</keyMaterial>")) bits |= 64;
    if (changes.profile_name[0] &&
        strcmp(changes.profile_name, "DIRECT-4X-bbbb") != 0 &&
        MultiByteToWideChar(CP_UTF8, 0, changes.profile_name, -1, expected_name, 128) > 0) {
        wchar_t tag[160];
        _snwprintf(tag, 159, L"<name>%ls</name>", expected_name);
        tag[159] = 0;
        if (wcsstr(g_fake.set_xml, tag)) bits |= 4096;
    }
    if (g_fake.connect_calls == 1) bits |= 128;
    if (changes.profile_added == 1 && changes.profile_name[0]) bits |= 256;
    if (rc == -6) bits |= 512;   /* profile accepted, then association refused */
    if (g_fake.close_calls == 1) bits |= 1024;
    if (g_fake.set_profile_calls == 1 &&
        memcmp(&g_fake.set_guid, &expected_guid, sizeof(GUID)) == 0) bits |= 8192;
    return bits; /* expected 14335 */
}

/* A failed/stopped attempt deletes only the profile name it created, never an
 * SSID-named pre-existing profile, and a second attempt gets a fresh name. */
__declspec(dllexport) int __cdecl ml_join_test_rollback_owned_profile(void)
{
    MicJoinIface nic;
    MicJoinChanges first, second;
    MicJoinWlanApi api;
    char ipv4[16], err[256];
    wchar_t profile_w[128];
    GUID expected_guid;
    int rc1, rc2, rb1, rb2, bits = 0;

    memset(&nic, 0, sizeof(nic));
    strcpy(nic.name, "WLAN 2");
    nic.wireless = 1;
    nic.index = 4;
    strcpy(nic.guid, "{251fbe41-09f7-487e-b1df-48723c9fa875}");
    CLSIDFromString(L"{251fbe41-09f7-487e-b1df-48723c9fa875}", &expected_guid);

    memset(&api, 0, sizeof(api));
    api.open = fake_open;
    api.close = fake_close;
    api.set_profile = fake_set_profile;
    api.connect = fake_connect;
    api.query_interface = fake_query;
    api.disconnect = fake_disconnect;
    api.delete_profile = fake_delete_profile;
    api.free_memory = fake_free;

    memset(&g_fake, 0, sizeof(g_fake));
    g_fake.set_rc = ERROR_SUCCESS;
    g_fake.connect_rc = ERROR_ACCESS_DENIED;
    g_fake.disconnect_rc = ERROR_SUCCESS;
    g_fake.delete_rc = ERROR_SUCCESS;

    mic_join_set_wlan_api(&api);
    rc1 = mic_join_connect(&nic, "DIRECT-4X-bbbb", "cVN2YHmq", 1, 0, &first,
                           ipv4, (int)sizeof(ipv4), err, (int)sizeof(err));
    rb1 = (rc1 == -6 && first.profile_added == 1)
          ? mic_join_rollback(&nic, "DIRECT-4X-bbbb", &first, err, (int)sizeof(err)) : -99;
    if (rb1 == 0) bits |= 1;
    if (g_fake.disconnect_calls == 1 && g_fake.delete_profile_calls == 1) bits |= 2;
    if (first.profile_name[0] &&
        MultiByteToWideChar(CP_UTF8, 0, first.profile_name, -1, profile_w, 128) > 0 &&
        wcscmp(g_fake.delete_name, profile_w) == 0 &&
        wcscmp(g_fake.delete_name, L"DIRECT-4X-bbbb") != 0) bits |= 4;
    if (g_fake.delete_profile_calls == 1 && g_fake.close_calls == 2) bits |= 8;

    /* Repeating the join must work and use a distinct owned profile name. */
    memset(&g_fake, 0, sizeof(g_fake));
    g_fake.set_rc = ERROR_SUCCESS;
    g_fake.connect_rc = ERROR_ACCESS_DENIED;
    g_fake.disconnect_rc = ERROR_SUCCESS;
    g_fake.delete_rc = ERROR_SUCCESS;
    rc2 = mic_join_connect(&nic, "DIRECT-4X-bbbb", "cVN2YHmq", 1, 0, &second,
                           ipv4, (int)sizeof(ipv4), err, (int)sizeof(err));
    rb2 = (rc2 == -6 && second.profile_added == 1)
          ? mic_join_rollback(&nic, "DIRECT-4X-bbbb", &second, err, (int)sizeof(err)) : -99;
    mic_join_set_wlan_api(NULL);

    if (rc2 == -6 && rb2 == 0) bits |= 16;
    if (first.profile_name[0] && second.profile_name[0] &&
        strcmp(first.profile_name, second.profile_name) != 0) bits |= 32;
    if (second.profile_name[0] &&
        MultiByteToWideChar(CP_UTF8, 0, second.profile_name, -1, profile_w, 128) > 0 &&
        wcscmp(g_fake.delete_name, profile_w) == 0) bits |= 64;
    if (memcmp(&g_fake.delete_guid, &expected_guid, sizeof(GUID)) == 0) bits |= 128;
    return bits; /* expected 255 */
}

/* ---- injected system seam (IPv4/route/metric/firewall), still no radio ---- */
static struct {
    int query_calls;
    int ipv4_ready_after;          /* fail this many calls before returning IPv4 */
    char ipv4[16];
    unsigned prefix;
    char gateway[16];
    int default_routes_calls, default_routes_rc;
    unsigned other_metric, self_metric;
    int self_has;
    unsigned metric;
    int get_metric_calls, get_metric_rc;
    int set_metric_calls, set_metric_rc;
    unsigned last_set_metric;
    unsigned last_set_index;
    int sleep_calls;
    volatile LONG *cancel_ptr;
    int cancel_after_sleeps;
    int fw_exists_calls, fw_apply_calls, fw_add_calls, fw_delete_calls;
    int fw_exists_value, fw_exists_rc, fw_apply_rc;
    char fw_exists_name[128];
    char fw_rule[128], fw_subnet[64];
    unsigned fw_port;
    int other_rule_still_there;
} g_plat;

static int sys_query_ipv4(unsigned index, char *ipv4, int ipv4cap, unsigned *prefix,
                          char *gateway, int gatewaycap)
{
    g_plat.query_calls++;
    if (index != 4) return 0;
    if (g_plat.query_calls <= g_plat.ipv4_ready_after) return 0;
    if (ipv4 && ipv4cap > 0) snprintf(ipv4, (size_t)ipv4cap, "%s", g_plat.ipv4);
    if (prefix) *prefix = g_plat.prefix;
    if (gateway && gatewaycap > 0) snprintf(gateway, (size_t)gatewaycap, "%s", g_plat.gateway);
    return 1;
}
static int sys_default_routes(unsigned index, unsigned *other, unsigned *selfm, int *self_has)
{
    (void)index;
    g_plat.default_routes_calls++;
    if (other) *other = g_plat.other_metric;
    if (selfm) *selfm = g_plat.self_metric;
    if (self_has) *self_has = g_plat.self_has;
    return g_plat.default_routes_rc;
}
static int sys_get_metric(unsigned index, unsigned *metric)
{
    (void)index;
    g_plat.get_metric_calls++;
    if (g_plat.get_metric_rc != 0) return g_plat.get_metric_rc;
    if (metric) *metric = g_plat.metric;
    return 0;
}
static int sys_set_metric(unsigned index, unsigned metric)
{
    g_plat.set_metric_calls++;
    g_plat.last_set_index = index;
    g_plat.last_set_metric = metric;
    if (g_plat.set_metric_rc != 0) return g_plat.set_metric_rc;
    g_plat.metric = metric;
    return 0;
}
static void sys_sleep_ms(unsigned ms)
{
    (void)ms;
    g_plat.sleep_calls++;
    if (g_plat.cancel_ptr && g_plat.sleep_calls >= g_plat.cancel_after_sleeps)
        InterlockedExchange(g_plat.cancel_ptr, 1);
}
static int sys_fw_exists(const char *rule_name, int *exists, char *error, int cap)
{
    (void)error; (void)cap;
    g_plat.fw_exists_calls++;
    if (rule_name) snprintf(g_plat.fw_exists_name, sizeof(g_plat.fw_exists_name), "%s", rule_name);
    if (g_plat.fw_exists_rc != 0) return g_plat.fw_exists_rc;
    if (exists) *exists = g_plat.fw_exists_value;
    return 0;
}
static int sys_fw_apply(const char *rule_name, const char *subnet, unsigned port, int add,
                        char *error, int cap)
{
    (void)error; (void)cap;
    g_plat.fw_apply_calls++;
    if (add) g_plat.fw_add_calls++; else g_plat.fw_delete_calls++;
    if (rule_name) snprintf(g_plat.fw_rule, sizeof(g_plat.fw_rule), "%s", rule_name);
    if (subnet) snprintf(g_plat.fw_subnet, sizeof(g_plat.fw_subnet), "%s", subnet);
    g_plat.fw_port = port;
    if (g_plat.fw_apply_rc != 0) return g_plat.fw_apply_rc;
    g_plat.fw_exists_value = add ? 1 : 0;
    return 0;
}

static MicJoinWlanApi g_fake_wlan_api;
static MicJoinSystemApi g_fake_sys_api;

static void reset_join_fakes(void)
{
    memset(&g_fake, 0, sizeof(g_fake));
    g_fake.set_rc = ERROR_SUCCESS;
    g_fake.connect_rc = ERROR_SUCCESS;
    g_fake.disconnect_rc = ERROR_SUCCESS;
    g_fake.delete_rc = ERROR_SUCCESS;
    memset(&g_plat, 0, sizeof(g_plat));
    strcpy(g_plat.ipv4, "192.168.49.164");
    g_plat.prefix = 24;
    strcpy(g_plat.gateway, "192.168.49.1");
    g_plat.other_metric = 35;
    g_plat.self_metric = 55;
    g_plat.self_has = 1;
    g_plat.metric = 45;
    g_plat.fw_exists_value = 0;
    g_plat.other_rule_still_there = 1;
    memset(&g_fake_wlan_api, 0, sizeof(g_fake_wlan_api));
    g_fake_wlan_api.open = fake_open;
    g_fake_wlan_api.close = fake_close;
    g_fake_wlan_api.set_profile = fake_set_profile;
    g_fake_wlan_api.connect = fake_connect;
    g_fake_wlan_api.query_interface = fake_query;
    g_fake_wlan_api.disconnect = fake_disconnect;
    g_fake_wlan_api.delete_profile = fake_delete_profile;
    g_fake_wlan_api.free_memory = fake_free;
    memset(&g_fake_sys_api, 0, sizeof(g_fake_sys_api));
    g_fake_sys_api.query_ipv4 = sys_query_ipv4;
    g_fake_sys_api.default_routes = sys_default_routes;
    g_fake_sys_api.get_metric = sys_get_metric;
    g_fake_sys_api.set_metric = sys_set_metric;
    g_fake_sys_api.sleep_ms = sys_sleep_ms;
    g_fake_sys_api.firewall_apply = sys_fw_apply;
    g_fake_sys_api.firewall_exists = sys_fw_exists;
    mic_join_set_wlan_api(&g_fake_wlan_api);
    mic_join_set_system_api(&g_fake_sys_api);
}

static void clear_join_fakes(void)
{
    mic_join_set_wlan_api(NULL);
    mic_join_set_system_api(NULL);
}

static void make_safe_nic(MicJoinIface *nic)
{
    memset(nic, 0, sizeof(*nic));
    strcpy(nic->name, "WLAN 2");
    strcpy(nic->guid, "{251fbe41-09f7-487e-b1df-48723c9fa875}");
    nic->index = 4;
    nic->wireless = 1;
}

__declspec(dllexport) int __cdecl ml_join_test_interface_info(void)
{
    char ip[16], gw[16], cidr[64], scope[64];
    unsigned prefix = 0;
    int bits = 0, rc;
    reset_join_fakes();
    rc = mic_join_interface_info(4, ip, (int)sizeof(ip), &prefix, gw, (int)sizeof(gw));
    clear_join_fakes();
    if (rc == 1) bits |= 1;
    if (rc == 1 && strcmp(ip, "192.168.49.164") == 0) bits |= 2;
    if (prefix == 24 && strcmp(gw, "192.168.49.1") == 0) bits |= 4;
    if (mic_join_subnet_cidr("192.168.49.164", 24, cidr, (int)sizeof(cidr)) == 0 &&
        strcmp(cidr, "192.168.49.0/24") == 0 &&
        mic_join_firewall_scope(cidr, scope, (int)sizeof(scope)) == 0) bits |= 8;
    if (mic_join_subnet_cidr("192.168.49.164", 7, cidr, (int)sizeof(cidr)) != 0) bits |= 16;
    if (mic_join_pick_reason(MIC_JOIN_PICK_INTERNET_NIC) &&
        strstr(mic_join_pick_reason(MIC_JOIN_PICK_INTERNET_NIC), "默认路由") != NULL) bits |= 32;
    return bits; /* expected 63 */
}

__declspec(dllexport) int __cdecl ml_join_test_join_success(void)
{
    MicJoinIface nic;
    MicJoinChanges c;
    char ip[16], err[256];
    wchar_t expected_w[128];
    int rc, rb, bits = 0;
    reset_join_fakes();
    make_safe_nic(&nic);
    memset(&c, 0, sizeof(c));
    err[0] = 0;
    rc = mic_join_connect(&nic, "DIRECT-4X-bbbb", "cVN2YHmq", 1, 0, &c,
                          ip, (int)sizeof(ip), err, (int)sizeof(err));
    if (rc == 0) bits |= 1;
    if (rc == 0 && strcmp(ip, "192.168.49.164") == 0) bits |= 2;
    if (c.profile_added == 1 && c.profile_name[0]) bits |= 4;
    if (c.metric_changed == 0 && c.firewall_added == 0) bits |= 8;
    if (g_fake.delete_profile_calls == 0 && g_fake.close_calls == 1 &&
        g_fake.connect_calls == 1 && g_fake.set_profile_calls == 1) bits |= 16;
    rb = mic_join_rollback(&nic, "DIRECT-4X-bbbb", &c, err, (int)sizeof(err));
    if (rb == 0) bits |= 32;
    if (g_fake.disconnect_calls == 1 && g_fake.delete_profile_calls == 1 &&
        c.profile_name[0] &&
        MultiByteToWideChar(CP_UTF8, 0, c.profile_name, -1, expected_w, 128) > 0 &&
        wcscmp(g_fake.delete_name, expected_w) == 0) bits |= 64;
    if (g_fake.close_calls == 2 && g_plat.set_metric_calls == 0 &&
        g_plat.fw_apply_calls == 0) bits |= 128;
    clear_join_fakes();
    return bits; /* expected 255 */
}

__declspec(dllexport) int __cdecl ml_join_test_join_failure_rollback(void)
{
    MicJoinIface nic;
    MicJoinChanges first, second;
    char ip[16], err[256];
    wchar_t expected_w[128];
    int rc1, rb1, rc2, rb2, bits = 0;
    reset_join_fakes();
    make_safe_nic(&nic);
    g_fake.connect_rc = ERROR_ACCESS_DENIED;
    memset(&first, 0, sizeof(first));
    rc1 = mic_join_connect(&nic, "DIRECT-4X-bbbb", "cVN2YHmq", 1, 0, &first,
                           ip, (int)sizeof(ip), err, (int)sizeof(err));
    if (rc1 == -6 && first.profile_added == 1 && first.profile_name[0]) bits |= 1;
    rb1 = mic_join_rollback(&nic, "DIRECT-4X-bbbb", &first, err, (int)sizeof(err));
    if (rb1 == 0) bits |= 2;
    if (g_fake.disconnect_calls == 1 && g_fake.delete_profile_calls == 1 &&
        MultiByteToWideChar(CP_UTF8, 0, first.profile_name, -1, expected_w, 128) > 0 &&
        wcscmp(g_fake.delete_name, expected_w) == 0) bits |= 4;
    if (g_fake.close_calls == 2 && g_plat.set_metric_calls == 0) bits |= 8;
    /* Retry after rollback: fresh attempt succeeds. */
    memset(&g_fake, 0, sizeof(g_fake));
    g_fake.set_rc = ERROR_SUCCESS;
    g_fake.connect_rc = ERROR_SUCCESS;
    g_fake.disconnect_rc = ERROR_SUCCESS;
    g_fake.delete_rc = ERROR_SUCCESS;
    memset(&second, 0, sizeof(second));
    rc2 = mic_join_connect(&nic, "DIRECT-4X-bbbb", "cVN2YHmq", 1, 0, &second,
                           ip, (int)sizeof(ip), err, (int)sizeof(err));
    if (rc2 == 0) bits |= 16;
    if (second.profile_name[0] && strcmp(first.profile_name, second.profile_name) != 0) bits |= 32;
    if (rc2 == 0 && strcmp(ip, "192.168.49.164") == 0) bits |= 64;
    rb2 = mic_join_rollback(&nic, "DIRECT-4X-bbbb", &second, err, (int)sizeof(err));
    if (rb2 == 0 && g_fake.delete_profile_calls == 1 &&
        MultiByteToWideChar(CP_UTF8, 0, second.profile_name, -1, expected_w, 128) > 0 &&
        wcscmp(g_fake.delete_name, expected_w) == 0) bits |= 128;
    clear_join_fakes();
    return bits; /* expected 255 */
}

__declspec(dllexport) int __cdecl ml_join_test_metric_rollback(void)
{
    MicJoinIface nic;
    MicJoinChanges c;
    char ip[16], err[256];
    wchar_t expected_w[128];
    int rc, rb, bits = 0;
    reset_join_fakes();
    make_safe_nic(&nic);
    g_plat.self_metric = 35;  /* equal to the internet route -> must raise selected metric */
    g_plat.metric = 45;
    memset(&c, 0, sizeof(c));
    rc = mic_join_connect(&nic, "DIRECT-4X-bbbb", "cVN2YHmq", 1, 0, &c,
                          ip, (int)sizeof(ip), err, (int)sizeof(err));
    if (rc == 0) bits |= 1;
    if (c.metric_changed == 1 && c.original_metric == 45) bits |= 2;
    if (g_plat.set_metric_calls == 1 && g_plat.last_set_metric > 35 &&
        g_plat.last_set_index == 4) bits |= 4;
    rb = mic_join_rollback(&nic, "DIRECT-4X-bbbb", &c, err, (int)sizeof(err));
    if (rb == 0) bits |= 8;
    if (g_plat.set_metric_calls == 2 && g_plat.last_set_metric == 45 &&
        g_plat.last_set_index == 4) bits |= 16;
    if (g_fake.delete_profile_calls == 1 && c.profile_name[0] &&
        MultiByteToWideChar(CP_UTF8, 0, c.profile_name, -1, expected_w, 128) > 0 &&
        wcscmp(g_fake.delete_name, expected_w) == 0) bits |= 32;
    if (g_plat.fw_apply_calls == 0) bits |= 64;
    if (g_fake.close_calls == 2) bits |= 128;
    clear_join_fakes();
    return bits; /* expected 255 */
}

__declspec(dllexport) int __cdecl ml_join_test_cancel_rollback(void)
{
    MicJoinIface nic;
    MicJoinChanges c;
    volatile LONG cancel = 0;
    char ip[16], err[256];
    wchar_t expected_w[128];
    int rc, rb, rc_pre, bits = 0;
    reset_join_fakes();
    make_safe_nic(&nic);
    g_plat.ipv4_ready_after = 1000; /* never obtains IPv4 before cancel */
    g_plat.cancel_ptr = &cancel;
    g_plat.cancel_after_sleeps = 2;
    memset(&c, 0, sizeof(c));
    rc = mic_join_connect_ex(&nic, "DIRECT-4X-bbbb", "cVN2YHmq", 1, 0, &cancel, &c,
                             ip, (int)sizeof(ip), err, (int)sizeof(err));
    if (rc == -12) bits |= 1;
    if (c.profile_added == 1 && c.profile_name[0]) bits |= 2;
    if (err[0] != 0) bits |= 4;
    if (g_plat.sleep_calls >= 2) bits |= 8;
    rb = mic_join_rollback(&nic, "DIRECT-4X-bbbb", &c, err, (int)sizeof(err));
    if (rb == 0) bits |= 16;
    if (g_fake.disconnect_calls == 1 && g_fake.delete_profile_calls == 1 &&
        MultiByteToWideChar(CP_UTF8, 0, c.profile_name, -1, expected_w, 128) > 0 &&
        wcscmp(g_fake.delete_name, expected_w) == 0) bits |= 32;
    if (g_fake.close_calls == 2 && g_plat.set_metric_calls == 0) bits |= 64;
    /* Pre-cancelled call must not open WLAN or create a profile at all. */
    {
        MicJoinChanges pre;
        volatile LONG pre_cancel = 1;
        memset(&g_fake, 0, sizeof(g_fake));
        memset(&pre, 0, sizeof(pre));
        rc_pre = mic_join_connect_ex(&nic, "DIRECT-4X-bbbb", "cVN2YHmq", 1, 0,
                                     &pre_cancel, &pre, ip, (int)sizeof(ip),
                                     err, (int)sizeof(err));
        if (rc_pre == -12 && g_fake.open_calls == 0 && pre.profile_added == 0) bits |= 128;
    }
    clear_join_fakes();
    return bits; /* expected 255 */
}

__declspec(dllexport) int __cdecl ml_join_test_firewall_injected(void)
{
    MicJoinIface nic;
    MicJoinChanges c;
    char err[256];
    int rc1, rc2, rc3, bits = 0;
    reset_join_fakes();
    make_safe_nic(&nic);
    memset(&c, 0, sizeof(c));
    err[0] = 0;
    rc1 = mic_join_firewall_apply("192.168.49.0/24", 5004, 1, err, (int)sizeof(err));
    if (rc1 == 0) bits |= 1;
    if (g_plat.fw_add_calls == 1 && g_plat.fw_apply_calls == 1 &&
        strcmp(g_plat.fw_rule, "MicLink-Direct-UDP-5004") == 0 &&
        strcmp(g_plat.fw_subnet, "192.168.49.0/24") == 0 && g_plat.fw_port == 5004) bits |= 2;
    rc2 = mic_join_firewall_apply("192.168.49.0/24", 5004, 1, err, (int)sizeof(err));
    if (rc2 == -4 && g_plat.fw_add_calls == 1) bits |= 4;
    if (g_plat.fw_exists_calls == 2 &&
        strcmp(g_plat.fw_exists_name, "MicLink-Direct-UDP-5004") == 0) bits |= 256;
    c.firewall_added = 1;
    c.media_port = 5004;
    snprintf(c.firewall_subnet, sizeof(c.firewall_subnet), "%s", "192.168.49.0/24");
    rc3 = mic_join_rollback(&nic, "DIRECT-4X-bbbb", &c, err, (int)sizeof(err));
    if (rc3 == 0) bits |= 8;
    if (g_plat.fw_delete_calls == 1 && g_plat.fw_apply_calls == 2 &&
        strcmp(g_plat.fw_rule, "MicLink-Direct-UDP-5004") == 0 &&
        strcmp(g_plat.fw_subnet, "192.168.49.0/24") == 0 && g_plat.fw_port == 5004) bits |= 16;
    if (g_plat.fw_exists_value == 0) bits |= 32;
    if (g_fake.open_calls == 0) bits |= 64;
    if (g_plat.other_rule_still_there == 1) bits |= 128;
    clear_join_fakes();
    return bits; /* expected 511 */
}
