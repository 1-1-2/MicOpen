/* Minimal CLI for the phone-GO + PC-WPA2-join path.
 *
 * This is deliberately a standalone tool: it does not change womic.exe,
 * transport.c, cli.c or the release build scripts.  It only drives the
 * already-reviewed join API in src/join.c and records enough state for a
 * directed rollback.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/join.h"

#define JOIN_CLI_MAX_IFACES 32
#define JOIN_CLI_STATE_FILE "join_last.state"

static void usage(void)
{
    printf("join_cli - phone-GO / PC-WPA2 join helper (join ABI %d)\n", mic_join_abi());
    printf("usage:\n");
    printf("  join_cli --list\n");
    printf("  join_cli --if <friendly-name> --ssid <ssid> --pass <passphrase>\n");
    printf("           [--non-broadcast] [--allow-internet-override]\n");
    printf("           [--media-port <port>] [--subnet <cidr>]\n");
    printf("           [--state <path>]\n");
    printf("  join_cli --rollback [--state <path>]\n");
    printf("\nDefault state file: %s (in the current directory)\n", JOIN_CLI_STATE_FILE);
}

static int cli_error(const char *what, int code)
{
    printf("ERROR=%s CODE=%d\n", what, code);
    return code != 0 ? code : 1;
}

static int do_list(void)
{
    MicJoinIface list[JOIN_CLI_MAX_IFACES];
    int n = mic_join_enum(list, JOIN_CLI_MAX_IFACES);
    int i;

    if (n < 0)
        return cli_error("enum", n);
    printf("IFACE_COUNT=%d\n", n);
    for (i = 0; i < n; ++i) {
        printf("IFACE|%s|%s|idx=%u|connected=%d|ipv4=%s|internet=%d\n",
               list[i].name, list[i].guid, list[i].index,
               list[i].connected, list[i].ipv4, list[i].internet);
    }
    return 0;
}

static int save_state(const MicJoinIface *nic, const char *ssid,
                      int media_port, const char *subnet,
                      const MicJoinChanges *c, const char *path)
{
    FILE *f = fopen(path, "w");
    if (!f)
        return cli_error("state-write", -1);
    fprintf(f, "IFACE=%s\nSSID=%s\nMEDIA_PORT=%u\nSUBNET=%s\n"
               "PROFILE_ADDED=%d\nFIREWALL_ADDED=%d\nMETRIC_CHANGED=%d\n"
               "ORIGINAL_METRIC=%u\nPROFILE_NAME=%s\n",
            nic->name, ssid, (unsigned)media_port, subnet ? subnet : "",
            c->profile_added, c->firewall_added, c->metric_changed,
            c->original_metric, c->profile_name);
    if (fclose(f) != 0)
        return cli_error("state-close", -1);
    printf("STATE_FILE=%s\n", path);
    return 0;
}

static int read_state_text(FILE *f, const char *prefix, char *value, size_t cap)
{
    char line[512];
    char *start;
    size_t prefix_len = strlen(prefix);
    size_t len;

    if (!fgets(line, sizeof(line), f))
        return -1;
    if (strncmp(line, prefix, prefix_len) != 0)
        return -1;
    start = line + prefix_len;
    len = strlen(start);
    while (len > 0 && (start[len - 1] == '\n' || start[len - 1] == '\r'))
        start[--len] = '\0';
    if (len >= cap)
        return -1;
    memcpy(value, start, len + 1);
    return 0;
}

static int read_state_uint(FILE *f, const char *prefix, unsigned *out)
{
    char value[64], extra;
    if (read_state_text(f, prefix, value, sizeof(value)) != 0)
        return -1;
    return sscanf(value, "%u %c", out, &extra) == 1 ? 0 : -1;
}

static int read_state_int(FILE *f, const char *prefix, int *out)
{
    char value[64], extra;
    if (read_state_text(f, prefix, value, sizeof(value)) != 0)
        return -1;
    return sscanf(value, "%d %c", out, &extra) == 1 ? 0 : -1;
}

static int do_rollback(const char *path)
{
    FILE *f = fopen(path, "r");
    char ifname[256] = {0}, ssid[64] = {0}, subnet[64] = {0};
    unsigned port = 0, orig_metric = 0;
    int profile = 0, firewall = 0, metric_changed = 0;
    MicJoinIface list[JOIN_CLI_MAX_IFACES];
    MicJoinChanges c;
    char err[512];
    char profile_name[64] = {0};
    int n, idx = -1, pick, rc;

    if (!f)
        return cli_error("state-read", -1);
    if (read_state_text(f, "IFACE=", ifname, sizeof(ifname)) != 0 ||
        read_state_text(f, "SSID=", ssid, sizeof(ssid)) != 0 ||
        read_state_uint(f, "MEDIA_PORT=", &port) != 0 ||
        read_state_text(f, "SUBNET=", subnet, sizeof(subnet)) != 0 ||
        read_state_int(f, "PROFILE_ADDED=", &profile) != 0 ||
        read_state_int(f, "FIREWALL_ADDED=", &firewall) != 0 ||
        read_state_int(f, "METRIC_CHANGED=", &metric_changed) != 0 ||
        read_state_uint(f, "ORIGINAL_METRIC=", &orig_metric) != 0) {
        fclose(f);
        return cli_error("state-parse", -1);
    }
    (void)read_state_text(f, "PROFILE_NAME=", profile_name, sizeof(profile_name));
    fclose(f);

    n = mic_join_enum(list, JOIN_CLI_MAX_IFACES);
    if (n < 0)
        return cli_error("enum", n);
    pick = mic_join_pick(list, n, ifname, 1, &idx);
    if (pick != MIC_JOIN_PICK_OK)
        return cli_error("pick-for-rollback", pick);

    memset(&c, 0, sizeof(c));
    c.profile_added = profile;
    c.firewall_added = firewall;
    c.metric_changed = metric_changed;
    c.original_metric = orig_metric;
    c.media_port = port;
    snprintf(c.firewall_subnet, sizeof(c.firewall_subnet), "%s", subnet);
    /* Optional trailing field: old state files fall back to the SSID name. */
    if (profile_name[0])
        snprintf(c.profile_name, sizeof(c.profile_name), "%s", profile_name);

    err[0] = '\0';
    rc = mic_join_rollback(&list[idx], ssid, &c, err, sizeof(err));
    if (rc != 0) {
        printf("ERROR=%s CODE=%d\n", err[0] ? err : "rollback", rc);
        return rc;
    }
    printf("STATUS=ROLLBACK_OK IFACE=%s SSID=%s\n", ifname, ssid);
    return 0;
}

int main(int argc, char **argv)
{
    const char *ifname = NULL, *ssid = NULL, *pass = NULL;
    const char *subnet = NULL, *state = JOIN_CLI_STATE_FILE;
    int non_broadcast = 0, override = 0, media_port = 0;
    int rollback = 0;
    int i, n, idx = -1, pick, rc;
    MicJoinIface list[JOIN_CLI_MAX_IFACES];
    MicJoinChanges c;
    char ipv4[16] = {0}, err[512];

    SetConsoleOutputCP(CP_UTF8);

    if (argc == 1) {
        usage();
        return 0;
    }
    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--list") == 0) {
            return do_list();
        } else if (strcmp(argv[i], "--rollback") == 0) {
            rollback = 1;
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            usage();
            return 0;
        } else if (strcmp(argv[i], "--non-broadcast") == 0) {
            non_broadcast = 1;
        } else if (strcmp(argv[i], "--allow-internet-override") == 0) {
            override = 1;
        } else if (strcmp(argv[i], "--if") == 0 && i + 1 < argc) {
            ifname = argv[++i];
        } else if (strcmp(argv[i], "--ssid") == 0 && i + 1 < argc) {
            ssid = argv[++i];
        } else if (strcmp(argv[i], "--pass") == 0 && i + 1 < argc) {
            pass = argv[++i];
        } else if (strcmp(argv[i], "--subnet") == 0 && i + 1 < argc) {
            subnet = argv[++i];
        } else if (strcmp(argv[i], "--media-port") == 0 && i + 1 < argc) {
            media_port = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--state") == 0 && i + 1 < argc) {
            state = argv[++i];
        } else {
            printf("ERROR=UNKNOWN_ARG ARG=%s\n", argv[i]);
            return 1;
        }
    }

    if (rollback)
        return do_rollback(state);
    if (!ifname || !ssid || !pass)
        return cli_error("missing --if/--ssid/--pass", 1);
    if (media_port < 0 || media_port > 65535)
        return cli_error("bad --media-port", 1);

    n = mic_join_enum(list, JOIN_CLI_MAX_IFACES);
    if (n < 0)
        return cli_error("enum", n);
    pick = mic_join_pick(list, n, ifname, override, &idx);
    if (pick != MIC_JOIN_PICK_OK)
        return cli_error("pick", pick);

    memset(&c, 0, sizeof(c));
    err[0] = '\0';
    rc = mic_join_connect(&list[idx], ssid, pass, non_broadcast, override,
                          &c, ipv4, sizeof(ipv4), err, sizeof(err));
    if (rc != 0) {
        char rb_err[512];
        printf("ERROR=%s CODE=%d\n", err[0] ? err : "connect", rc);
        if (c.profile_added || c.metric_changed || c.firewall_added)
            mic_join_rollback(&list[idx], ssid, &c, rb_err, sizeof(rb_err));
        return rc;
    }

    if (subnet && media_port > 0) {
        rc = mic_join_firewall_apply(subnet, (unsigned)media_port, 1,
                                     err, sizeof(err));
        if (rc != 0) {
            char rb_err[512];
            printf("ERROR=%s CODE=%d\n", err[0] ? err : "firewall", rc);
            c.firewall_added = 0; /* the failed apply did not create a rule */
            mic_join_rollback(&list[idx], ssid, &c, rb_err, sizeof(rb_err));
            return rc;
        }
        c.firewall_added = 1;
        c.media_port = (unsigned)media_port;
        snprintf(c.firewall_subnet, sizeof(c.firewall_subnet), "%s", subnet);
    }

    printf("STATUS=JOIN_OK IFACE=%s SSID=%s P2P_IP=%s MEDIA_PORT=%d\n",
           ifname, ssid, ipv4, media_port);
    return save_state(&list[idx], ssid, (unsigned)media_port,
                      subnet ? subnet : "", &c, state);
}
