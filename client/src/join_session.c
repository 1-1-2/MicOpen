/* join_session.c — formal phone-GO join + bound engine session orchestration.
 *
 * The worker owns one join attempt at a time: enumerate/pick NIC, ordinary
 * WPA2-PSK join through join.c, construct the direct-join engine launch with
 * the P2P IPv4 as local bind, start the engine, and monitor the session.
 * Stopping/cancelling or any join/handshake failure stops the engine first
 * and then rolls back only this attempt's profile/metric/firewall changes.
 * No subprocess, WinRT pairing, background task or socket survives the worker.
 */
#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#include <process.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "join_session.h"

static INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;
static CRITICAL_SECTION g_cs;
static MicJoinSessionConfig g_cfg;
static volatile LONG g_cancel;
static HANDLE g_worker;
static int g_phase;
static int g_engine_started;
static int g_canceled;
static char g_local_ipv4[16];
static char g_host[64];
static char g_error[256];

static BOOL CALLBACK join_session_init_once(PINIT_ONCE once, PVOID param, PVOID *context)
{
    (void)once; (void)param; (void)context;
    InitializeCriticalSection(&g_cs);
    return TRUE;
}

static void ensure_init(void)
{
    InitOnceExecuteOnce(&g_once, join_session_init_once, NULL, NULL);
}

static int cancel_requested(void)
{
    return InterlockedCompareExchange(&g_cancel, 0, 0) != 0;
}

static int field_len(const char *s, size_t cap, size_t *out)
{
    const char *n;
    if (!s || !out) return 0;
    n = (const char *)memchr(s, 0, cap);
    if (!n) return 0;
    *out = (size_t)(n - s);
    return 1;
}

static int ipv4_literal(const char *s)
{
    int part = 0, digits = 0;
    unsigned value = 0;
    const char *p = s;
    if (!s || !*s) return 0;
    for (;;) {
        if (*p >= '0' && *p <= '9') {
            if (++digits > 3) return 0;
            value = value * 10u + (unsigned)(*p - '0');
            if (value > 255u) return 0;
            p++;
            continue;
        }
        if (digits == 0) return 0;
        part++;
        if (part == 4) return *p == 0;
        if (*p != '.') return 0;
        p++;
        digits = 0;
        value = 0;
    }
}

static int validate_config(const MicJoinSessionConfig *cfg, char *error, int cap)
{
    size_t n, i;
    if (!cfg) {
        if (error && cap > 0) snprintf(error, (size_t)cap, "无线直连配置为空");
        return 0;
    }
    if (!field_len(cfg->interface_name, sizeof(cfg->interface_name), &n) || n < 1) {
        if (error && cap > 0) snprintf(error, (size_t)cap, "请选择本机无线网卡");
        return 0;
    }
    if (!field_len(cfg->ssid, sizeof(cfg->ssid), &n) || n < 1 || n > 32) {
        if (error && cap > 0) snprintf(error, (size_t)cap, "手机显示的组名须为 1-32 字节");
        return 0;
    }
    if (!field_len(cfg->passphrase, sizeof(cfg->passphrase), &n) || n < 8 || n > 63) {
        if (error && cap > 0) snprintf(error, (size_t)cap, "口令须为 8-63 位 WPA2-PSK 口令");
        return 0;
    }
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)cfg->passphrase[i];
        if (c < 0x20 || c > 0x7E) {
            if (error && cap > 0) snprintf(error, (size_t)cap, "口令含有不支持的字符");
            return 0;
        }
    }
    if (!field_len(cfg->host, sizeof(cfg->host), &n) || n >= sizeof(cfg->host)) {
        if (error && cap > 0) snprintf(error, (size_t)cap, "手机地址过长");
        return 0;
    }
    if (n > 0 && !ipv4_literal(cfg->host)) {
        if (error && cap > 0) snprintf(error, (size_t)cap, "手机 P2P 地址须为 IPv4 字面量");
        return 0;
    }
    if (cfg->port < 1 || cfg->port > 65535) {
        if (error && cap > 0) snprintf(error, (size_t)cap, "控制端口须为 1-65535");
        return 0;
    }
    if (cfg->media_port < 0 || cfg->media_port > 65535) {
        if (error && cap > 0) snprintf(error, (size_t)cap, "媒体端口须为 0（随机）或 1-65535");
        return 0;
    }
    if (cfg->rate != 8000 && cfg->rate != 16000 && cfg->rate != 48000) {
        if (error && cap > 0) snprintf(error, (size_t)cap, "采样率仅支持 8000/16000/48000");
        return 0;
    }
    if (cfg->buffer_ms != 26 && cfg->buffer_ms != 60 && cfg->buffer_ms != 120) {
        if (error && cap > 0) snprintf(error, (size_t)cap, "缓冲档位仅支持 26/60/120");
        return 0;
    }
    if (cfg->gain_db10 < -600 || cfg->gain_db10 > 140) {
        if (error && cap > 0) snprintf(error, (size_t)cap, "本地增益超出范围");
        return 0;
    }
    if (cfg->feed != DEV_FEED_IOCTL && cfg->feed != DEV_FEED_WRITE) {
        if (error && cap > 0) snprintf(error, (size_t)cap, "灌音方式仅支持 ioctl/write");
        return 0;
    }
    return 1;
}

static void append_error(char *error, int cap, const char *extra)
{
    size_t used;
    if (!error || cap <= 0 || !extra || !extra[0]) return;
    used = strlen(error);
    if (used + 1 >= (size_t)cap) return;
    snprintf(error + used, (size_t)cap - used, "%s%s", used ? "；" : "", extra);
}

static unsigned __stdcall join_session_worker(void *unused)
{
    MicJoinSessionConfig cfg;
    MicJoinIface list[32], nic;
    MicJoinChanges changes;
    EngLaunch launch;
    char error[256] = {0}, local_ipv4[16] = {0}, gateway[16] = {0};
    int n, idx = -1, pick, rc;
    int have_nic = 0, engine_started = 0, became_active = 0;
    int canceled = 0, engine_failed = 0, rollback_failed = 0;
    (void)unused;

    EnterCriticalSection(&g_cs);
    cfg = g_cfg;
    LeaveCriticalSection(&g_cs);
    memset(&nic, 0, sizeof(nic));
    memset(&changes, 0, sizeof(changes));

    n = mic_join_enumerate(list, 32);
    if (n < 0) {
        snprintf(error, sizeof(error), "无法枚举本机无线网卡");
        goto done;
    }
    pick = mic_join_pick(list, n, cfg.interface_name, 0, &idx);
    if (pick != MIC_JOIN_PICK_OK) {
        snprintf(error, sizeof(error), "%s", mic_join_pick_reason(pick));
        goto done;
    }
    nic = list[idx];
    have_nic = 1;

    rc = mic_join_connect_ex(&nic, cfg.ssid, cfg.passphrase, cfg.non_broadcast, 0,
                             &g_cancel, &changes, local_ipv4, (int)sizeof(local_ipv4),
                             error, (int)sizeof(error));
    if (rc != 0) {
        if (rc == -12 || cancel_requested()) canceled = 1;
        goto done;
    }
    if (cancel_requested()) {
        canceled = 1;
        snprintf(error, sizeof(error), "已取消加入");
        goto done;
    }

    /* Re-read the joined interface so prefix/gateway come from the same
     * source as the join wait (injected in tests, real in production). */
    {
        char ip[16] = {0}, gw[16] = {0};
        unsigned prefix = 0;
        if (mic_join_interface_info(nic.index, ip, (int)sizeof(ip), &prefix,
                                    gw, (int)sizeof(gw)) != 1 || !ip[0]) {
            snprintf(error, sizeof(error), "加入后未取得有效 IPv4");
            goto done;
        }
        snprintf(local_ipv4, sizeof(local_ipv4), "%s", ip);
        if (gw[0]) snprintf(gateway, sizeof(gateway), "%s", gw);
    }

    {
        const char *host = cfg.host[0] ? cfg.host : gateway;
        if (!host[0] || !ipv4_literal(host)) {
            snprintf(error, sizeof(error),
                     "无法确定手机 P2P 地址（未取得有效网关，请在配置中提供手机地址）");
            goto done;
        }
        if (!eng_launch_init_direct_join(&launch, local_ipv4, host, cfg.port,
                                         cfg.media_port, cfg.rate, cfg.buffer_ms,
                                         cfg.gain_db10, cfg.feed,
                                         error, (int)sizeof(error)))
            goto done;
        if (!eng_launch_check(&launch, error, (int)sizeof(error))) goto done;
        EnterCriticalSection(&g_cs);
        snprintf(g_local_ipv4, sizeof(g_local_ipv4), "%s", local_ipv4);
        snprintf(g_host, sizeof(g_host), "%s", host);
        LeaveCriticalSection(&g_cs);
        if (cancel_requested()) {
            canceled = 1;
            snprintf(error, sizeof(error), "已取消加入");
            goto done;
        }
        if (!eng_start(&launch, error, (int)sizeof(error))) goto done;
        engine_started = 1;
        EnterCriticalSection(&g_cs);
        g_engine_started = 1;
        LeaveCriticalSection(&g_cs);
    }

    /* Live for the whole session so a later engine failure or cancellation
     * triggers the same owned rollback; stop waits on this worker. */
    for (;;) {
        EngineStats st;
        if (cancel_requested()) {
            if (!became_active) canceled = 1;
            break;
        }
        eng_snapshot(&st);
        if (st.state == ST_HANDSHAKE || st.state == ST_STREAMING) {
            if (!became_active) {
                became_active = 1;
                EnterCriticalSection(&g_cs);
                if (g_phase == MIC_JOIN_SESSION_JOINING)
                    g_phase = MIC_JOIN_SESSION_ACTIVE;
                LeaveCriticalSection(&g_cs);
            }
        }
        if (st.state == ST_ERROR) {
            engine_failed = 1;
            snprintf(error, sizeof(error), "%s",
                     st.last_error[0] ? st.last_error : "会话连接失败");
            break;
        }
        if (st.state == ST_IDLE) break;
        Sleep(20);
    }

done:
    if (engine_started) {
        eng_stop();
        engine_started = 0;
    }
    {
        char rb_err[256] = {0};
        int rb = 0;
        if (have_nic && (changes.profile_added || changes.metric_changed ||
                         changes.firewall_added)) {
            rb = mic_join_rollback(&nic, cfg.ssid, &changes, rb_err, (int)sizeof(rb_err));
        }
        if (rb != 0) {
            rollback_failed = 1;
            append_error(error, (int)sizeof(error),
                         rb_err[0] ? rb_err : "无线直连回滚失败");
        }
    }

    EnterCriticalSection(&g_cs);
    g_engine_started = 0;
    g_canceled = canceled ? 1 : 0;
    if (canceled && !rollback_failed && !engine_failed) {
        g_phase = MIC_JOIN_SESSION_IDLE;
        snprintf(g_error, sizeof(g_error), "%s", error[0] ? error : "已取消加入");
        g_local_ipv4[0] = 0;
        g_host[0] = 0;
    } else if (error[0]) {
        g_phase = MIC_JOIN_SESSION_ERROR;
        snprintf(g_error, sizeof(g_error), "%s", error);
    } else {
        g_phase = MIC_JOIN_SESSION_IDLE;
        g_error[0] = 0;
        g_local_ipv4[0] = 0;
        g_host[0] = 0;
    }
    SecureZeroMemory(g_cfg.passphrase, sizeof(g_cfg.passphrase));
    LeaveCriticalSection(&g_cs);
    SecureZeroMemory(cfg.passphrase, sizeof(cfg.passphrase));
    return 0;
}

void mic_join_session_config_init(MicJoinSessionConfig *cfg)
{
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));
    cfg->port = 8125;
    cfg->media_port = 0;
    cfg->rate = 48000;
    cfg->buffer_ms = 120;
    cfg->gain_db10 = 0;
    cfg->feed = DEV_FEED_WRITE;
    cfg->non_broadcast = 1;
}

int mic_join_session_start(const MicJoinSessionConfig *cfg, char *error, int cap)
{
    if (error && cap > 0) error[0] = 0;
    ensure_init();
    if (!validate_config(cfg, error, cap)) return 0;

    EnterCriticalSection(&g_cs);
    if (g_phase == MIC_JOIN_SESSION_JOINING || g_phase == MIC_JOIN_SESSION_ACTIVE) {
        if (error && cap > 0)
            snprintf(error, (size_t)cap, "无线直连会话正在运行，请先停止或等待结束");
        LeaveCriticalSection(&g_cs);
        return 0;
    }
    if (g_worker) {
        /* Previous worker reached a terminal state; reap it before reusing
         * the single-session slot so no thread handle accumulates. */
        WaitForSingleObject(g_worker, INFINITE);
        CloseHandle(g_worker);
        g_worker = NULL;
    }
    SecureZeroMemory(&g_cfg, sizeof(g_cfg));
    g_cfg = *cfg;
    InterlockedExchange(&g_cancel, 0);
    g_phase = MIC_JOIN_SESSION_JOINING;
    g_engine_started = 0;
    g_canceled = 0;
    g_local_ipv4[0] = 0;
    g_host[0] = 0;
    g_error[0] = 0;
    g_worker = (HANDLE)_beginthreadex(NULL, 0, join_session_worker, NULL, 0, NULL);
    if (!g_worker) {
        g_phase = MIC_JOIN_SESSION_IDLE;
        if (error && cap > 0) snprintf(error, (size_t)cap, "无法启动无线直连加入线程");
        LeaveCriticalSection(&g_cs);
        return 0;
    }
    LeaveCriticalSection(&g_cs);
    return 1;
}

void mic_join_session_cancel(void)
{
    ensure_init();
    InterlockedExchange(&g_cancel, 1);
}

void mic_join_session_stop_with_status(MicJoinSessionStatus *terminal)
{
    HANDLE h = NULL;
    ensure_init();
    EnterCriticalSection(&g_cs);
    InterlockedExchange(&g_cancel, 1);
    h = g_worker;
    LeaveCriticalSection(&g_cs);
    if (h) {
        WaitForSingleObject(h, INFINITE);
        EnterCriticalSection(&g_cs);
        if (g_worker == h) {
            CloseHandle(h);
            g_worker = NULL;
        }
        LeaveCriticalSection(&g_cs);
    }
    EnterCriticalSection(&g_cs);
    if (terminal) {
        memset(terminal, 0, sizeof(*terminal));
        terminal->phase = g_phase;
        terminal->engine_started = g_engine_started;
        terminal->canceled = g_canceled;
        snprintf(terminal->local_ipv4, sizeof(terminal->local_ipv4), "%s", g_local_ipv4);
        snprintf(terminal->host, sizeof(terminal->host), "%s", g_host);
        snprintf(terminal->error, sizeof(terminal->error), "%s", g_error);
    }
    g_phase = MIC_JOIN_SESSION_IDLE;
    g_engine_started = 0;
    g_canceled = 0;
    g_error[0] = 0;
    g_local_ipv4[0] = 0;
    g_host[0] = 0;
    SecureZeroMemory(g_cfg.passphrase, sizeof(g_cfg.passphrase));
    LeaveCriticalSection(&g_cs);
}

void mic_join_session_stop(void)
{
    mic_join_session_stop_with_status(NULL);
}

void mic_join_session_status(MicJoinSessionStatus *out)
{
    if (!out) return;
    ensure_init();
    memset(out, 0, sizeof(*out));
    EnterCriticalSection(&g_cs);
    out->phase = g_phase;
    out->engine_started = g_engine_started;
    out->canceled = g_canceled;
    snprintf(out->local_ipv4, sizeof(out->local_ipv4), "%s", g_local_ipv4);
    snprintf(out->host, sizeof(out->host), "%s", g_host);
    snprintf(out->error, sizeof(out->error), "%s", g_error);
    LeaveCriticalSection(&g_cs);
}
