#ifndef MICLINK_JOIN_H
#define MICLINK_JOIN_H

#include <windows.h>
#include <wlanapi.h>

/* Windows join path: phone is the Wi-Fi Direct group owner, the PC joins the
 * group as a plain WPA2-PSK station on a second wireless NIC.
 *
 * This module is intentionally independent from miclink-direct.dll and from
 * MIC_DIRECT_ABI (3): the join path never calls WinRT system pairing.  It is
 * plain C using the WLAN API (wlanapi.dll) and the IP helper API.
 *
 * Hardware-independent policy helpers (interface pick, profile XML, route
 * metric, firewall rule scope, rollback plan) are exported so native tests
 * can exercise them without a radio.
 */

#define MICLINK_JOIN_ABI 1

/* WLAN API injection seam.  mic_join_connect() calls these pointers instead
 * of the imported functions directly, so a native test can install a fake
 * that records arguments without opening a radio.  Production leaves them at
 * the real WLAN API. */
typedef struct {
    DWORD (WINAPI *open)(DWORD, PVOID, PDWORD, PHANDLE);
    DWORD (WINAPI *close)(HANDLE, PVOID);
    DWORD (WINAPI *set_profile)(HANDLE, const GUID *, DWORD, LPCWSTR, LPCWSTR,
                                WINBOOL, PVOID, DWORD *);
    DWORD (WINAPI *connect)(HANDLE, const GUID *, PWLAN_CONNECTION_PARAMETERS, PVOID);
    DWORD (WINAPI *query_interface)(HANDLE, const GUID *, WLAN_INTF_OPCODE, PVOID,
                                    PDWORD, PVOID *, WLAN_OPCODE_VALUE_TYPE *);
    DWORD (WINAPI *disconnect)(HANDLE, const GUID *, PVOID);
    DWORD (WINAPI *delete_profile)(HANDLE, const GUID *, LPCWSTR, PVOID);
    VOID (WINAPI *free_memory)(PVOID);
} MicJoinWlanApi;

#ifdef MICLINK_JOIN_TEST
/* Test-only: install a fake WLAN API (NULL restores the real API). */
void mic_join_set_wlan_api(const MicJoinWlanApi *api);
#endif

typedef struct {
    char name[256];   /* Windows interface friendly name, UTF-8 */
    char guid[64];    /* WLAN interface GUID string "{...}" */
    unsigned index;   /* IPv4 interface index */
    int wireless;     /* 1 for 802.11 adapters */
    int connected;
    int has_ipv4;
    char ipv4[16];
    int carries_default_route;
    int internet;     /* best (lowest metric) default route is on this NIC */
} MicJoinIface;

enum {
    MIC_JOIN_PICK_OK = 0,
    MIC_JOIN_PICK_BAD_ARG = -1,
    MIC_JOIN_PICK_NOT_FOUND = -2,
    MIC_JOIN_PICK_NOT_WIRELESS = -3,
    MIC_JOIN_PICK_INTERNET_NIC = -4
};

enum {
    MIC_JOIN_RB_NONE = 0,
    MIC_JOIN_RB_DISCONNECT = 1,
    MIC_JOIN_RB_DELETE_PROFILE = 2,
    MIC_JOIN_RB_DELETE_FIREWALL = 3,
    MIC_JOIN_RB_RESTORE_METRIC = 4
};

typedef struct {
    int profile_added;
    int firewall_added;
    int metric_changed;
    unsigned original_metric;
    unsigned media_port;
    char firewall_subnet[64];
    /* Per-attempt profile name created by mic_join_connect_ex().  Rollback
     * deletes exactly this profile (never another profile with the same SSID).
     * Empty means legacy state: fall back to the SSID for old state files. */
    char profile_name[64];
} MicJoinChanges;

/* Hardware abstraction used by the join path beyond the WLAN API.  Production
 * uses the real address/route/metric/firewall implementations; tests can
 * replace them under MICLINK_JOIN_TEST and exercise a full join without a
 * radio, network configuration change, or subprocess. */
typedef struct {
    /* 1 = valid IPv4 found (prefix/gateway filled when available), 0 = not yet,
     * negative = error. */
    int (*query_ipv4)(unsigned index, char *ipv4, int ipv4cap, unsigned *prefix,
                      char *gateway, int gatewaycap);
    int (*default_routes)(unsigned self_index, unsigned *other_metric,
                          unsigned *self_metric, int *self_has);
    int (*get_metric)(unsigned index, unsigned *metric);
    int (*set_metric)(unsigned index, unsigned metric);
    void (*sleep_ms)(unsigned ms);
    int (*firewall_apply)(const char *rule_name, const char *subnet,
                          unsigned port, int add, char *error, int cap);
    int (*firewall_exists)(const char *rule_name, int *exists, char *error, int cap);
    /* Enumerate candidate interfaces (wireless only in production). */
    int (*enum_ifaces)(MicJoinIface *out, int cap);
    /* 1 = selected interface is link-up, 0 = still down.  Optional; NULL keeps
     * the legacy IPv4-only wait for hardware-independent test doubles. */
    int (*iface_link_up)(unsigned index, const char *guid);
} MicJoinSystemApi;

#ifdef MICLINK_JOIN_TEST
/* Test-only: install a fake system seam (NULL restores the real one). */
void mic_join_set_system_api(const MicJoinSystemApi *api);
#endif

int mic_join_abi(void);

/* Enumerate 802.11 adapters.  Returns count, or negative on error. */
int mic_join_enum(MicJoinIface *out, int cap);
/* Enumerate 802.11 adapters plus physical Ethernet adapters so the ordinary
 * direct-join UI can explain why a listed NIC cannot be selected.  Eligibility
 * is still decided by mic_join_pick(); this adds no override. */
int mic_join_enum_all(MicJoinIface *out, int cap);
/* Enumerate through the installed system seam (real adapters in production,
 * injected candidates in hardware-independent tests). */
int mic_join_enumerate(MicJoinIface *out, int cap);

/* Best-effort band hint for a WLAN interface GUID (from
 * WlanGetInterfaceCapability).  Returns MIC_JOIN_BAND_24_ONLY only when the
 * adapter reports legacy 2.4 GHz / 802.11n PHYs and no 5 GHz-capable PHY;
 * otherwise UNKNOWN.  UNKNOWN is honest uncertainty, never a promise. */
#define MIC_JOIN_BAND_UNKNOWN 0
#define MIC_JOIN_BAND_24_ONLY 1
int mic_join_band_hint(const char *guid);

/* Explicit selection: the caller must name the interface.  Any NIC that
 * carries a default route or internet is refused unless the legacy diagnostic
 * override is explicitly set (the product path never sets it). */
int mic_join_pick(const MicJoinIface *list, int count, const char *requested,
                  int allow_internet_override, int *out_index);

/* WPA2PSK + AES, connectionMode=manual, autoSwitch=false.  Returns 0 on ok. */
int mic_join_profile_xml(const char *ssid, const char *passphrase, int non_broadcast,
                         char *xml, int cap);
/* Same profile XML, with an explicit profile name (WLAN profile name is
 * independent from the SSID and lets each attempt own exactly one profile). */
int mic_join_profile_xml_named(const char *profile_name, const char *ssid,
                               const char *passphrase, int non_broadcast,
                               char *xml, int cap);

/* 1 when the P2P default route would win over the internet default route and
 * the selected interface metric must be raised; 0 when no change is needed. */
int mic_join_route_needs_metric(unsigned primary_metric, unsigned p2p_metric,
                                unsigned *new_metric);

int mic_join_firewall_rule_name(unsigned port, char *name, int cap);
int mic_join_firewall_scope(const char *subnet, char *out, int cap);
/* Normalise ipv4/prefix to a network CIDR (e.g. 192.168.49.164/24 ->
 * 192.168.49.0/24) for a group-scoped firewall rule. */
int mic_join_subnet_cidr(const char *ipv4, unsigned prefix, char *out, int cap);
int mic_join_firewall_apply(const char *subnet, unsigned port, int add,
                            char *error, int cap);

/* Read the joined interface's current IPv4, prefix and gateway through the
 * system seam.  Returns 1 found, 0 not ready, negative on error. */
int mic_join_interface_info(unsigned index, char *ipv4, int ipv4cap,
                            unsigned *prefix, char *gateway, int gatewaycap);
/* Human-readable reason for a mic_join_pick() code. */
const char *mic_join_pick_reason(int code);

/* Ordered, directed rollback actions for the changes of this attempt. */
int mic_join_rollback_plan(const MicJoinChanges *changes, int *actions, int cap);

/* Create the profile on the selected NIC only, associate, wait for IPv4, and
 * raise the selected NIC metric only when its default route would hijack the
 * internet default route.  On failure the caller must call
 * mic_join_rollback() with the partially filled changes. */
int mic_join_connect(const MicJoinIface *nic, const char *ssid, const char *passphrase,
                     int non_broadcast, int allow_internet_override, MicJoinChanges *changes,
                     char *ipv4, int ipv4cap, char *error, int cap);
/* Same as mic_join_connect(), with an optional cancellation flag.  Checks it
 * while waiting for association/IPv4 and returns -12 when cancelled; the
 * caller still owns rollback of the partially filled changes. */
int mic_join_connect_ex(const MicJoinIface *nic, const char *ssid, const char *passphrase,
                        int non_broadcast, int allow_internet_override,
                        const volatile LONG *cancel, MicJoinChanges *changes,
                        char *ipv4, int ipv4cap, char *error, int cap);

int mic_join_rollback(const MicJoinIface *nic, const char *ssid,
                      const MicJoinChanges *changes, char *error, int cap);

#endif
