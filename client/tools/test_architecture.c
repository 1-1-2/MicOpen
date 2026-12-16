/* test_architecture.c — 硬件无关的架构测试。
 *
 * 覆盖：
 *   1. 连接层 模式 → 会话能力 的对应关系（含预留的本地绑定地址默认值）；
 *   2. 音频引擎启动单的校验（不启动任何真实会话/设备/网络）。
 *
 * 只链接 transport.c 与 engine.c（引擎的硬件/监听/解码依赖用本文件的桩替代），
 * 不触碰真实无线网卡、手机、驱动或网络配置。
 */
#include "../src/app.h"
#include "../src/transport.h"
#include "../src/monitor.h"
#include "../src/devio.h"
#include "../src/opusdec.h"
#include <stdio.h>
#include <string.h>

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
/* 这两个测试都不启动真实引擎会话，桩只负责让 engine.c 可以链接。 */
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

int main(void)
{
    printf("== architecture: transport capability handoff ==\n");
    test_transport_mapping();
    printf("\n== architecture: engine launch sheet ==\n");
    test_launch_sheet();
    printf("\n%d checks, %d failure(s)\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
