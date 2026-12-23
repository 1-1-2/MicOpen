/* test_architecture.c — 硬件无关的架构测试。
 *
 * 覆盖：
 *   1. 连接层 模式 → 会话能力 的对应关系（含预留的本地绑定地址默认值）；
 *   2. 音频引擎启动单的校验（不启动任何真实会话/设备/网络）。
 *   3. 引擎会话生命周期：回环地址上的连续连接失败、线程收尾后再次启动，
 *      以及显式停止等待握手的会话后回到空闲并可再次启动。
 *
 * 只链接 transport.c 与 engine.c（引擎的硬件/监听/解码依赖用本文件的桩替代），
 * 不触碰真实无线网卡、手机、驱动或网络配置；生命周期测试只连接本机回环。
 */
#include "../src/app.h"
#include "../src/transport.h"
#include "../src/join.h"
#include "../src/join_session.h"
#include "../src/monitor.h"
#include "../src/devio.h"
#include "../src/opusdec.h"
#include <ws2tcpip.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <wchar.h>

static int g_failures;
static int g_checks;

static void check(int ok, const char *what)
{
    g_checks++;
    if (ok) {
        printf("PASS %s\n", what);
    } else {
        g_failures++;
        printf("FAIL %s\n", what);
    }
}

/* ------------------------------------------------- engine.c 的外部依赖桩 */
/* 这些桩不打开虚拟麦克风、解码器或监听；生命周期测试只启动连接本机回环的引擎。 */
int devio_open(void) { return 0; }
void devio_close(void) {}
int devio_is_open(void) { return 0; }
int devio_probe(int *val) { if (val) *val = 3; return 0; }
int devio_start(int capacity, DevFeedMode mode) { (void)capacity; (void)mode; return 0; }
int devio_stop(void) { return 1; }
int devio_write(const void *pcm, int bytes) { (void)pcm; (void)bytes; return 0; }
int devio_rehandshake(void) { return 0; }
int devio_handshake_ok(void) { return 0; }
int devio_capacity(void) { return 0; }
int devio_written_bytes(void) { return 0; }
const char *devio_last_error(void) { return "test stub"; }

int opusdec_open(int rate) { (void)rate; return 0; }
void opusdec_close(void) {}
int opusdec_ready(void) { return 0; }
int opusdec_decode(const unsigned char *pkt, int len, int16_t *out, int cap, int fec)
{
    (void)pkt; (void)len; (void)out; (void)cap; (void)fec;
    return 0;
}
const char *opusdec_source(void) { return "test stub"; }

int monitor_enable(int on) { (void)on; return 0; }
void monitor_feed(const int16_t *pcm, int samples) { (void)pcm; (void)samples; }
void monitor_flush(void) {}

/* ------------------------------------------------ 模式 → 会话能力 映射测试 */
typedef struct {
    int mode;
    const char *name;
    TransportMedia media;
    int stream_extension;
    int echo_bypass;
    int connect_retry_refused;
    int connect_cancel_transport;
} CapsExpectation;

static const CapsExpectation k_expected[] = {
    /* Wi-Fi (LAN / hotspot) */
    { TRANSPORT_MODE_WIFI, "wifi", TRANSPORT_MEDIA_UDP, 0, 1, 0, 1 },
    /* Wi-Fi Direct (PC creates group, waits for phone) */
    { TRANSPORT_MODE_DIRECT, "direct", TRANSPORT_MEDIA_UDP, 0, 1, 1, 1 },
    /* Bluetooth RFCOMM */
    { TRANSPORT_MODE_BLUETOOTH, "bluetooth", TRANSPORT_MEDIA_CONTROL_STREAM, 1, 0, 0, 1 },
    /* USB ADB */
    { TRANSPORT_MODE_USB, "usb", TRANSPORT_MEDIA_CONTROL_STREAM, 1, 0, 0, 1 },
    /* hidden TCP diagnostic mode */
    { TRANSPORT_MODE_TCP_DIAGNOSTIC, "tcp-diagnostic", TRANSPORT_MEDIA_CONTROL_STREAM, 1, 0, 0, 1 },
    /* formal phone-GO join: media/receipt bind + TCP source use the P2P IPv4 */
    { TRANSPORT_MODE_DIRECT_JOIN, "direct-join", TRANSPORT_MEDIA_UDP, 0, 1, 1, 1 },
};

static void test_transport_mapping(void)
{
    size_t i;
    int mode;
    for (i = 0; i < sizeof(k_expected) / sizeof(k_expected[0]); i++) {
        const CapsExpectation *e = &k_expected[i];
        TransportChoice choice;
        char label[160];
        memset(&choice, 0xA5, sizeof(choice));
        int ok = transport_select(e->mode, &choice);
        snprintf(label, sizeof(label),
                 "mode %d (%s): select=%d media=%s stream_ext=%d echo=%d retry=%d cancel=%d",
                 e->mode, e->name, ok,
                 e->media == TRANSPORT_MEDIA_UDP ? "udp" : "control-stream",
                 e->stream_extension, e->echo_bypass,
                 e->connect_retry_refused, e->connect_cancel_transport);
        check(ok && choice.mode == e->mode
              && choice.caps.media == e->media
              && choice.caps.stream_extension == e->stream_extension
              && choice.caps.echo_bypass == e->echo_bypass
              && choice.caps.connect_retry_refused == e->connect_retry_refused
              && choice.caps.connect_cancel_transport == e->connect_cancel_transport,
              label);
        /* 预留的本地绑定地址默认必须是“所有地址”（空串），本轮不启用绑定。 */
        check(choice.caps.media_bind[0] == 0 && choice.caps.echo_bind[0] == 0,
              "mode bind defaults to all local addresses");
    }
    /* 未知模式不得被悄悄当成任何一种连接方式。 */
    for (mode = -2; mode <= 12; mode++) {
        TransportChoice choice;
        int known = (mode >= 0 && mode < TRANSPORT_MODE_COUNT);
        if (known) continue;
        memset(&choice, 0xA5, sizeof(choice));
        {
            char label[80];
            snprintf(label, sizeof(label), "unknown mode %d rejected", mode);
            check(!transport_select(mode, &choice) && choice.mode == 0
                  && choice.caps.media == 0 && choice.caps.stream_extension == 0,
                  label);
        }
    }

    /* 会话建立失败时也必须返回该模式的能力说明，而不是只给一个错误 socket。 */
    {
        TransportConnection conn;
        char error[256];
        TransportChoice expected;
        int ok;
        memset(&conn, 0xA5, sizeof(conn));
        error[0] = 0;
        transport_select(TRANSPORT_MODE_BLUETOOTH, &expected);
        ok = transport_connect_session(TRANSPORT_MODE_BLUETOOTH, "not-a-bt-address", 8125,
                                       &conn, error, sizeof(error));
        check(!ok && conn.sock == INVALID_SOCKET
              && memcmp(&conn.caps, &expected.caps, sizeof(expected.caps)) == 0
              && error[0] != 0,
              "failed bluetooth session still returns its capability description");
    }
    {
        TransportConnection conn;
        char error[256];
        int ok;
        memset(&conn, 0xA5, sizeof(conn));
        error[0] = 0;
        ok = transport_connect_session(99, "127.0.0.1", 8125, &conn, error, sizeof(error));
        check(!ok && conn.sock == INVALID_SOCKET && error[0] != 0,
              "unknown transport mode rejected without connecting");
    }
    {
        TransportChoice bound, ignored;
        TransportConnection conn;
        char error[256];
        int ok;
        check(transport_select_direct_join("192.168.49.164", &bound)
              && bound.mode == TRANSPORT_MODE_DIRECT_JOIN
              && bound.caps.media == TRANSPORT_MEDIA_UDP
              && bound.caps.echo_bypass == 1
              && strcmp(bound.caps.media_bind, "192.168.49.164") == 0
              && strcmp(bound.caps.echo_bind, "192.168.49.164") == 0,
              "direct-join choice binds media and receipt sockets to the P2P IPv4");
        memset(&ignored, 0xA5, sizeof(ignored));
        check(!transport_select_direct_join("", &ignored)
              && !transport_select_direct_join("not-an-ip", &ignored)
              && !transport_select_direct_join("192.168.49.1:8125", &ignored),
              "direct-join choice rejects empty/invalid local P2P address (never falls back to all addresses)");
        error[0] = 0;
        memset(&conn, 0xA5, sizeof(conn));
        ok = transport_connect_session(TRANSPORT_MODE_DIRECT_JOIN, "127.0.0.1", 8125,
                                       &conn, error, sizeof(error));
        check(!ok && conn.sock == INVALID_SOCKET && error[0] != 0,
              "direct-join transport refuses to connect without an explicit local P2P bind");
    }
}

/* ------------------------------------------------------- 启动单构造与校验 */
static int make_valid_launch(EngLaunch *launch)
{
    char err[128];
    return eng_launch_init(launch, TRANSPORT_MODE_WIFI, "192.168.1.20", 8125, 0,
                           48000, 60, 0, DEV_FEED_IOCTL, err, sizeof(err));
}

static void expect_rejected(EngLaunch launch, const char *what)
{
    char error[256];
    char label[192];
    error[0] = 0;
    snprintf(label, sizeof(label), "rejects %s", what);
    check(!eng_launch_check(&launch, error, sizeof(error)) && error[0] != 0, label);
}

static void test_launch_sheet(void)
{
    EngLaunch base, l;
    char error[256];
    int mode;
    static const int rates[] = { 8000, 16000, 48000 };
    static const int buffers[] = { 26, 60, 120 };
    static const int gains[] = { -600, 0, 60, 140 };
    static const DevFeedMode feeds[] = { DEV_FEED_IOCTL, DEV_FEED_WRITE };
    size_t i;

    /* 共用构造逻辑：连接方式 → 能力 + 所有启动条件都进同一张启动单。 */
    for (mode = 0; mode < TRANSPORT_MODE_COUNT; mode++) {
        TransportChoice expected;
        char label[160];
        error[0] = 0;
        memset(&l, 0xA5, sizeof(l));
        if (mode == TRANSPORT_MODE_DIRECT_JOIN) {
            TransportChoice bound;
            snprintf(label, sizeof(label),
                     "generic launch init refuses direct-join mode %d without local P2P address", mode);
            check(!eng_launch_init(&l, mode, "192.168.1.20", 8125, 5004, 16000, 26, 55,
                                   DEV_FEED_WRITE, error, sizeof(error))
                  && error[0] != 0,
                  label);
            error[0] = 0;
            memset(&l, 0xA5, sizeof(l));
            transport_select_direct_join("127.0.0.2", &bound);
            snprintf(label, sizeof(label),
                     "direct-join launch init mode %d carries bound caps and fields", mode);
            check(eng_launch_init_direct_join(&l, "127.0.0.2", "192.168.49.1", 8125, 5004,
                                              16000, 26, 55, DEV_FEED_WRITE,
                                              error, sizeof(error))
                  && l.connection.mode == mode
                  && memcmp(&l.connection.caps, &bound.caps, sizeof(bound.caps)) == 0
                  && strcmp(l.host, "192.168.49.1") == 0
                  && l.port == 8125 && l.media_port == 5004
                  && l.rate == 16000 && l.buffer_ms == 26
                  && l.gain_db10 == 55 && l.feed == DEV_FEED_WRITE,
                  label);
            snprintf(label, sizeof(label), "launch check mode %d accepts the bound direct-join sheet", mode);
            check(eng_launch_check(&l, error, sizeof(error)), label);
            continue;
        }
        transport_select(mode, &expected);
        snprintf(label, sizeof(label), "launch init mode %d carries connection, caps and fields", mode);
        check(eng_launch_init(&l, mode, "192.168.1.20", 8125, 5004, 16000, 26, 55,
                              DEV_FEED_WRITE, error, sizeof(error))
              && l.connection.mode == mode
              && memcmp(&l.connection.caps, &expected.caps, sizeof(expected.caps)) == 0
              && strcmp(l.host, "192.168.1.20") == 0
              && l.port == 8125 && l.media_port == 5004
              && l.rate == 16000 && l.buffer_ms == 26
              && l.gain_db10 == 55 && l.feed == DEV_FEED_WRITE,
              label);
        snprintf(label, sizeof(label), "launch check mode %d accepts the built sheet", mode);
        check(eng_launch_check(&l, error, sizeof(error)), label);
    }

    check(make_valid_launch(&base), "build base valid launch sheet");
    check(eng_launch_check(&base, error, sizeof(error)), "accepts base valid launch sheet");

    /* 正式无线直连加入的本地绑定是启动单的一部分，任何缺失/错配都必须拒绝。 */
    {
        EngLaunch dj, bad;
        error[0] = 0;
        check(eng_launch_init_direct_join(&dj, "127.0.0.2", "127.0.0.1", 8125, 0,
                                          48000, 60, 0, DEV_FEED_IOCTL, error, sizeof(error))
              && eng_launch_check(&dj, error, sizeof(error)),
              "accepts a valid bound direct-join launch sheet");
        bad = dj; bad.connection.caps.media_bind[0] = 0;
        expect_rejected(bad, "direct-join sheet without media bind address");
        bad = dj; bad.connection.caps.echo_bind[0] = 0;
        expect_rejected(bad, "direct-join sheet without receipt bind address");
        bad = dj; strcpy(bad.connection.caps.echo_bind, "127.0.0.3");
        expect_rejected(bad, "direct-join sheet with a mismatched receipt bind address");
        error[0] = 0;
        check(!eng_launch_init_direct_join(&bad, "", "127.0.0.1", 8125, 0, 48000, 60, 0,
                                           DEV_FEED_IOCTL, error, sizeof(error)) && error[0] != 0,
              "direct-join launch init rejects an empty local P2P address");
        error[0] = 0;
        check(!eng_launch_init_direct_join(&bad, "not-an-ip", "127.0.0.1", 8125, 0, 48000, 60, 0,
                                           DEV_FEED_IOCTL, error, sizeof(error)) && error[0] != 0,
              "direct-join launch init rejects an invalid local P2P address");
    }

    /* 合法的取值端点。 */
    for (i = 0; i < sizeof(rates) / sizeof(rates[0]); i++) {
        l = base; l.rate = rates[i];
        check(eng_launch_check(&l, error, sizeof(error)), "accepts supported sample rate");
    }
    for (i = 0; i < sizeof(buffers) / sizeof(buffers[0]); i++) {
        l = base; l.buffer_ms = buffers[i];
        check(eng_launch_check(&l, error, sizeof(error)), "accepts supported buffer size");
    }
    for (i = 0; i < sizeof(gains) / sizeof(gains[0]); i++) {
        l = base; l.gain_db10 = gains[i];
        check(eng_launch_check(&l, error, sizeof(error)), "accepts gain endpoint");
    }
    for (i = 0; i < sizeof(feeds) / sizeof(feeds[0]); i++) {
        l = base; l.feed = feeds[i];
        check(eng_launch_check(&l, error, sizeof(error)), "accepts both feed modes");
    }
    l = base; l.media_port = 0;
    check(eng_launch_check(&l, error, sizeof(error)), "accepts random media port (0)");
    l = base; l.media_port = 65535;
    check(eng_launch_check(&l, error, sizeof(error)), "accepts fixed media port 65535");
    l = base; strcpy(l.host, "auto");
    check(eng_launch_check(&l, error, sizeof(error)), "accepts auto host for direct/usb");

    /* 每一项非法条件都必须在启动期一次校验中明确暴露。 */
    l = base; l.connection.mode = 5;
    expect_rejected(l, "unknown connection mode");
    l = base; l.connection.caps.echo_bypass = !l.connection.caps.echo_bypass;
    expect_rejected(l, "capabilities that do not match the connection mode");
    l = base; l.host[0] = 0;
    expect_rejected(l, "empty host");
    l = base; strcpy(l.host, "192.168.1.20:8125");
    expect_rejected(l, "host that embeds a port");
    l = base; memset(l.host, 'A', sizeof(l.host));
    expect_rejected(l, "unterminated host");
    l = base; l.port = 0;
    expect_rejected(l, "control port 0");
    l = base; l.port = 65536;
    expect_rejected(l, "control port 65536");
    l = base; l.media_port = -1;
    expect_rejected(l, "negative media port");
    l = base; l.media_port = 65536;
    expect_rejected(l, "media port 65536");
    l = base; l.rate = 44100;
    expect_rejected(l, "unsupported sample rate");
    l = base; l.buffer_ms = 30;
    expect_rejected(l, "unsupported buffer size");
    l = base; l.gain_db10 = -601;
    expect_rejected(l, "gain below -60 dB");
    l = base; l.gain_db10 = 141;
    expect_rejected(l, "gain above +14 dB");
    l = base; l.feed = (DevFeedMode)7;
    expect_rejected(l, "unknown feed mode");
    error[0] = 0;
    check(!eng_launch_check(NULL, error, sizeof(error)) && error[0] != 0,
          "rejects null launch sheet");
    {
        EngLaunch ignored;
        char big[300];
        memset(big, 'h', sizeof(big) - 1);
        big[sizeof(big) - 1] = 0;
        error[0] = 0;
        check(!eng_launch_init(&ignored, TRANSPORT_MODE_WIFI, big, 8125, 0,
                               48000, 60, 0, DEV_FEED_IOCTL, error, sizeof(error))
              && error[0] != 0, "launch init rejects an overlong host");
        error[0] = 0;
        check(!eng_launch_init(&ignored, 9, "127.0.0.1", 8125, 0, 48000, 60, 0,
                               DEV_FEED_IOCTL, error, sizeof(error))
              && error[0] != 0, "launch init rejects an unknown connection mode");
    }

    /* 启动入口本身只做这一次校验；非法启动单不得启动会话或改写上次终态。 */
    {
        EngineStats before, after;
        l = base; l.port = 0;
        eng_snapshot(&before);
        error[0] = 0;
        check(!eng_start(&l, error, sizeof(error)) && error[0] != 0,
              "eng_start refuses an invalid launch sheet with a reason");
        eng_snapshot(&after);
        check(memcmp(&before, &after, sizeof(before)) == 0,
              "rejected launch sheet leaves the last session state untouched");
    }
}

/* ------------------------------------- 引擎会话：线程收尾与失败后再次启动 */
static int wait_for_engine_state(EngState want, DWORD timeout_ms)
{
    DWORD started = GetTickCount();
    for (;;) {
        EngineStats st;
        eng_snapshot(&st);
        if (st.state == want) return 1;
        if ((DWORD)(GetTickCount() - started) >= timeout_ms) return 0;
        Sleep(10);
    }
}

static int closed_loopback_tcp_port(void)
{
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    SOCKADDR_IN addr;
    int len = sizeof(addr), port = 0;
    if (s == INVALID_SOCKET) return 0;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(s, (SOCKADDR *)&addr, sizeof(addr)) == 0
        && getsockname(s, (SOCKADDR *)&addr, &len) == 0)
        port = ntohs(addr.sin_port);
    closesocket(s);
    return port;
}

static int free_udp_port(void)
{
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    SOCKADDR_IN addr;
    int len = sizeof(addr), port = 0;
    if (s == INVALID_SOCKET) return 0;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(s, (SOCKADDR *)&addr, sizeof(addr)) == 0
        && getsockname(s, (SOCKADDR *)&addr, &len) == 0)
        port = ntohs(addr.sin_port);
    closesocket(s);
    return port;
}

/* 证明 worker 退出后媒体 socket 已释放：尝试以独占方式重新绑定同一个端口。 */
static int can_bind_udp_port(int port)
{
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    SOCKADDR_IN addr;
    BOOL exclusive = TRUE;
    int ok = 0;
    if (s == INVALID_SOCKET) return 0;
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (char *)&exclusive, sizeof(exclusive));
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((u_short)port);
    if (bind(s, (SOCKADDR *)&addr, sizeof(addr)) == 0) ok = 1;
    closesocket(s);
    return ok;
}

static SOCKET listen_loopback(int *port_out)
{
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    SOCKADDR_IN addr;
    int len = sizeof(addr);
    if (s == INVALID_SOCKET) return INVALID_SOCKET;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(s, (SOCKADDR *)&addr, sizeof(addr)) || listen(s, 1)
        || getsockname(s, (SOCKADDR *)&addr, &len)) {
        closesocket(s);
        return INVALID_SOCKET;
    }
    *port_out = ntohs(addr.sin_port);
    return s;
}

static void test_engine_thread_lifecycle(void)
{
    WSADATA wsa;
    SOCKET listener;
    EngLaunch bad, live;
    EngineStats st;
    char error[256];
    int port, media_port, listen_port = 0;
    int i, wsa_ready;

    printf("\n== architecture: engine thread lifecycle (loopback only) ==\n");
    wsa_ready = WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
    check(wsa_ready, "WSAStartup for the loopback engine lifecycle test");
    if (!wsa_ready) return;

    port = closed_loopback_tcp_port();
    media_port = free_udp_port();
    check(port > 0 && media_port > 0, "find a closed loopback port and a free UDP port");
    if (port <= 0 || media_port <= 0) {
        WSACleanup();
        return;
    }
    error[0] = 0;
    check(eng_launch_init(&bad, TRANSPORT_MODE_WIFI, "127.0.0.1", port, media_port,
                          48000, 60, 0, DEV_FEED_IOCTL, error, sizeof(error)),
          "build a launch that will fail at TCP connect");

    /* 连续失败：每一轮都必须等到 worker 自己收尾，下一轮 eng_start 才能接上。
     * 固定同一个 UDP 媒体端口，顺便验证失败路径没把 socket 留在进程里。 */
    for (i = 0; i < 3; i++) {
        char label[192];
        int reached, started;
        error[0] = 0;
        started = eng_start(&bad, error, sizeof(error));
        snprintf(label, sizeof(label),
                 "start a loopback session that fails at connect (round %d)", i + 1);
        check(started, label);
        if (!started) break;
        snprintf(label, sizeof(label),
                 "connection-refused session reaches ST_ERROR (round %d)", i + 1);
        reached = wait_for_engine_state(ST_ERROR, 4000);
        check(reached, label);
        if (!reached) {
            eng_stop();
            break;
        }
        eng_snapshot(&st);
        snprintf(label, sizeof(label),
                 "failed session preserves its reason after worker cleanup (round %d)", i + 1);
        check(st.state == ST_ERROR && st.last_error[0] != 0
              && strstr(st.last_error, "连接失败") != NULL, label);
        snprintf(label, sizeof(label),
                 "failed session releases its UDP media port (round %d)", i + 1);
        check(can_bind_udp_port(media_port), label);
        Sleep(25);
        {
            EngineStats again;
            eng_snapshot(&again);
            snprintf(label, sizeof(label),
                     "failed session's terminal state stays readable (round %d)", i + 1);
            check(again.state == ST_ERROR && strcmp(again.last_error, st.last_error) == 0,
                  label);
        }
    }

    /* 活着的 worker：让它在本机 TCP 握手上等 6 秒，先验证重复启动被拒，
     * 再显式停止。eng_stop 不应等握手超时，返回后状态已是空闲，可立即再启动。 */
    listener = listen_loopback(&listen_port);
    check(listener != INVALID_SOCKET, "open a loopback listener for the handshake wait");
    if (listener != INVALID_SOCKET) {
        DWORD stop_at, elapsed;
        error[0] = 0;
        check(eng_launch_init(&live, TRANSPORT_MODE_WIFI, "127.0.0.1", listen_port, 0,
                              48000, 60, 0, DEV_FEED_IOCTL, error, sizeof(error)),
              "build a launch that reaches the TCP handshake");
        error[0] = 0;
        check(eng_start(&live, error, sizeof(error)),
              "start a loopback session that waits in handshake");
        check(wait_for_engine_state(ST_HANDSHAKE, 4000), "worker reaches the handshake state");
        error[0] = 0;
        check(!eng_start(&live, error, sizeof(error)) && strstr(error, "会话正在运行") != NULL,
              "a second eng_start is rejected while the worker is alive");
        stop_at = GetTickCount();
        eng_stop();
        elapsed = GetTickCount() - stop_at;
        printf("INFO eng_stop while waiting in handshake returned after %lu ms\n",
               (unsigned long)elapsed);
        check(elapsed < 5000, "eng_stop ends a handshake wait without the 6 second timeout");
        eng_snapshot(&st);
        check(st.state == ST_IDLE, "explicit stop leaves ST_IDLE after worker cleanup");
        closesocket(listener);
        listener = INVALID_SOCKET;
        error[0] = 0;
        check(eng_start(&bad, error, sizeof(error)),
              "eng_start succeeds again after an explicit stop");
        check(wait_for_engine_state(ST_ERROR, 4000),
              "the post-stop session reaches its terminal error");
    }
    if (listener != INVALID_SOCKET) closesocket(listener);
    WSACleanup();
}

/* ------------------------------- 04 通道口径：来自手机 / 信号电平 / 本地静音 */
static void fill_pcm(int16_t *pcm, int n, int16_t value)
{
    int i;
    for (i = 0; i < n; i++) pcm[i] = value;
}

static void test_frame_meter_contract(void)
{
    int16_t pcm[480];
    EngFrameMeter m;

    printf("\n== architecture: 04 channel frame meter contract ==\n");

    /* 原样输入：来自手机与主表在 0 dB 本地增益下一致。 */
    fill_pcm(pcm, 480, 16384);              /* 0.5 满量程 */
    memset(&m, 0, sizeof(m));
    eng_frame_process(pcm, 480, 5, 0, 0, &m);
    check(fabs((double)m.phone_rms - 0.5) < 0.005,
          "01 frame: 来自手机 is measured before local gain");
    check(fabs((double)m.signal_rms - 0.5) < 0.005,
          "02 frame: signal level equals 来自手机 at 0 dB gain");
    check(pcm[0] == 16384 && pcm[479] == 16384,
          "03 frame: 0 dB gain leaves output samples untouched");

    /* 本地增益只抬高主表，不改变来自手机。+6.0 dB ≈ ×1.995。 */
    fill_pcm(pcm, 480, 16384);
    memset(&m, 0, sizeof(m));
    eng_frame_process(pcm, 480, 5, 60, 0, &m);
    check(fabs((double)m.phone_rms - 0.5) < 0.005,
          "04 frame: +6 dB local gain does not raise 来自手机");
    check(fabs((double)m.signal_rms - 0.5 * pow(10.0, 6.0 / 20.0)) < 0.01,
          "05 frame: +6 dB local gain raises signal level by 6 dB");
    check(pcm[0] > 32000 && pcm[0] < 33000,
          "06 frame: +6 dB gain is applied to output samples");

    /* 本地静音只截断输出：两个读数都保持不变，输出样本清零。 */
    fill_pcm(pcm, 480, 16384);
    memset(&m, 0, sizeof(m));
    eng_frame_process(pcm, 480, 5, 60, 1, &m);
    check(fabs((double)m.phone_rms - 0.5) < 0.005,
          "07 mute: 来自手机 reading survives local mute");
    check(fabs((double)m.signal_rms - 0.5 * pow(10.0, 6.0 / 20.0)) < 0.01,
          "08 mute: signal level remains the pre-mute reading");
    {
        int i, all_zero = 1;
        for (i = 0; i < 480; i++) if (pcm[i] != 0) { all_zero = 0; break; }
        check(all_zero, "09 mute: output samples are all zero");
    }
    check(fabs((double)m.signal_rms - (double)m.phone_rms * pow(10.0, 6.0 / 20.0)) < 0.01,
          "10 mute: signal and phone readings keep their gain relationship");

    /* 协议推流音量 0 档 = 手机不送出声音：两个读数都归零（与本地静音不同）。 */
    fill_pcm(pcm, 480, 16384);
    memset(&m, 0, sizeof(m));
    eng_frame_process(pcm, 480, 0, 60, 0, &m);
    check(m.phone_rms < 0.0001f && m.signal_rms < 0.0001f,
          "11 phone vol 0: phone sends nothing, so both readings are zero");
    check(pcm[0] == 0 && pcm[479] == 0, "12 phone vol 0: output is silent");

    /* 协议推流音量 4 档 = 算术右移一位（−6 dB）。 */
    fill_pcm(pcm, 480, 16384);
    memset(&m, 0, sizeof(m));
    eng_frame_process(pcm, 480, 4, 0, 0, &m);
    check(fabs((double)m.phone_rms - 0.25) < 0.005 && pcm[0] == 8192,
          "13 phone vol 4: −6 dB is reflected in 来自手机 and output");

    /* 可选输出指针为 NULL 时也不能读空指针。 */
    fill_pcm(pcm, 480, 16384);
    eng_frame_process(pcm, 480, 5, 0, 0, NULL);
    check(pcm[0] == 16384, "14 frame process accepts a NULL meter output");
}

static int udp_bind_specific(const char *ip, int port)
{
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    SOCKADDR_IN addr;
    BOOL exclusive = TRUE;
    int ok = 0;
    if (s == INVALID_SOCKET) return -1;
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (char *)&exclusive, sizeof(exclusive));
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((u_short)port);
    if (InetPtonA(AF_INET, ip, &addr.sin_addr) != 1) { closesocket(s); return -2; }
    if (bind(s, (SOCKADDR *)&addr, sizeof(addr)) == 0) ok = 1;
    closesocket(s);
    return ok;
}

static int free_adjacent_udp_pair(int *out_port)
{
    int attempt;
    for (attempt = 0; attempt < 64; attempt++) {
        SOCKET a = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP), b;
        SOCKADDR_IN addr;
        int len = sizeof(addr), p;
        BOOL exclusive = TRUE;
        if (a == INVALID_SOCKET) return 0;
        setsockopt(a, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (char *)&exclusive, sizeof(exclusive));
        memset(&addr, 0, sizeof(addr));
        addr.sin_family = AF_INET;
        InetPtonA(AF_INET, "127.0.0.2", &addr.sin_addr);
        if (bind(a, (SOCKADDR *)&addr, sizeof(addr)) != 0
            || getsockname(a, (SOCKADDR *)&addr, &len) != 0) {
            closesocket(a);
            continue;
        }
        p = ntohs(addr.sin_port);
        if (p <= 0 || p >= 65535) { closesocket(a); continue; }
        b = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (b == INVALID_SOCKET) { closesocket(a); continue; }
        setsockopt(b, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (char *)&exclusive, sizeof(exclusive));
        addr.sin_port = htons((u_short)(p + 1));
        if (bind(b, (SOCKADDR *)&addr, sizeof(addr)) == 0) {
            closesocket(b);
            closesocket(a);
            *out_port = p;
            return 1;
        }
        closesocket(b);
        closesocket(a);
    }
    return 0;
}

static SOCKET accept_with_timeout(SOCKET listener, DWORD timeout_ms,
                                  char *peer_ip, int peer_cap)
{
    fd_set rf;
    struct timeval tv;
    SOCKADDR_IN peer;
    int len = sizeof(peer);
    SOCKET s;
    FD_ZERO(&rf);
    FD_SET(listener, &rf);
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    if (select(0, &rf, NULL, NULL, &tv) <= 0) return INVALID_SOCKET;
    s = accept(listener, (SOCKADDR *)&peer, &len);
    if (s != INVALID_SOCKET && peer_ip && peer_cap > 0) {
        if (!InetNtopA(AF_INET, &peer.sin_addr, peer_ip, peer_cap)) peer_ip[0] = 0;
    }
    return s;
}

static void test_direct_join_local_binding(void)
{
    WSADATA wsa;
    int wsa_ready, listener_port = 0;
    SOCKET listener;

    printf("\n== architecture: direct-join local binding (loopback only) ==\n");
    wsa_ready = WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
    check(wsa_ready, "WSAStartup for direct-join local-binding tests");
    if (!wsa_ready) return;

    /* 1. Control connection: TCP source must be the selected local P2P IPv4. */
    listener = listen_loopback(&listener_port);
    check(listener != INVALID_SOCKET, "open loopback listener for direct-join TCP source bind");
    if (listener != INVALID_SOCKET) {
        TransportChoice choice;
        TransportConnection conn;
        char error[256] = {0}, peer[16] = {0};
        SOCKET accepted = INVALID_SOCKET;
        check(transport_select_direct_join("127.0.0.2", &choice),
              "build direct-join choice for loopback alias 127.0.0.2");
        error[0] = 0;
        check(transport_connect_choice(&choice, "127.0.0.1", listener_port, &conn,
                                       error, sizeof(error)),
              "direct-join control connection succeeds from an explicit local address");
        accepted = accept_with_timeout(listener, 3000, peer, sizeof(peer));
        check(accepted != INVALID_SOCKET && strcmp(peer, "127.0.0.2") == 0,
              "direct-join control TCP connection is bound to the P2P local address (accepted peer is 127.0.0.2)");
        if (accepted != INVALID_SOCKET) closesocket(accepted);
        if (conn.sock != INVALID_SOCKET) closesocket(conn.sock);
        closesocket(listener);
    }
    listener = listen_loopback(&listener_port);
    check(listener != INVALID_SOCKET, "open loopback listener for failed local-bind probe");
    if (listener != INVALID_SOCKET) {
        TransportChoice choice;
        TransportConnection conn;
        char error[256] = {0};
        fd_set rf;
        struct timeval tv = {0, 0};
        memset(&conn, 0, sizeof(conn));
        transport_select_direct_join("192.0.2.123", &choice);
        check(!transport_connect_choice(&choice, "127.0.0.1", listener_port, &conn,
                                        error, sizeof(error))
              && conn.sock == INVALID_SOCKET && strstr(error, "无法绑定") != NULL,
              "direct-join control connection fails explicitly when its local P2P address cannot be bound");
        FD_ZERO(&rf); FD_SET(listener, &rf);
        check(select(0, &rf, NULL, NULL, &tv) <= 0,
              "failed control local bind never falls back to connecting from another address");
        closesocket(listener);
    }

    /* 2. Engine session: TCP source + media UDP + receipt UDP use the P2P IPv4. */
    {
        int media_port = 0;
        EngLaunch launch;
        EngineStats st;
        char error[256] = {0}, peer[16] = {0};
        SOCKET accepted = INVALID_SOCKET;
        listener = listen_loopback(&listener_port);
        check(listener != INVALID_SOCKET && free_adjacent_udp_pair(&media_port) && media_port > 0,
              "prepare loopback listener and free adjacent media/receipt ports");
        if (listener != INVALID_SOCKET && media_port > 0) {
            error[0] = 0;
            check(eng_launch_init_direct_join(&launch, "127.0.0.2", "127.0.0.1", listener_port,
                                              media_port, 48000, 60, 0, DEV_FEED_IOCTL,
                                              error, sizeof(error)),
                  "build direct-join launch for loopback alias 127.0.0.2");
            error[0] = 0;
            check(eng_start(&launch, error, sizeof(error)),
                  "start direct-join engine session");
            accepted = accept_with_timeout(listener, 3000, peer, sizeof(peer));
            check(accepted != INVALID_SOCKET && strcmp(peer, "127.0.0.2") == 0,
                  "engine control connection uses the bound P2P local IPv4");
            check(wait_for_engine_state(ST_HANDSHAKE, 3000),
                  "direct-join engine reaches the handshake state");
            check(udp_bind_specific("127.0.0.2", media_port) == 0,
                  "media UDP port is occupied on the P2P address while the session runs");
            check(udp_bind_specific("127.0.0.1", media_port) == 1,
                  "media UDP socket is bound to the P2P address, not all local addresses");
            check(udp_bind_specific("127.0.0.2", media_port + 1) == 0,
                  "receipt UDP port is occupied on the P2P address while the session runs");
            check(udp_bind_specific("127.0.0.1", media_port + 1) == 1,
                  "receipt UDP socket is bound to the P2P address, not all local addresses");
            eng_stop();
            eng_snapshot(&st);
            check(st.state == ST_IDLE, "explicit stop after direct-join session leaves ST_IDLE");
            check(udp_bind_specific("127.0.0.2", media_port) == 1
                  && udp_bind_specific("127.0.0.2", media_port + 1) == 1,
                  "direct-join stop releases both bound UDP sockets");
            if (accepted != INVALID_SOCKET) closesocket(accepted);
            closesocket(listener);
        }
    }

    /* 3. Media bind failure: explicit error, no silent all-address fallback. */
    {
        int media_port = free_udp_port();
        EngLaunch bad;
        EngineStats st;
        char error[256] = {0};
        check(media_port > 0, "find a free UDP port for the local-bind failure probe");
        if (media_port > 0) {
            error[0] = 0;
            check(eng_launch_init_direct_join(&bad, "192.0.2.123", "127.0.0.1",
                                              closed_loopback_tcp_port(), media_port,
                                              48000, 60, 0, DEV_FEED_IOCTL,
                                              error, sizeof(error)),
                  "build direct-join launch with an unassigned local P2P address");
            error[0] = 0;
            check(eng_start(&bad, error, sizeof(error)),
                  "start launch so the worker validates the explicit media bind");
            check(wait_for_engine_state(ST_ERROR, 3000),
                  "unbindable local P2P address reaches ST_ERROR");
            eng_snapshot(&st);
            check(st.state == ST_ERROR
                  && strstr(st.last_error, "无法绑定本地地址 192.0.2.123") != NULL
                  && strstr(st.last_error, "不会回退") != NULL,
                  "media bind failure names the P2P address and refuses fallback to all local addresses");
            check(udp_bind_specific("127.0.0.1", media_port) == 1 && can_bind_udp_port(media_port),
                  "failed media bind did not leave a wildcard socket and releases its port");
        }
    }

    /* 4. Receipt bind failure: explicit failure for a bound session (no degrade). */
    {
        int media_port = 0;
        SOCKET squatter = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        SOCKADDR_IN addr;
        BOOL exclusive = TRUE;
        EngLaunch bad;
        EngineStats st;
        char error[256] = {0};
        check(free_adjacent_udp_pair(&media_port) && media_port > 0,
              "find adjacent media/receipt ports for the receipt-bind failure probe");
        if (media_port > 0 && squatter != INVALID_SOCKET) {
            setsockopt(squatter, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
                       (char *)&exclusive, sizeof(exclusive));
            memset(&addr, 0, sizeof(addr));
            addr.sin_family = AF_INET;
            addr.sin_port = htons((u_short)(media_port + 1));
            InetPtonA(AF_INET, "127.0.0.2", &addr.sin_addr);
            check(bind(squatter, (SOCKADDR *)&addr, sizeof(addr)) == 0,
                  "occupy the receipt port on the P2P address");
            error[0] = 0;
            check(eng_launch_init_direct_join(&bad, "127.0.0.2", "127.0.0.1",
                                              closed_loopback_tcp_port(), media_port,
                                              48000, 60, 0, DEV_FEED_IOCTL,
                                              error, sizeof(error)),
                  "build direct-join launch with an occupied receipt port");
            error[0] = 0;
            check(eng_start(&bad, error, sizeof(error)),
                  "start launch so the worker validates the explicit receipt bind");
            check(wait_for_engine_state(ST_ERROR, 3000),
                  "receipt bind failure reaches ST_ERROR");
            eng_snapshot(&st);
            check(st.state == ST_ERROR && strstr(st.last_error, "回执") != NULL
                  && strstr(st.last_error, "127.0.0.2") != NULL
                  && strstr(st.last_error, "不会回退") != NULL,
                  "receipt bind failure is explicit, names the P2P address, and does not silently degrade");
            closesocket(squatter);
            check(udp_bind_specific("127.0.0.2", media_port) == 1
                  && udp_bind_specific("127.0.0.2", media_port + 1) == 1,
                  "receipt bind failure releases the media socket and the receipt port");
        } else if (squatter != INVALID_SOCKET) {
            closesocket(squatter);
        }
    }
    WSACleanup();
}

/* ---- injected WLAN/system seam for the whole join-session lifecycle ---- */
static struct {
    int open_calls, close_calls, set_calls, connect_calls, disconnect_calls, delete_calls;
    DWORD set_rc, connect_rc, delete_rc;
    wchar_t last_created[128], deleted_name[128];
    int query_calls, query_should_fail, slow_query;
    char ipv4[16], gateway[16];
    unsigned prefix;
    int set_metric_calls, fw_apply_calls;
} g_js;

static DWORD WINAPI js_open(DWORD version, PVOID reserved, PDWORD negotiated, PHANDLE handle)
{
    (void)version; (void)reserved;
    g_js.open_calls++;
    if (negotiated) *negotiated = 2;
    if (handle) *handle = (HANDLE)(ULONG_PTR)0x4A534E;
    return ERROR_SUCCESS;
}
static DWORD WINAPI js_close(HANDLE h, PVOID reserved)
{
    (void)h; (void)reserved;
    g_js.close_calls++;
    return ERROR_SUCCESS;
}
static DWORD WINAPI js_set_profile(HANDLE h, const GUID *guid, DWORD flags, LPCWSTR xml,
                                   LPCWSTR security, WINBOOL overwrite, PVOID reserved,
                                   DWORD *reason)
{
    (void)h; (void)guid; (void)flags; (void)xml; (void)security; (void)overwrite;
    (void)reserved;
    g_js.set_calls++;
    if (reason) *reason = 0;
    return g_js.set_rc;
}
static DWORD WINAPI js_connect(HANDLE h, const GUID *guid,
                               PWLAN_CONNECTION_PARAMETERS params, PVOID reserved)
{
    (void)h; (void)guid; (void)reserved;
    g_js.connect_calls++;
    if (params && params->strProfile) {
        wcsncpy(g_js.last_created, params->strProfile, 127);
        g_js.last_created[127] = 0;
    }
    return g_js.connect_rc;
}
static DWORD WINAPI js_query(HANDLE h, const GUID *guid, WLAN_INTF_OPCODE op, PVOID reserved,
                             PDWORD size, PVOID *data, WLAN_OPCODE_VALUE_TYPE *vt)
{
    (void)h; (void)guid; (void)op; (void)reserved; (void)size; (void)data; (void)vt;
    return ERROR_ACCESS_DENIED;
}
static DWORD WINAPI js_disconnect(HANDLE h, const GUID *guid, PVOID reserved)
{
    (void)h; (void)guid; (void)reserved;
    g_js.disconnect_calls++;
    return ERROR_SUCCESS;
}
static DWORD WINAPI js_delete_profile(HANDLE h, const GUID *guid, LPCWSTR name, PVOID reserved)
{
    (void)h; (void)guid; (void)reserved;
    g_js.delete_calls++;
    if (name) { wcsncpy(g_js.deleted_name, name, 127); g_js.deleted_name[127] = 0; }
    return g_js.delete_rc;
}
static VOID WINAPI js_free(PVOID p) { (void)p; }

static int js_enum_ifaces(MicJoinIface *out, int cap)
{
    if (!out || cap < 2) return -1;
    memset(out, 0, (size_t)cap * sizeof(*out));
    strcpy(out[0].name, "WLAN 2");
    strcpy(out[0].guid, "{251fbe41-09f7-487e-b1df-48723c9fa875}");
    out[0].index = 4;
    out[0].wireless = 1;
    strcpy(out[1].name, "Ethernet");
    out[1].wireless = 0;
    return 2;
}
static int js_query_ipv4(unsigned index, char *ipv4, int ipv4cap, unsigned *prefix,
                         char *gateway, int gatewaycap)
{
    (void)index;
    g_js.query_calls++;
    if (g_js.query_should_fail) return 0;
    if (ipv4 && ipv4cap > 0) snprintf(ipv4, (size_t)ipv4cap, "%s", g_js.ipv4);
    if (prefix) *prefix = g_js.prefix;
    if (gateway && gatewaycap > 0) snprintf(gateway, (size_t)gatewaycap, "%s", g_js.gateway);
    return 1;
}
static int js_default_routes(unsigned index, unsigned *other, unsigned *selfm, int *self_has)
{
    (void)index;
    if (other) *other = 35;
    if (selfm) *selfm = 55;
    if (self_has) *self_has = 1;
    return 0;
}
static int js_get_metric(unsigned index, unsigned *metric)
{
    (void)index;
    if (metric) *metric = 45;
    return 0;
}
static int js_set_metric(unsigned index, unsigned metric)
{
    (void)index; (void)metric;
    g_js.set_metric_calls++;
    return 0;
}
static void js_sleep_ms(unsigned ms)
{
    if (g_js.slow_query) Sleep(ms ? ms : 5);
}
static int js_fw_exists(const char *rule_name, int *exists, char *error, int cap)
{
    (void)rule_name; (void)error; (void)cap;
    if (exists) *exists = 0;
    return 0;
}
static int js_fw_apply(const char *rule_name, const char *subnet, unsigned port, int add,
                       char *error, int cap)
{
    (void)rule_name; (void)subnet; (void)port; (void)add; (void)error; (void)cap;
    g_js.fw_apply_calls++;
    return 0;
}

static MicJoinWlanApi g_js_wlan;
static MicJoinSystemApi g_js_sys;

static void js_install(void)
{
    memset(&g_js, 0, sizeof(g_js));
    g_js.set_rc = ERROR_SUCCESS;
    g_js.connect_rc = ERROR_SUCCESS;
    g_js.delete_rc = ERROR_SUCCESS;
    strcpy(g_js.ipv4, "127.0.0.2");
    strcpy(g_js.gateway, "127.0.0.1");
    g_js.prefix = 8;
    memset(&g_js_wlan, 0, sizeof(g_js_wlan));
    g_js_wlan.open = js_open;
    g_js_wlan.close = js_close;
    g_js_wlan.set_profile = js_set_profile;
    g_js_wlan.connect = js_connect;
    g_js_wlan.query_interface = js_query;
    g_js_wlan.disconnect = js_disconnect;
    g_js_wlan.delete_profile = js_delete_profile;
    g_js_wlan.free_memory = js_free;
    memset(&g_js_sys, 0, sizeof(g_js_sys));
    g_js_sys.query_ipv4 = js_query_ipv4;
    g_js_sys.default_routes = js_default_routes;
    g_js_sys.get_metric = js_get_metric;
    g_js_sys.set_metric = js_set_metric;
    g_js_sys.sleep_ms = js_sleep_ms;
    g_js_sys.firewall_apply = js_fw_apply;
    g_js_sys.firewall_exists = js_fw_exists;
    g_js_sys.enum_ifaces = js_enum_ifaces;
    mic_join_set_wlan_api(&g_js_wlan);
    mic_join_set_system_api(&g_js_sys);
}

static void js_uninstall(void)
{
    mic_join_set_wlan_api(NULL);
    mic_join_set_system_api(NULL);
}

static int wait_join_phase(int want, DWORD timeout_ms)
{
    DWORD started = GetTickCount();
    for (;;) {
        MicJoinSessionStatus s;
        mic_join_session_status(&s);
        if (s.phase == want) return 1;
        if ((DWORD)(GetTickCount() - started) >= timeout_ms) return 0;
        Sleep(10);
    }
}

static void make_join_session_config(MicJoinSessionConfig *cfg, int port)
{
    mic_join_session_config_init(cfg);
    strcpy(cfg->interface_name, "WLAN 2");
    strcpy(cfg->ssid, "DIRECT-4X-bbbb");
    strcpy(cfg->passphrase, "cVN2YHmq");
    cfg->port = port;
}

static void test_join_session_lifecycle(void)
{
    WSADATA wsa;
    int wsa_ready, listener_port = 0;
    SOCKET listener;
    MicJoinSessionConfig cfg;
    MicJoinSessionConfig defaults;

    printf("\n== architecture: join session lifecycle (injected WLAN/system, loopback engine) ==\n");
    wsa_ready = WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
    check(wsa_ready, "WSAStartup for join-session lifecycle tests");
    if (!wsa_ready) return;
    mic_join_session_config_init(&defaults);
    check(defaults.port == 8125 && defaults.media_port == 0 && defaults.rate == 48000
          && defaults.buffer_ms == 120 && defaults.gain_db10 == 0
          && defaults.feed == DEV_FEED_IOCTL && defaults.non_broadcast == 1
          && defaults.host[0] == 0,
          "join-session config defaults are 8125/random/48k/120ms/0dB/ioctl/non-broadcast/no host");

    listener = listen_loopback(&listener_port);
    check(listener != INVALID_SOCKET, "open loopback listener for join-session lifecycle");
    if (listener != INVALID_SOCKET) {
        MicJoinSessionStatus st;
        EngineStats est;
        char error[256] = {0}, peer[16] = {0};
        wchar_t first_name[128] = {0}, second_name[128] = {0};
        SOCKET accepted;
        int media_port = 0;

        js_install();
        make_join_session_config(&cfg, listener_port);
        error[0] = 0;
        check(mic_join_session_start(&cfg, error, sizeof(error)),
              "start asynchronous join session");
        accepted = accept_with_timeout(listener, 3000, peer, sizeof(peer));
        check(accepted != INVALID_SOCKET && strcmp(peer, "127.0.0.2") == 0,
              "join session engine connects from the bound P2P local IPv4");
        check(wait_join_phase(MIC_JOIN_SESSION_ACTIVE, 3000),
              "join session reaches ACTIVE after the engine connects");
        mic_join_session_status(&st);
        check(st.phase == MIC_JOIN_SESSION_ACTIVE && st.engine_started == 1
              && st.canceled == 0 && st.error[0] == 0
              && strcmp(st.local_ipv4, "127.0.0.2") == 0
              && strcmp(st.host, "127.0.0.1") == 0,
              "join status carries P2P IPv4, derived phone host and engine state");
        check(g_js.set_calls == 1 && g_js.connect_calls == 1 && g_js.delete_calls == 0
              && g_js.disconnect_calls == 0 && g_js.open_calls == 1 && g_js.close_calls == 1,
              "profile and WLAN handle stay alive while the join session is ACTIVE");
        if (g_js.last_created[0]) wcsncpy(first_name, g_js.last_created, 127);
        check(first_name[0] && wcscmp(first_name, L"DIRECT-4X-bbbb") != 0,
              "join session uses an owned profile name, not the SSID");
        error[0] = 0;
        check(!mic_join_session_start(&cfg, error, sizeof(error)) && error[0] != 0,
              "a second join start is refused while the session is ACTIVE");
        eng_snapshot(&est);
        media_port = est.media_port;
        mic_join_session_stop();
        mic_join_session_status(&st);
        check(st.phase == MIC_JOIN_SESSION_IDLE && st.engine_started == 0
              && st.canceled == 0 && st.error[0] == 0,
              "stop returns the join session to a clean IDLE state");
        check(g_js.delete_calls == 1 && g_js.disconnect_calls == 1
              && wcscmp(g_js.deleted_name, first_name) == 0
              && wcscmp(g_js.deleted_name, L"DIRECT-4X-bbbb") != 0,
              "stop disconnects only the selected NIC and deletes only the owned profile");
        check(g_js.fw_apply_calls == 0 && g_js.set_metric_calls == 0,
              "normal join/stop path changes no unrelated firewall rule or metric");
        if (media_port > 0 && media_port < 65535) {
            check(udp_bind_specific("127.0.0.2", media_port) == 1
                  && udp_bind_specific("127.0.0.2", media_port + 1) == 1,
                  "join-session stop releases engine media and receipt sockets");
        }
        if (accepted != INVALID_SOCKET) closesocket(accepted);

        /* Repeat join: fresh owned profile, same bound behavior. */
        error[0] = 0;
        check(mic_join_session_start(&cfg, error, sizeof(error)),
              "join session can start again after stop");
        accepted = accept_with_timeout(listener, 3000, peer, sizeof(peer));
        check(accepted != INVALID_SOCKET && strcmp(peer, "127.0.0.2") == 0,
              "repeated join session still binds the engine to the P2P local IPv4");
        check(wait_join_phase(MIC_JOIN_SESSION_ACTIVE, 3000),
              "repeated join session reaches ACTIVE");
        if (g_js.last_created[0]) wcsncpy(second_name, g_js.last_created, 127);
        check(second_name[0] && wcscmp(second_name, first_name) != 0 && g_js.set_calls == 2,
              "repeated join creates a fresh owned profile name");
        mic_join_session_stop();
        mic_join_session_status(&st);
        check(st.phase == MIC_JOIN_SESSION_IDLE && g_js.delete_calls == 2
              && wcscmp(g_js.deleted_name, second_name) == 0,
              "repeated join stop deletes only its own new profile");
        if (accepted != INVALID_SOCKET) closesocket(accepted);
        closesocket(listener);
        js_uninstall();
    }
    WSACleanup();
}

static void test_join_session_failure_and_cancel(void)
{
    WSADATA wsa;
    int wsa_ready, listener_port = 0, deletes_before;
    SOCKET listener, accepted;
    MicJoinSessionConfig cfg;
    MicJoinSessionStatus st;
    char error[256] = {0}, peer[16] = {0};
    wchar_t first_name[128] = {0}, retry_name[128] = {0};
    DWORD started;

    printf("\n== architecture: join session failure, cancel and retry ==\n");
    wsa_ready = WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
    check(wsa_ready, "WSAStartup for join-session failure/cancel tests");
    if (!wsa_ready) return;
    listener = listen_loopback(&listener_port);
    check(listener != INVALID_SOCKET, "open loopback listener for failure/cancel tests");
    if (listener == INVALID_SOCKET) { WSACleanup(); return; }
    make_join_session_config(&cfg, listener_port);
    js_install();

    /* Association failure: worker rolls back automatically, no engine started. */
    g_js.connect_rc = ERROR_ACCESS_DENIED;
    error[0] = 0;
    check(mic_join_session_start(&cfg, error, sizeof(error)),
          "start join session that fails at WPA2 association");
    check(wait_join_phase(MIC_JOIN_SESSION_ERROR, 3000),
          "failed join session reaches ERROR without caller stop");
    mic_join_session_status(&st);
    check(st.phase == MIC_JOIN_SESSION_ERROR && st.engine_started == 0 && st.error[0] != 0,
          "failed join session reports its error and has no engine");
    check(g_js.delete_calls == 1 && g_js.disconnect_calls == 1
          && wcscmp(g_js.deleted_name, g_js.last_created) == 0
          && wcscmp(g_js.deleted_name, L"DIRECT-4X-bbbb") != 0,
          "failed join rolls back and deletes only the owned profile");
    wcsncpy(first_name, g_js.last_created, 127);
    mic_join_session_stop();
    mic_join_session_status(&st);
    check(st.phase == MIC_JOIN_SESSION_IDLE && st.error[0] == 0,
          "stop after failure reaps the worker and clears to IDLE");

    /* Retry after failure succeeds with a fresh profile. */
    g_js.connect_rc = ERROR_SUCCESS;
    error[0] = 0;
    check(mic_join_session_start(&cfg, error, sizeof(error)),
          "join session can retry after a failed join");
    accepted = accept_with_timeout(listener, 3000, peer, sizeof(peer));
    check(accepted != INVALID_SOCKET && strcmp(peer, "127.0.0.2") == 0,
          "retry after failure binds the engine to the P2P local IPv4");
    check(wait_join_phase(MIC_JOIN_SESSION_ACTIVE, 3000),
          "retry after failure reaches ACTIVE");
    wcsncpy(retry_name, g_js.last_created, 127);
    check(retry_name[0] && wcscmp(retry_name, first_name) != 0 && g_js.set_calls == 2,
          "retry after failure creates a fresh owned profile name");
    mic_join_session_stop();
    check(g_js.delete_calls == 2 && wcscmp(g_js.deleted_name, retry_name) == 0,
          "stopping the retry deletes only the retry's profile");
    if (accepted != INVALID_SOCKET) closesocket(accepted);

    /* Cancel while the join is waiting for IPv4. */
    deletes_before = g_js.delete_calls;
    g_js.query_should_fail = 1;
    g_js.slow_query = 1;
    g_js.query_calls = 0;
    error[0] = 0;
    check(mic_join_session_start(&cfg, error, sizeof(error)),
          "start join session that will wait for IPv4");
    started = GetTickCount();
    while (g_js.query_calls == 0 && GetTickCount() - started < 2000) Sleep(10);
    check(g_js.query_calls > 0, "join worker enters the IPv4 wait");
    mic_join_session_cancel();
    check(wait_join_phase(MIC_JOIN_SESSION_IDLE, 3000),
          "cancelled join session returns to IDLE");
    mic_join_session_status(&st);
    check(st.phase == MIC_JOIN_SESSION_IDLE && st.canceled == 1 && st.engine_started == 0,
          "cancelled join reports canceled with no engine started");
    check(g_js.delete_calls == deletes_before + 1
          && wcscmp(g_js.deleted_name, g_js.last_created) == 0,
          "cancellation during IPv4 wait rolls back and deletes only the owned profile");
    mic_join_session_stop();
    mic_join_session_status(&st);
    check(st.phase == MIC_JOIN_SESSION_IDLE && st.canceled == 0 && st.error[0] == 0,
          "stop reaps the cancelled join worker cleanly");

    /* Retry after cancellation must succeed. */
    g_js.query_should_fail = 0;
    g_js.slow_query = 0;
    g_js.connect_rc = ERROR_SUCCESS;
    error[0] = 0;
    check(mic_join_session_start(&cfg, error, sizeof(error)),
          "join session can start again after cancellation");
    accepted = accept_with_timeout(listener, 3000, peer, sizeof(peer));
    check(accepted != INVALID_SOCKET && wait_join_phase(MIC_JOIN_SESSION_ACTIVE, 3000),
          "retry after cancellation reaches ACTIVE");
    mic_join_session_stop();
    check(g_js.delete_calls == deletes_before + 2,
          "stopping retry after cancellation deletes only that attempt's profile");
    if (accepted != INVALID_SOCKET) closesocket(accepted);

    /* Cancel while the rollback itself fails: the terminal state must stay ERROR
     * with the targeted rollback failure, never collapse to a plain cancellation. */
    g_js.delete_rc = ERROR_ACCESS_DENIED;
    g_js.query_should_fail = 1;
    g_js.slow_query = 1;
    g_js.query_calls = 0;
    error[0] = 0;
    check(mic_join_session_start(&cfg, error, sizeof(error)),
          "start join session whose cancellation will fail to roll back");
    started = GetTickCount();
    while (g_js.query_calls == 0 && GetTickCount() - started < 2000) Sleep(10);
    check(g_js.query_calls > 0, "rollback-failure join enters the IPv4 wait");
    mic_join_session_cancel();
    check(wait_join_phase(MIC_JOIN_SESSION_ERROR, 3000),
          "cancelled join with rollback failure reaches ERROR, not IDLE");
    mic_join_session_status(&st);
    check(st.phase == MIC_JOIN_SESSION_ERROR && st.canceled == 1
          && strstr(st.error, "定向回滚部分失败") != NULL,
          "cancel + rollback failure preserves the targeted rollback error");
    mic_join_session_stop();
    mic_join_session_status(&st);
    check(st.phase == MIC_JOIN_SESSION_IDLE && st.error[0] == 0,
          "stop after a rollback-failed cancellation reaps the worker cleanly");
    g_js.delete_rc = ERROR_SUCCESS;
    g_js.query_should_fail = 0;
    g_js.slow_query = 0;
    closesocket(listener);
    js_uninstall();
    WSACleanup();
}

static void test_join_session_engine_failure_rollback(void)
{
    WSADATA wsa;
    int wsa_ready, listener_port = 0;
    SOCKET listener, accepted;
    MicJoinSessionConfig cfg;
    MicJoinSessionStatus st;
    char error[256] = {0}, peer[16] = {0};
    wchar_t first_name[128] = {0};

    printf("\n== architecture: join session engine-failure rollback ==\n");
    wsa_ready = WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
    check(wsa_ready, "WSAStartup for engine-failure rollback test");
    if (!wsa_ready) return;
    listener = listen_loopback(&listener_port);
    check(listener != INVALID_SOCKET, "open loopback listener for engine-failure test");
    if (listener == INVALID_SOCKET) { WSACleanup(); return; }
    make_join_session_config(&cfg, listener_port);
    js_install();
    error[0] = 0;
    check(mic_join_session_start(&cfg, error, sizeof(error)),
          "start join session for engine-failure rollback");
    accepted = accept_with_timeout(listener, 3000, peer, sizeof(peer));
    check(accepted != INVALID_SOCKET && strcmp(peer, "127.0.0.2") == 0,
          "engine connects from bound P2P address before peer closes");
    wcsncpy(first_name, g_js.last_created, 127);
    if (accepted != INVALID_SOCKET) closesocket(accepted); /* peer closes mid-session */
    check(wait_join_phase(MIC_JOIN_SESSION_ERROR, 3000),
          "engine failure drives the join session to ERROR");
    mic_join_session_status(&st);
    check(st.phase == MIC_JOIN_SESSION_ERROR && st.engine_started == 0 && st.error[0] != 0,
          "engine failure is reported and the engine has been stopped");
    check(g_js.delete_calls == 1 && g_js.disconnect_calls == 1
          && wcscmp(g_js.deleted_name, first_name) == 0,
          "engine failure rolls back only this attempt's owned profile");
    mic_join_session_stop();
    mic_join_session_status(&st);
    check(st.phase == MIC_JOIN_SESSION_IDLE && st.error[0] == 0,
          "stop clears the failed session to IDLE");

    /* Retry after engine failure. */
    error[0] = 0;
    check(mic_join_session_start(&cfg, error, sizeof(error)),
          "join session retries after engine failure");
    accepted = accept_with_timeout(listener, 3000, peer, sizeof(peer));
    check(accepted != INVALID_SOCKET && wait_join_phase(MIC_JOIN_SESSION_ACTIVE, 3000),
          "retry after engine failure reaches ACTIVE");
    mic_join_session_stop();
    check(g_js.delete_calls == 2 && wcscmp(g_js.deleted_name, g_js.last_created) == 0,
          "retry after engine failure cleans up its own profile");
    if (accepted != INVALID_SOCKET) closesocket(accepted);
    closesocket(listener);
    js_uninstall();
    WSACleanup();
}

/* ------------------------------------------------ USB ADB 探测输出解析 */
static void test_usb_probe_parse(void)
{
    TransportUsbProbe p;
    char big[8192];
    int i;

    printf("\n== architecture: USB ADB device probe parser ==\n");

    transport_parse_adb_devices("List of devices attached\r\nTESTUSB\tdevice\r\n", &p);
    check(p.adb_available == 1 && p.count == 1 && p.saw_unauthorized == 0
          && strcmp(p.serials[0], "TESTUSB") == 0,
          "01 adb probe: single authorized device parsed");

    transport_parse_adb_devices("List of devices attached\nPHONE1\tunauthorized\n", &p);
    check(p.adb_available == 1 && p.count == 0 && p.saw_unauthorized == 1,
          "02 adb probe: unauthorized device is reported separately from no device");

    transport_parse_adb_devices(
        "List of devices attached\r\nSER-A\tdevice\r\nSER-B\tunauthorized\r\nOFFLINE1\toffline\r\n", &p);
    check(p.adb_available == 1 && p.count == 1 && strcmp(p.serials[0], "SER-A") == 0
          && p.saw_unauthorized == 1,
          "03 adb probe: authorized device listed, unauthorized flagged, offline ignored");

    transport_parse_adb_devices(
        "* daemon not running; starting now at tcp:5037\n* daemon started successfully\n"
        "List of devices attached\nABC.123_xy-z\tdevice\n", &p);
    check(p.adb_available == 1 && p.count == 1 && strcmp(p.serials[0], "ABC.123_xy-z") == 0,
          "04 adb probe: daemon banner lines ignored and valid serial characters accepted");

    transport_parse_adb_devices("List of devices attached\r\nbad$serial\tdevice\r\nno-tab-line\r\n", &p);
    check(p.adb_available == 1 && p.count == 0 && p.saw_unauthorized == 0,
          "05 adb probe: malformed lines and illegal serial characters ignored");

    transport_parse_adb_devices("", &p);
    check(p.adb_available == 1 && p.count == 0 && p.saw_unauthorized == 0,
          "06 adb probe: empty output means ADB worked but no device is attached");

    big[0] = 0;
    for (i = 0; i < 20; i++) {
        char line[64];
        snprintf(line, sizeof(line), "SER%02d\tdevice\n", i);
        strcat(big, line);
    }
    transport_parse_adb_devices(big, &p);
    check(p.count == TRANSPORT_USB_MAX_DEVICES && strcmp(p.serials[0], "SER00") == 0
          && strcmp(p.serials[TRANSPORT_USB_MAX_DEVICES - 1], "SER15") == 0,
          "07 adb probe: device list is bounded by its fixed capacity");
}

int main(void)
{
    printf("== architecture: transport capability handoff ==\n");
    test_transport_mapping();
    test_usb_probe_parse();
    printf("\n== architecture: engine launch sheet ==\n");
    test_launch_sheet();
    test_engine_thread_lifecycle();
    test_frame_meter_contract();
    test_direct_join_local_binding();
    test_join_session_lifecycle();
    test_join_session_failure_and_cancel();
    test_join_session_engine_failure_rollback();
    mic_join_session_stop();
    printf("\n%d checks, %d failure(s)\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
