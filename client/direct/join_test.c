/* join_test.c — hardware-independent native fixture for the Windows join path.
 *
 * Built as test_join.dll (see build_join.ps1).  Exercises the pure policy
 * helpers in ../src/join.c and the WLAN API injection-seam contract of
 * mic_join_connect (what it passes to WlanSetProfile) with a fake API.  It
 * never opens a real WLAN handle or a socket, so no radio or physical link
 * success is implied.  pairing_tested is always false; a real RF join on
 * Windows hardware remains an ENV boundary, not covered here.
 */
#include <windows.h>
#include <string.h>
#include <stdio.h>
#include <wchar.h>
#include "../src/join.h"

__declspec(dllexport) int __cdecl ml_join_test_abi(void)
{
    return mic_join_abi();
}

/* Explicit interface selection: the internet/default-route NIC must be refused
 * unless the caller explicitly overrides; no auto-pick. */
__declspec(dllexport) int __cdecl ml_join_test_pick(void)
{
    MicJoinIface list[3];
    int idx = -1, bits = 0;

    memset(list, 0, sizeof(list));
    strcpy(list[0].name, "WLAN");
    list[0].wireless = 1; list[0].connected = 1; list[0].has_ipv4 = 1;
    strcpy(list[0].ipv4, "192.168.2.12");
    list[0].carries_default_route = 1; list[0].internet = 1;

    strcpy(list[1].name, "WLAN 2");
    list[1].wireless = 1;
    /* A P2P NIC may also carry a higher-metric default route from the phone's
     * DHCP; it is still selectable because it is not the internet route. */
    list[1].carries_default_route = 1;
    list[1].internet = 0;

    strcpy(list[2].name, "Ethernet");
    list[2].wireless = 0;

    if (mic_join_pick(list, 3, "WLAN", 0, &idx) == MIC_JOIN_PICK_INTERNET_NIC) bits |= 1;
    if (mic_join_pick(list, 3, "WLAN", 1, &idx) == MIC_JOIN_PICK_OK && idx == 0) bits |= 2;
    if (mic_join_pick(list, 3, "WLAN 2", 0, &idx) == MIC_JOIN_PICK_OK && idx == 1) bits |= 4;
    if (mic_join_pick(list, 3, "Ethernet", 0, &idx) == MIC_JOIN_PICK_NOT_WIRELESS) bits |= 8;
    if (mic_join_pick(list, 3, "", 0, &idx) == MIC_JOIN_PICK_BAD_ARG) bits |= 16;
    if (mic_join_pick(list, 3, "WLAN 3", 0, &idx) == MIC_JOIN_PICK_NOT_FOUND) bits |= 32;
    return bits; /* expected 63 */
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
    DWORD set_flags;
    WINBOOL set_overwrite;
    LPCWSTR set_security;
    PVOID set_reserved;
    DWORD *set_reason_ptr;
    wchar_t set_xml[4096];
    DWORD set_rc;
    DWORD connect_rc;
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
    (void)h; (void)guid;
    g_fake.set_profile_calls++;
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
    (void)h; (void)guid; (void)reserved;
    return ERROR_SUCCESS;
}
static DWORD WINAPI fake_delete_profile(HANDLE h, const GUID *guid, LPCWSTR name, PVOID reserved)
{
    (void)h; (void)guid; (void)name; (void)reserved;
    return ERROR_SUCCESS;
}
static VOID WINAPI fake_free(PVOID p) { (void)p; }

__declspec(dllexport) int __cdecl ml_join_test_wlan_set_profile_args(void)
{
    MicJoinIface nic;
    MicJoinChanges changes;
    MicJoinWlanApi api;
    char ipv4[16], err[256];
    int rc, bits = 0;

    memset(&nic, 0, sizeof(nic));
    strcpy(nic.name, "WLAN 2");
    nic.wireless = 1;
    nic.index = 4;
    strcpy(nic.guid, "{251fbe41-09f7-487e-b1df-48723c9fa875}");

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

    mic_join_set_wlan_api(&api);
    rc = mic_join_connect(&nic, "DIRECT-4X-bbbb", "cVN2YHmq", 1, 0, &changes,
                          ipv4, (int)sizeof(ipv4), err, (int)sizeof(err));
    mic_join_set_wlan_api(NULL);

    if (g_fake.open_calls == 1) bits |= 1;
    if (g_fake.set_profile_calls == 1) bits |= 2;
    if (g_fake.set_overwrite == TRUE) bits |= 4;
    if (g_fake.set_reserved == NULL) bits |= 8;
    if (g_fake.set_reason_ptr != NULL) bits |= 16;
    if (g_fake.set_flags == 0 && g_fake.set_security == NULL) bits |= 32;
    if (g_fake.set_xml[0] &&
        wcsstr(g_fake.set_xml, L"<authentication>WPA2PSK</authentication>") &&
        wcsstr(g_fake.set_xml, L"<encryption>AES</encryption>") &&
        wcsstr(g_fake.set_xml, L"<connectionMode>manual</connectionMode>") &&
        wcsstr(g_fake.set_xml, L"<autoSwitch>false</autoSwitch>") &&
        wcsstr(g_fake.set_xml, L"<name>DIRECT-4X-bbbb</name>") &&
        wcsstr(g_fake.set_xml, L"<keyMaterial>cVN2YHmq</keyMaterial>")) bits |= 64;
    if (g_fake.connect_calls == 1) bits |= 128;
    if (changes.profile_added == 1) bits |= 256;
    if (rc == -6) bits |= 512;   /* profile accepted, then association refused */
    if (g_fake.close_calls == 1) bits |= 1024;
    return bits; /* expected 2047 */
}
