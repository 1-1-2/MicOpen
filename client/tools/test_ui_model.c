/* test_ui_model.c — 04 Windows 主框架的显示派生与 Wi-Fi 校验测试。
 *
 * 只测试纯投影接缝（ui_model.c），不创建窗口、不访问设备/网络/驱动。
 * 期望文案来自 04 规格、交互基线与 windows 原型，而不是从实现反推。
 */
#include "../src/ui_model.h"
#include "../src/prefs.h"
#include "../src/auto_reconnect.h"
#include "../src/startup.h"
#include "../src/ui_diag.h"
#include <stdio.h>
#include <string.h>
#include <wchar.h>

static int g_checks;
static int g_failures;

static void check(int ok, const char *what)
{
    g_checks++;
    if (!ok) g_failures++;
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
}

static int has(const wchar_t *s, const wchar_t *sub)
{
    return s && sub && wcsstr(s, sub) != NULL;
}

static UiStateInput base_input(void)
{
    UiStateInput in;
    memset(&in, 0, sizeof(in));
    in.transport = TRANSPORT_MODE_WIFI;
    in.engine_state = ST_IDLE;
    in.driver_state = DRV_READY;
    in.device_ready = 1;
    return in;
}

/* 媒体帧与写入时间戳都在新鲜窗口内；真实运行时由引擎在每帧到达/写入时更新。 */
static void mark_fresh_media(UiStateInput *in, unsigned long long frames)
{
    in->frames = frames;
    in->now_ms = 50000;
    in->last_frame_ms = 49800;
    in->injected = 9600;
    in->device_ready = 1;
    in->last_inject_ms = 49750;
}

static UiWifiForm valid_form(void)
{
    UiWifiForm f;
    memset(&f, 0, sizeof(f));
    wcscpy(f.host, L"192.168.1.24");
    wcscpy(f.port, L"8125");
    f.media[0] = 0;
    f.rate = 48000;
    f.buffer_ms = 60;
    return f;
}

static MonitorStatus base_monitor(void)
{
    MonitorStatus m;
    memset(&m, 0, sizeof(m));
    m.volume = 70;
    m.delay_ms = 100;
    m.ring_available = 1;
    m.aec_available = 1;
    return m;
}

static void validate(UiWifiForm f, UiWifiValidation *v)
{
    ui_wifi_validate(&f, v);
}

static UiDirectForm valid_direct_form(void)
{
    UiDirectForm f;
    memset(&f, 0, sizeof(f));
    wcscpy(f.ssid, L"DIRECT-4X-bbbb");
    wcscpy(f.passphrase, L"cVN2YHmq");
    return f;
}

/* 5 adapters modeled from the 04 prototype / ticket 03:
 * 0 = selectable wireless, band unknown
 * 1 = selectable wireless, known 2.4 GHz only
 * 2 = wireless carrying internet (default route)
 * 3 = wireless carrying a non-best default route
 * 4 = wired Ethernet */
static int fill_direct_adapters(UiDirectAdapter *a)
{
    memset(a, 0, sizeof(*a) * 5);
    wcscpy(a[0].name, L"Intel Wi-Fi 6 AX201");
    a[0].wireless = 1; a[0].band = UI_DIRECT_BAND_UNKNOWN;
    wcscpy(a[1].name, L"TP-Link Archer T3U");
    a[1].wireless = 1; a[1].band = UI_DIRECT_BAND_24_ONLY;
    wcscpy(a[2].name, L"WLAN 2");
    a[2].wireless = 1; a[2].carries_default_route = 1; a[2].internet = 1;
    wcscpy(a[3].name, L"WLAN 3");
    a[3].wireless = 1; a[3].carries_default_route = 1;
    wcscpy(a[4].name, L"Realtek PCIe GbE");
    a[4].wireless = 0;
    return 5;
}

static void validate_direct(UiDirectForm f, const UiDirectAdapter *a, int count,
                            int selected, UiDirectValidation *v)
{
    ui_direct_validate(&f, a, count, selected, v);
}

/* ---------------------------------------------------------------- 主状态 / 接力 */
static void test_main_states(void)
{
    UiStateInput in = base_input();
    UiRelayView r;

    ui_relay_view(&in, &r);
    check(ui_main_state(&in) == UI_MAIN_IDLE, "idle: state is UI_MAIN_IDLE");
    check(wcscmp(r.tag, L"等手机先开始") == 0, "idle: tag is 等手机先开始");
    check(wcscmp(r.title, L"手机先开始，电脑再连接。") == 0,
          "idle: title is 手机先开始，电脑再连接。");
    check(wcscmp(r.turn, L"手机") == 0 && !r.neutral, "idle: next turn is the phone");
    check(has(r.next, L"开始采集") && has(r.next, L"Wi-Fi"), "idle: next says start capture and choose Wi-Fi");

    /* 驱动未就绪：不能与空闲共用一句「手机先开始」。 */
    in = base_input();
    in.driver_state = DRV_NOT_INSTALLED;
    ui_relay_view(&in, &r);
    check(ui_main_state(&in) == UI_MAIN_DRIVER_NOT_READY,
          "driver missing: main state is UI_MAIN_DRIVER_NOT_READY");
    check(wcscmp(r.tag, L"输出未就绪") == 0, "driver missing: tag is 输出未就绪");
    check(has(r.title, L"驱动") && has(r.next, L"输出与监听") && r.neutral,
          "driver missing: title/next point at driver in output column");
    check(!has(r.title, L"已连接") && !has(r.tag, L"已连接"),
          "driver missing: does not claim connected");

    in = base_input();
    in.driver_state = DRV_UNKNOWN;
    ui_relay_view(&in, &r);
    check(ui_main_state(&in) == UI_MAIN_DRIVER_NOT_READY && has(r.tag, L"未就绪"),
          "driver unknown: treated as not ready instead of ready");

    in = base_input();
    in.driver_state = DRV_NEED_REBOOT;
    ui_relay_view(&in, &r);
    check(ui_main_state(&in) == UI_MAIN_DRIVER_NOT_READY,
          "driver reboot: still not ready");
    check(has(r.tag, L"重启") && has(r.title, L"重启") && has(r.next, L"重新检查"),
          "driver reboot: relay says restart and re-check");
    check(!has(r.next, L"安装 WO Mic"), "driver reboot: does not ask to install again");

    /* 连接中（TCP 建连与 101 握手都算）。 */
    in = base_input();
    in.running = 1;
    in.engine_state = ST_CONNECTING;
    ui_relay_view(&in, &r);
    check(ui_main_state(&in) == UI_MAIN_CONNECTING, "connecting: state is CONNECTING");
    check(wcscmp(r.tag, L"正在连接") == 0 && has(r.title, L"找手机"),
          "connecting: tag/title say connecting and looking for phone");
    check(wcscmp(r.turn, L"电脑") == 0 && has(r.next, L"等待电脑连接"),
          "connecting: turn is PC and next references phone waiting screen");

    in.engine_state = ST_HANDSHAKE;
    ui_relay_view(&in, &r);
    check(ui_main_state(&in) == UI_MAIN_CONNECTING,
          "handshake: still shown as connecting, not connected");

    /* 已连上尚无媒体 ≠ 正在接收。 */
    in = base_input();
    in.running = 1;
    in.engine_state = ST_STREAMING;
    in.frames = 0;
    ui_relay_view(&in, &r);
    check(ui_main_state(&in) == UI_MAIN_CONNECTED_NO_MEDIA,
          "connected before media: state is CONNECTED_NO_MEDIA");
    check(wcscmp(r.tag, L"已连接 · 尚无媒体") == 0,
          "connected before media: tag is 已连接 · 尚无媒体");
    check(wcscmp(r.title, L"电脑连上手机了，还没收到声音。") == 0,
          "connected before media: title says no sound received yet");
    check(wcscmp(r.turn, L"手机") == 0 && has(r.next, L"来自手机"),
          "connected before media: next points at phone / 来自手机");

    mark_fresh_media(&in, 12);
    ui_relay_view(&in, &r);
    check(ui_main_state(&in) == UI_MAIN_RECEIVING, "frames arrived: state is RECEIVING");
    check(wcscmp(r.tag, L"正在接收") == 0, "receiving: tag is 正在接收");
    check(wcscmp(r.title, L"声音正在写入虚拟麦克风。") == 0,
          "receiving: title says writing to virtual mic");
    check(wcscmp(r.turn, L"电脑") == 0 && has(r.next, L"WO Mic"),
          "receiving: next points at choosing WO Mic in the meeting app");

    /* 本地静音：单独一种主状态，但仍明确手机在发送、主表照读。 */
    in.mute = 1;
    ui_relay_view(&in, &r);
    check(ui_main_state(&in) == UI_MAIN_LOCAL_MUTED, "muted while receiving: LOCAL_MUTED");
    check(wcscmp(r.tag, L"正在接收 · 输出已静音") == 0,
          "muted: tag is 正在接收 · 输出已静音");
    check(has(r.title, L"输出被静音") && has(r.title, L"手机还在发送"),
          "muted: title keeps phone sending and PC output muted");
    check(wcscmp(r.turn, L"电脑") == 0 && has(r.next, L"本地静音"),
          "muted: next says cancel 本地静音 on PC");

    /* 错误与恢复。 */
    in = base_input();
    in.engine_state = ST_ERROR;
    in.has_error = 1;
    ui_relay_view(&in, &r);
    check(ui_main_state(&in) == UI_MAIN_ERROR, "error: state is ERROR");
    check(wcscmp(r.tag, L"需要处理") == 0 && wcscmp(r.turn, L"你") == 0,
          "error: tag/turn say the user needs to act");
    check(has(r.title, L"没有") && has(r.next, L"重新连接"),
          "error: title states failure and next offers retry");
    in.has_error = 0;
    check(ui_main_state(&in) == UI_MAIN_IDLE, "dismissed error returns to idle");
}

/* 有历史帧后断流：界面必须在阈值内降级，不能等 TCP 超时；媒体恢复后回到正在接收/写入。 */
static void test_media_freshness(void)
{
    UiStateInput in = base_input();
    UiRelayView r;
    UiOutputView o;
    UiChannelView c;

    in.running = 1;
    in.engine_state = ST_STREAMING;
    mark_fresh_media(&in, 120);
    ui_relay_view(&in, &r);
    ui_output_view(&in, &o);
    ui_channel_view(&in, -12.0f, -6.0f, -5.0f, &c);
    check(ui_main_state(&in) == UI_MAIN_RECEIVING && wcscmp(r.tag, L"正在接收") == 0
          && wcscmp(r.title, L"声音正在写入虚拟麦克风。") == 0,
          "fresh media: receiving relay says writing");
    check(o.state == UI_OUT_WRITING && wcscmp(o.label, L"正在写入") == 0,
          "fresh media: output says writing");
    check(c.live && c.signal_known, "fresh media: main meter is live");

    /* 历史帧仍在，但最新帧已经超过阈值：必须降级，不能继续声称正在接收/写入。 */
    in.now_ms = in.last_frame_ms + UI_MEDIA_STALE_MS + 1;
    ui_relay_view(&in, &r);
    ui_output_view(&in, &o);
    ui_channel_view(&in, -12.0f, -6.0f, -5.0f, &c);
    check(ui_main_state(&in) == UI_MAIN_CONNECTED_NO_MEDIA,
          "stale media after history: state is CONNECTED_NO_MEDIA, not RECEIVING");
    check(wcscmp(r.tag, L"已连接 · 没有声音") == 0
          && has(r.title, L"没有收到声音") && !has(r.title, L"正在写入")
          && wcscmp(r.turn, L"手机") == 0,
          "stale media relay: connected but no sound, no writing claim");
    check(o.state == UI_OUT_WAITING_MEDIA && wcscmp(o.label, L"没有收到声音") == 0
          && has(o.note, L"没有收到") && !has(o.note, L"正在写入"),
          "stale media output: no sound instead of writing");
    check(!c.live && !c.signal_known && has(c.signal_flag, L"无信号"),
          "stale media: main meter falls back to no signal");

    /* 边界：刚好等于阈值仍算新鲜。 */
    in.now_ms = in.last_frame_ms + UI_MEDIA_STALE_MS;
    in.last_inject_ms = in.now_ms - 50;
    ui_relay_view(&in, &r);
    ui_output_view(&in, &o);
    check(ui_main_state(&in) == UI_MAIN_RECEIVING
          && wcscmp(r.title, L"声音正在写入虚拟麦克风。") == 0
          && o.state == UI_OUT_WRITING,
          "media freshness boundary: exactly at threshold is still receiving");

    /* 恢复媒体：回到正在接收/正在写入。 */
    in.now_ms = in.last_frame_ms + UI_MEDIA_STALE_MS + 1;
    in.last_frame_ms = in.now_ms - 100;
    in.last_inject_ms = in.now_ms - 50;
    ui_relay_view(&in, &r);
    ui_output_view(&in, &o);
    check(ui_main_state(&in) == UI_MAIN_RECEIVING
          && wcscmp(r.title, L"声音正在写入虚拟麦克风。") == 0
          && o.state == UI_OUT_WRITING,
          "media recovery: receiving and writing resume");

    /* 本地静音 + 断流：不能再说“手机还在发送”。 */
    in.mute = 1;
    in.now_ms = in.last_frame_ms + UI_MEDIA_STALE_MS + 1;
    ui_relay_view(&in, &r);
    ui_output_view(&in, &o);
    check(ui_main_state(&in) == UI_MAIN_LOCAL_MUTED
          && wcscmp(r.tag, L"已连接 · 输出已静音") == 0
          && has(r.title, L"没有收到") && !has(r.title, L"手机还在发送"),
          "stale media + mute: output muted and no claim the phone is sending");
    check(o.state == UI_OUT_MUTED && !has(o.note, L"手机仍在发送")
          && has(o.note, L"没有收到"),
          "stale media + mute output: does not claim phone still sending");
    in.mute = 0;

    /* 无线直连同样按当前媒体降级与恢复。 */
    in.transport = TRANSPORT_MODE_DIRECT;
    in.direct_phase = MIC_JOIN_SESSION_ACTIVE;
    in.now_ms = in.last_frame_ms + UI_MEDIA_STALE_MS + 1;
    ui_relay_view(&in, &r);
    ui_output_view(&in, &o);
    check(ui_main_state(&in) == UI_MAIN_CONNECTED_NO_MEDIA
          && wcscmp(r.tag, L"已加入 · 没有声音") == 0
          && has(r.title, L"没有收到声音") && wcscmp(r.turn, L"手机") == 0
          && o.state == UI_OUT_WAITING_MEDIA && wcscmp(o.label, L"没有收到声音") == 0,
          "direct stale media: joined but no current sound, no writing claim");
    in.now_ms = in.last_frame_ms + 100;
    in.last_frame_ms = in.now_ms - 100;
    in.last_inject_ms = in.now_ms - 50;
    ui_relay_view(&in, &r);
    ui_output_view(&in, &o);
    check(ui_main_state(&in) == UI_MAIN_RECEIVING
          && wcscmp(r.title, L"正在接收声音。") == 0 && o.state == UI_OUT_WRITING,
          "direct media recovery: back to receiving/writing");

    /* 媒体还在来，但驱动已经不再写入：输出不能凭历史 injected 继续说正在写入。 */
    in.transport = TRANSPORT_MODE_WIFI;
    in.now_ms = 50000;
    in.last_frame_ms = 49800;
    in.injected = 9600;
    in.device_ready = 1;
    in.last_inject_ms = 50000 - UI_MEDIA_STALE_MS - 1;
    ui_relay_view(&in, &r);
    ui_output_view(&in, &o);
    check(ui_main_state(&in) == UI_MAIN_RECEIVING
          && has(r.title, L"还没有写入") && !has(r.title, L"声音正在写入虚拟麦克风"),
          "media live but writes stale: relay does not claim writing");
    check(o.state == UI_OUT_NONE && wcscmp(o.label, L"没有输出") == 0
          && has(o.note, L"最近没有写入") && has(o.note, L"驱动"),
          "media live but writes stale: output says no recent writing, not writing");
}

/* 会话进行中驱动变为未就绪：接力句和输出不能继续声称正在写入虚拟麦克风，
 * 但真实到达的主表读数仍应保留（手机确实在发送，只是电脑输出不成立）。 */
static void test_driver_loss_mid_session(void)
{
    static const int not_ready[] = {
        DRV_NOT_INSTALLED, DRV_NEED_REBOOT, DRV_INSTALLING,
        DRV_WAIT_UAC, DRV_WRITING, DRV_ERROR, DRV_UNKNOWN
    };
    int i;
    for (i = 0; i < (int)(sizeof(not_ready) / sizeof(not_ready[0])); i++) {
        UiStateInput in = base_input();
        UiRelayView r;
        in.running = 1;
        in.engine_state = ST_STREAMING;
        mark_fresh_media(&in, 12);
        in.driver_state = not_ready[i];
        ui_relay_view(&in, &r);
        check(ui_main_state(&in) == UI_MAIN_DRIVER_NOT_READY,
              "driver lost while receiving: main state is DRIVER_NOT_READY");
        check(wcscmp(r.title, L"声音正在写入虚拟麦克风。") != 0 && !has(r.title, L"声音正在写入"),
              "driver lost while receiving: relay does not claim writing to the virtual mic");
        check(r.state == UI_MAIN_DRIVER_NOT_READY,
              "driver lost while receiving: relay reports the driver-not-ready state");
    }

    {
        UiStateInput in = base_input();
        UiChannelView c;
        UiOutputView o;
        UiPrimaryView p;
        in.running = 1;
        in.engine_state = ST_STREAMING;
        mark_fresh_media(&in, 12);
        in.driver_state = DRV_ERROR;
        ui_output_view(&in, &o);
        check(o.state == UI_OUT_NONE && wcscmp(o.label, L"没有输出") == 0
              && has(o.note, L"驱动"),
              "driver lost while receiving: output is 没有输出 and points at the driver");
        ui_channel_view(&in, -12.0f, -6.0f, -5.0f, &c);
        check(c.live && c.signal_known && wcscmp(c.signal_text, L"-6.0") == 0,
              "driver lost while receiving: real phone signal still read on the main meter");
        ui_primary_view(&in, NULL, NULL, &p);
        check(p.action == UI_ACT_DISCONNECT && p.enabled,
              "driver lost while receiving: the user can still disconnect");
    }
}

/* ---------------------------------------------------------------- 主操作与门控 */
static void test_primary(void)
{
    UiStateInput in = base_input();
    UiWifiForm f = valid_form();
    UiWifiValidation v;
    UiPrimaryView p;
    validate(f, &v);

    ui_primary_view(&in, &v, NULL, &p);
    check(p.action == UI_ACT_CONNECT && wcscmp(p.label, L"连接手机") == 0,
          "idle valid: primary is 连接手机");
    check(p.enabled && !p.blocked && p.guard[0] == 0 && p.focus_field == UI_FIELD_NONE,
          "idle valid + driver ready: enabled, no guard");

    in.driver_state = DRV_NOT_INSTALLED;
    ui_primary_view(&in, &v, NULL, &p);
    check(!p.enabled && p.blocked && has(p.guard, L"安装") && has(p.guard, L"驱动"),
          "driver missing: connect blocked with reason beside button");
    check(p.action == UI_ACT_CONNECT && wcscmp(p.label, L"连接手机") == 0,
          "driver missing: idle action remains 连接手机 (disabled)");

    in.driver_state = DRV_NEED_REBOOT;
    ui_primary_view(&in, &v, NULL, &p);
    check(!p.enabled && p.blocked && has(p.guard, L"重启") && !has(p.guard, L"安装"),
          "driver reboot: guard asks restart/re-check, not install");

    in = base_input();
    in.running = 1;
    in.engine_state = ST_CONNECTING;
    ui_primary_view(&in, &v, NULL, &p);
    check(p.action == UI_ACT_CANCEL && wcscmp(p.label, L"取消连接") == 0 && p.enabled,
          "connecting: primary is 取消连接 and clickable");
    check(has(p.helper, L"正在连接"), "connecting: helper explains locked inputs");

    in.engine_state = ST_STREAMING;
    in.frames = 4;
    ui_primary_view(&in, &v, NULL, &p);
    check(p.action == UI_ACT_DISCONNECT && wcscmp(p.label, L"断开连接") == 0 && p.enabled,
          "receiving: primary is 断开连接");
    check(has(p.helper, L"断开"), "receiving: helper explains inputs lock until disconnect");

    in.mute = 1;
    ui_primary_view(&in, &v, NULL, &p);
    check(p.action == UI_ACT_DISCONNECT && wcscmp(p.label, L"断开连接") == 0,
          "muted: primary is still 断开连接");

    in = base_input();
    in.engine_state = ST_ERROR;
    in.has_error = 1;
    ui_primary_view(&in, &v, NULL, &p);
    check(p.action == UI_ACT_RETRY && wcscmp(p.label, L"重新连接") == 0 && p.enabled && !p.blocked,
          "error + valid + ready: primary is enabled 重新连接");

    in.driver_state = DRV_NOT_INSTALLED;
    ui_primary_view(&in, &v, NULL, &p);
    check(!p.enabled && p.blocked && has(p.guard, L"驱动"),
          "error + driver missing: retry is blocked by driver guard");

    /* 未接入的方式不能伪造可连接；无线直连在缺少表单时会明确说明还缺什么。 */
    in = base_input();
    in.transport = TRANSPORT_MODE_DIRECT;
    ui_primary_view(&in, &v, NULL, &p);
    check(wcscmp(p.label, L"加入手机无线直连组") == 0 && !p.enabled && p.blocked,
          "direct without form data: 加入手机无线直连组 is shown but blocked");
    check(has(p.guard, L"组名") && has(p.guard, L"网卡"),
          "direct without form data: guard says what is still needed");

    in = base_input();
    in.transport = TRANSPORT_MODE_BLUETOOTH;
    ui_primary_view(&in, &v, NULL, &p);
    check(wcscmp(p.label, L"连接蓝牙手机") == 0 && !p.enabled && p.blocked
          && has(p.guard, L"蓝牙"),
          "bluetooth without its view: blocked honestly with method label");
    in = base_input();
    in.transport = TRANSPORT_MODE_USB;
    ui_primary_view(&in, &v, NULL, &p);
    check(wcscmp(p.label, L"连接 USB 手机") == 0 && !p.enabled && p.blocked
          && has(p.guard, L"USB"),
          "usb without its view: blocked honestly with method label");

    check(wcscmp(ui_method_label(TRANSPORT_MODE_WIFI), L"Wi-Fi") == 0
          && wcscmp(ui_method_label(TRANSPORT_MODE_DIRECT), L"无线直连") == 0
          && wcscmp(ui_method_label(TRANSPORT_MODE_BLUETOOTH), L"蓝牙") == 0
          && wcscmp(ui_method_label(TRANSPORT_MODE_USB), L"USB") == 0,
          "method labels use 04 vocabulary");
    check(wcscmp(ui_driver_badge(DRV_READY), L"驱动已就绪") == 0
          && wcscmp(ui_driver_badge(DRV_NOT_INSTALLED), L"驱动未安装") == 0
          && wcscmp(ui_driver_badge(DRV_NEED_REBOOT), L"驱动需重启") == 0
          && wcscmp(ui_driver_badge(DRV_UNKNOWN), L"状态未知") == 0,
          "driver badges match actual driver states");
    check(wcscmp(ui_driver_action_label(DRV_READY), L"打开声音设置") == 0
          && wcscmp(ui_driver_action_label(DRV_NEED_REBOOT), L"重新检查") == 0
          && wcscmp(ui_driver_action_label(DRV_NOT_INSTALLED), L"安装驱动") == 0,
          "driver action labels follow readiness and reboot state");
    check(has(ui_driver_description(DRV_NOT_INSTALLED), L"未检测到驱动")
          && has(ui_driver_description(DRV_NEED_REBOOT), L"重启")
          && has(ui_driver_description(DRV_READY), L"已就绪"),
          "driver descriptions explain each basic driver state honestly");
}

/* ---------------------------------------------------------------- 无线直连：表单校验 */
static void test_direct_validation(void)
{
    UiDirectAdapter a[5];
    UiDirectForm f;
    UiDirectValidation v;
    int n = fill_direct_adapters(a);
    int i;

    f = valid_direct_form();
    validate_direct(f, a, n, 0, &v);
    check(v.ok && v.first_bad == UI_DIRECT_FIELD_NONE && v.selected == 0,
          "direct valid form: ok and selected adapter 0");
    check(strcmp(v.ssid_utf8, "DIRECT-4X-bbbb") == 0
          && strcmp(v.passphrase_utf8, "cVN2YHmq") == 0,
          "direct valid form: UTF-8 SSID and passphrase handed to the join kernel");
    check(v.ssid_error[0] == 0 && v.pass_error[0] == 0 && v.adapter_error[0] == 0,
          "direct valid form: no inline errors");

    f = valid_direct_form();
    validate_direct(f, a, n, 1, &v);
    check(v.ok && v.selected == 1, "direct valid form accepts the 2.4-only adapter (with a warning)");

    /* 组名校验：空、仅空白、32 字节边界、中文按 UTF-8 字节计。 */
    f = valid_direct_form();
    f.ssid[0] = 0;
    validate_direct(f, a, n, 0, &v);
    check(!v.ok && v.ssid_error[0] != 0 && v.first_bad == UI_DIRECT_FIELD_SSID,
          "direct empty group name: inline SSID error and first_bad=SSID");
    f.ssid[0] = L' '; f.ssid[1] = L'\t'; f.ssid[2] = 0;
    validate_direct(f, a, n, 0, &v);
    check(!v.ok && v.first_bad == UI_DIRECT_FIELD_SSID, "direct whitespace-only group name is rejected");
    f = valid_direct_form();
    for (i = 0; i < 32; i++) f.ssid[i] = L'A';
    f.ssid[32] = 0;
    validate_direct(f, a, n, 0, &v);
    check(v.ok && strlen(v.ssid_utf8) == 32, "direct 32-byte group name accepted");
    f.ssid[32] = L'B'; f.ssid[33] = 0;
    validate_direct(f, a, n, 0, &v);
    check(!v.ok && v.first_bad == UI_DIRECT_FIELD_SSID, "direct 33-byte group name rejected");
    f = valid_direct_form();
    wcscpy(f.ssid, L"手机无线直连组测试组"); /* 10 chars = 30 UTF-8 bytes */
    validate_direct(f, a, n, 0, &v);
    check(v.ok && strlen(v.ssid_utf8) == 30, "direct 10-char Chinese group name (30 bytes) accepted");
    wcscpy(f.ssid, L"手机无线直连组测试组名"); /* 11 chars = 33 UTF-8 bytes */
    validate_direct(f, a, n, 0, &v);
    check(!v.ok && v.first_bad == UI_DIRECT_FIELD_SSID,
          "direct 11-char Chinese group name (33 bytes) rejected");
    f = valid_direct_form();
    wcscpy(f.ssid, L"  DIRECT-4X-bbbb  ");
    validate_direct(f, a, n, 0, &v);
    check(v.ok && strcmp(v.ssid_utf8, "DIRECT-4X-bbbb") == 0, "direct group name is trimmed");

    /* 口令校验：8–63 个可打印 ASCII，不修剪。 */
    f = valid_direct_form();
    f.passphrase[0] = 0;
    validate_direct(f, a, n, 0, &v);
    check(!v.ok && v.pass_error[0] != 0 && v.first_bad == UI_DIRECT_FIELD_PASS,
          "direct empty passphrase: inline error and first_bad=PASS");
    f = valid_direct_form();
    wcscpy(f.passphrase, L"1234567");
    validate_direct(f, a, n, 0, &v);
    check(!v.ok && v.first_bad == UI_DIRECT_FIELD_PASS, "direct 7-character passphrase rejected");
    wcscpy(f.passphrase, L"12345678");
    validate_direct(f, a, n, 0, &v);
    check(v.ok && strcmp(v.passphrase_utf8, "12345678") == 0,
          "direct 8-character passphrase accepted");
    for (i = 0; i < 63; i++) f.passphrase[i] = L'x';
    f.passphrase[63] = 0;
    validate_direct(f, a, n, 0, &v);
    check(v.ok && strlen(v.passphrase_utf8) == 63, "direct 63-character passphrase accepted");
    f.passphrase[63] = L'y'; f.passphrase[64] = 0;
    validate_direct(f, a, n, 0, &v);
    check(!v.ok && v.first_bad == UI_DIRECT_FIELD_PASS, "direct 64-character passphrase rejected");
    f = valid_direct_form();
    wcscpy(f.passphrase, L"口令口令口令口令");
    validate_direct(f, a, n, 0, &v);
    check(!v.ok && v.first_bad == UI_DIRECT_FIELD_PASS,
          "direct non-ASCII passphrase rejected before touching WLAN");
    f = valid_direct_form();
    wcscpy(f.passphrase, L" pass1234 ");
    validate_direct(f, a, n, 0, &v);
    check(v.ok && strcmp(v.passphrase_utf8, " pass1234 ") == 0,
          "direct passphrase keeps meaningful spaces verbatim");

    /* 网卡：非无线、承载默认路由/上网、未选择都被拒并有原因。 */
    f = valid_direct_form();
    validate_direct(f, a, n, 2, &v);
    check(!v.ok && v.first_bad == UI_DIRECT_FIELD_ADAPTER
          && (has(v.adapter_error, L"上网") || has(v.adapter_error, L"默认路由")),
          "direct internet-carrying wireless NIC rejected with reason");
    validate_direct(f, a, n, 3, &v);
    check(!v.ok && v.first_bad == UI_DIRECT_FIELD_ADAPTER && has(v.adapter_error, L"默认路由"),
          "direct any-default-route wireless NIC rejected with reason");
    validate_direct(f, a, n, 4, &v);
    check(!v.ok && v.first_bad == UI_DIRECT_FIELD_ADAPTER && has(v.adapter_error, L"无线"),
          "direct non-wireless NIC rejected with reason");
    validate_direct(f, a, n, -1, &v);
    check(!v.ok && v.first_bad == UI_DIRECT_FIELD_ADAPTER && v.adapter_error[0] != 0,
          "direct no selected adapter rejected with reason");
    validate_direct(f, a, 0, 0, &v);
    check(!v.ok && v.first_bad == UI_DIRECT_FIELD_ADAPTER, "direct empty adapter list rejected");

    /* 多个错误同时存在：按组名 → 口令 → 网卡的顺序定位。 */
    f = valid_direct_form();
    f.ssid[0] = 0;
    wcscpy(f.passphrase, L"short");
    validate_direct(f, a, n, 4, &v);
    check(v.first_bad == UI_DIRECT_FIELD_SSID, "direct first bad field is SSID when all three are wrong");
    f = valid_direct_form();
    wcscpy(f.passphrase, L"short");
    validate_direct(f, a, n, 4, &v);
    check(v.first_bad == UI_DIRECT_FIELD_PASS, "direct first bad field is passphrase before adapter");
}

/* ---------------------------------------------------------------- 无线直连：网卡与频段 */
static void test_direct_adapters(void)
{
    UiDirectAdapter a[5];
    wchar_t s[320];
    fill_direct_adapters(a);

    check(ui_direct_adapter_selectable(&a[0]) && ui_direct_adapter_selectable(&a[1]),
          "direct selectable adapters: eligible wireless NICs");
    check(!ui_direct_adapter_selectable(&a[2]) && !ui_direct_adapter_selectable(&a[3])
          && !ui_direct_adapter_selectable(&a[4]),
          "direct ineligible adapters: internet/default-route and non-wireless NICs");
    check(!ui_direct_adapter_selectable(NULL), "direct NULL adapter is never selectable");

    ui_direct_adapter_status(&a[4], s, 320);
    check(has(s, L"不是无线网卡"), "direct wired NIC status says it is not wireless");
    ui_direct_adapter_status(&a[2], s, 320);
    check(has(s, L"上网") && (has(s, L"不会") || has(s, L"不自动")),
          "direct internet NIC status says it will not switch the internet connection");
    ui_direct_adapter_status(&a[3], s, 320);
    check(has(s, L"默认路由"), "direct default-route NIC status names the default route");
    ui_direct_adapter_status(&a[1], s, 320);
    check(has(s, L"2.4 GHz") && has(s, L"对照"), "direct 2.4-only NIC row carries a pre-join band warning");
    ui_direct_adapter_status(&a[0], s, 320);
    check(has(s, L"无法"), "direct unknown-band NIC row says the band cannot be determined");

    ui_direct_adapter_note(&a[1], s, 320);
    check(has(s, L"2.4 GHz") && has(s, L"5 GHz") && has(s, L"对照") && !has(s, L"已兼容"),
          "direct 2.4-only note warns about 5 GHz groups without claiming compatibility");
    ui_direct_adapter_note(&a[0], s, 320);
    check(has(s, L"无法") && has(s, L"对照") && !has(s, L"兼容"),
          "direct unknown-band note is honest and never claims compatibility");
    ui_direct_adapter_note(NULL, s, 320);
    check(s[0] == 0, "direct no selected adapter has no band note");
    check(has(ui_direct_hint_text(), L"不会") && has(ui_direct_hint_text(), L"默认路由"),
          "direct hint states no automatic search and no default-route change");
}

/* ---------------------------------------------------------------- 无线直连：只读摘要与失败说明 */
static void test_direct_summary_and_errors(void)
{
    UiDirectForm f = valid_direct_form();
    UiDirectAdapter a[5], sel;
    UiDirectSummary s;
    UiErrorCopy e;
    fill_direct_adapters(a);

    sel = a[0];
    ui_direct_summary(&f, &sel, "192.168.49.164", &s);
    check(wcscmp(s.ssid, L"DIRECT-4X-bbbb") == 0, "direct summary shows the phone group name");
    check(has(s.pass_masked, L"••••") && has(s.pass_masked, L"收起")
          && !has(s.pass_masked, L"cVN2YHmq"),
          "direct summary masks the passphrase (plaintext never shown while connected)");
    check(wcscmp(s.adapter, L"Intel Wi-Fi 6 AX201") == 0,
          "direct summary shows the NIC used for the session");
    check(wcscmp(s.local_ipv4, L"192.168.49.164") == 0,
          "direct summary shows the bound local P2P IPv4");
    ui_direct_summary(&f, NULL, "", &s);
    check(wcscmp(s.adapter, L"—") == 0 && wcscmp(s.local_ipv4, L"—") == 0,
          "direct summary shows em dash for unknown adapter/address");
    ui_direct_summary(NULL, NULL, NULL, &s);
    check(wcscmp(s.ssid, L"—") == 0 && wcscmp(s.pass_masked, L"—") == 0,
          "direct summary never fabricates group/passphrase values");

    ui_direct_error_view("WPA2-PSK profile XML 生成失败（SSID 或口令不合法）", &e);
    check(has(e.fact, L"口令") && e.cause[0] && has(e.next, L"重新加入"),
          "direct error: passphrase/profile failure explains fact, cause and next step");
    ui_direct_error_view("扫描不到 SSID 或关联失败（频段/隐藏/口令/接口能力）", &e);
    check(has(e.fact, L"没有加入") && has(e.cause, L"频段") && has(e.next, L"核对"),
          "direct error: scan/association failure gives fact/cause/next");
    ui_direct_error_view("所选网卡承载默认路由或正在上网，不能用于加入手机组（不会改变默认路由或断开上网网卡）", &e);
    check(has(e.fact, L"网卡") && has(e.cause, L"默认路由") && has(e.next, L"无线网卡"),
          "direct error: refused NIC explains why and suggests another wireless NIC");
    ui_direct_error_view("WLAN 服务不可用 (1062)", &e);
    check(has(e.fact, L"无线服务") && has(e.next, L"WLAN")
          && !has(e.fact, L"1062") && !has(e.cause, L"1062") && !has(e.next, L"1062"),
          "direct error: WLAN service failure keeps the raw code out of the main error copy");
    ui_direct_error_view("添加本次尝试的 profile 到所选接口失败 (5, reason=8)", &e);
    check((has(e.fact, L"配置") || has(e.fact, L"加入"))
          && !has(e.fact, L"reason=") && !has(e.cause, L"reason=") && !has(e.next, L"reason="),
          "direct error: profile creation failure is explained without raw reason codes");
    ui_direct_error_view("101 握手失败：控制连接无应答", &e);
    check(has(e.fact, L"音频") && e.cause[0] && has(e.next, L"重新加入"),
          "direct error: post-join audio handshake failure says joined but audio not established");
    ui_direct_error_view("；删除防火墙规则 MicLink-Direct-UDP-5004 失败（需要管理员权限？HRESULT=0x80070005）", &e);
    check(has(e.fact, L"没有恢复") || has(e.fact, L"没恢复") || has(e.fact, L"未恢复")
          || has(e.fact, L"失败"),
          "direct error: rollback failure is stated as a fact");
    check(has(e.next, L"排查") && !has(e.next, L"0x80070005"),
          "direct error: rollback failure points to diagnostics without raw HRESULT");
    ui_direct_error_view("定向回滚部分失败（-3）", &e);
    check(has(e.fact, L"定向回滚部分失败（-3）"),
          "direct error: targeted partial rollback keeps the exact failure code in the main fact");
    check(has(e.cause, L"profile") && has(e.cause, L"规则") && has(e.cause, L"metric"),
          "direct error: partial rollback names residual profile/rule/metric risk");
    check(has(e.next, L"排查") && has(e.next, L"不要重复加入"),
          "direct error: partial rollback tells the user to inspect diagnostics before retrying");
    ui_direct_error_view("已取消加入；定向回滚部分失败（-3）", &e);
    check(has(e.fact, L"定向回滚部分失败（-3）") && !has(e.fact, L"已经取消"),
          "direct error: cancellation never masks a partial rollback failure");
    check(has(e.next, L"排查") && !has(e.next, L"再次加入，点"),
          "direct error: cancelled + rollback failure does not offer a plain retry");
    ui_direct_error_view("某种未识别的错误", &e);
    check(has(e.fact, L"没有加入") && has(e.cause, L"无法") && has(e.next, L"排查")
          && has(e.next, L"重新加入"),
          "direct error: unknown failure says the cause cannot be determined and points to diagnostics");
    ui_direct_error_view(NULL, &e);
    check(has(e.fact, L"没有加入") && has(e.cause, L"无法"),
          "direct error: missing reason falls back to honest unknown-cause copy");
    ui_direct_error_view("已取消加入", &e);
    check(has(e.fact, L"取消") && has(e.next, L"加入"),
          "direct error: a cancelled attempt is described as cancelled, not as a network failure");
}

/* ---------------------------------------------------------------- 无线直连：主状态 / 主操作 */
static void test_direct_states_and_primary(void)
{
    UiStateInput in = base_input();
    UiDirectForm f = valid_direct_form();
    UiDirectAdapter a[5];
    UiDirectValidation v;
    UiRelayView r;
    UiPrimaryView p;
    int n = fill_direct_adapters(a);

    in.transport = TRANSPORT_MODE_DIRECT;
    validate_direct(f, a, n, 0, &v);

    ui_relay_view(&in, &r);
    check(ui_main_state(&in) == UI_MAIN_IDLE, "direct idle: state is UI_MAIN_IDLE");
    check(wcscmp(r.tag, L"等手机先开始") == 0
          && wcscmp(r.title, L"手机先开始，电脑再连接。") == 0,
          "direct idle relay keeps the phone-first wording");
    check(has(r.next, L"无线直连") && has(r.next, L"组名") && has(r.next, L"口令"),
          "direct idle next says to start 无线直连 on the phone and enter group/passphrase");

    ui_primary_view(&in, NULL, &v, &p);
    check(p.action == UI_ACT_CONNECT && wcscmp(p.label, L"加入手机无线直连组") == 0
          && p.enabled && !p.blocked && p.guard[0] == 0,
          "direct idle valid: primary is enabled 加入手机无线直连组");
    check(wcscmp(ui_method_action(TRANSPORT_MODE_DIRECT), L"加入手机无线直连组") == 0,
          "direct method action uses the full 加入手机无线直连组 label");

    in.driver_state = DRV_NOT_INSTALLED;
    ui_primary_view(&in, NULL, &v, &p);
    check(!p.enabled && p.blocked && has(p.guard, L"驱动"),
          "direct idle driver missing: primary blocked by the driver guard");
    in.driver_state = DRV_READY;

    /* 失败的门控校验指出字段，避免把无效配置交给 WLAN。 */
    {
        UiDirectForm bad = f;
        bad.passphrase[0] = 0;
        validate_direct(bad, a, n, 0, &v);
        ui_primary_view(&in, NULL, &v, &p);
        check(!p.enabled && p.blocked && has(p.guard, L"口令")
              && p.direct_focus_field == UI_DIRECT_FIELD_PASS,
              "direct empty passphrase: blocked primary names 口令 and returns to the passphrase field");
    }
    {
        UiDirectForm bad = f;
        bad.ssid[0] = 0;
        validate_direct(bad, a, n, 0, &v);
        ui_primary_view(&in, NULL, &v, &p);
        check(!p.enabled && p.blocked && has(p.guard, L"组名")
              && p.direct_focus_field == UI_DIRECT_FIELD_SSID,
              "direct empty group name: blocked primary names 组名 and returns to the SSID field");
    }
    validate_direct(f, a, n, 4, &v);
    ui_primary_view(&in, NULL, &v, &p);
    check(!p.enabled && p.blocked && has(p.guard, L"网卡")
          && p.direct_focus_field == UI_DIRECT_FIELD_ADAPTER,
          "direct ineligible NIC: blocked primary names 网卡");

    /* 加入中 / 已加入：输入锁定，主操作是取消或断开。 */
    validate_direct(f, a, n, 0, &v);
    in.running = 1;
    in.direct_phase = MIC_JOIN_SESSION_JOINING;
    in.engine_state = ST_IDLE;
    ui_relay_view(&in, &r);
    check(ui_main_state(&in) == UI_MAIN_CONNECTING,
          "direct joining (before the engine starts): still shown as connecting");
    check(wcscmp(r.tag, L"正在加入") == 0 && has(r.title, L"正在加入")
          && wcscmp(r.turn, L"电脑") == 0 && has(r.next, L"手机"),
          "direct joining relay: 正在加入 and the PC is working");
    ui_primary_view(&in, NULL, &v, &p);
    check(p.action == UI_ACT_CANCEL && wcscmp(p.label, L"取消加入") == 0 && p.enabled,
          "direct joining: primary is enabled 取消加入");

    in.direct_phase = MIC_JOIN_SESSION_ACTIVE;
    in.engine_state = ST_HANDSHAKE;
    in.frames = 0;
    ui_relay_view(&in, &r);
    check(ui_main_state(&in) == UI_MAIN_CONNECTED_NO_MEDIA,
          "direct joined + handshake: connected-but-no-media state");
    check(wcscmp(r.title, L"已加入，等待音频。") == 0 && has(r.tag, L"已加入")
          && wcscmp(r.turn, L"手机") == 0 && has(r.next, L"来自手机"),
          "direct joined relay: 已加入，等待音频 and next points at the phone / 来自手机");
    ui_primary_view(&in, NULL, &v, &p);
    check(p.action == UI_ACT_DISCONNECT && wcscmp(p.label, L"断开连接") == 0 && p.enabled,
          "direct joined: primary is 断开连接, not 加入");

    in.engine_state = ST_STREAMING;
    in.frames = 0;
    ui_relay_view(&in, &r);
    check(ui_main_state(&in) == UI_MAIN_CONNECTED_NO_MEDIA
          && wcscmp(r.title, L"已加入，等待音频。") == 0,
          "direct streaming with 0 frames: still 已加入，等待音频");
    in.mute = 1;
    ui_relay_view(&in, &r);
    check(ui_main_state(&in) == UI_MAIN_LOCAL_MUTED
          && wcscmp(r.tag, L"已加入 · 输出已静音") == 0
          && has(r.title, L"还没送来声音"),
          "direct muted before media: separate joined+muted state, not fake sound");
    in.mute = 0;
    mark_fresh_media(&in, 12);
    ui_relay_view(&in, &r);
    check(ui_main_state(&in) == UI_MAIN_RECEIVING && wcscmp(r.tag, L"正在接收") == 0
          && wcscmp(r.title, L"正在接收声音。") == 0,
          "direct frames arrived: 正在接收声音");
    in.mute = 1;
    ui_relay_view(&in, &r);
    check(ui_main_state(&in) == UI_MAIN_LOCAL_MUTED
          && wcscmp(r.tag, L"正在接收 · 输出已静音") == 0
          && has(r.title, L"输出被静音"),
          "direct receiving muted: local mute has its own state and keeps receiving");

    /* 失败：回到错误态，可重试；不把失败当作成功或锁定。 */
    in = base_input();
    in.transport = TRANSPORT_MODE_DIRECT;
    in.has_error = 1;
    in.direct_phase = MIC_JOIN_SESSION_ERROR;
    ui_relay_view(&in, &r);
    check(ui_main_state(&in) == UI_MAIN_ERROR,
          "direct failure: state is UI_MAIN_ERROR");
    check(wcscmp(r.tag, L"需要处理") == 0 && has(r.title, L"没有加入")
          && wcscmp(r.turn, L"你") == 0 && has(r.next, L"重新加入"),
          "direct failure relay: states failure and asks the user to retry");
    ui_primary_view(&in, NULL, &v, &p);
    check(p.action == UI_ACT_RETRY && wcscmp(p.label, L"重新加入") == 0 && p.enabled,
          "direct failure valid form: primary is enabled 重新加入");
    in.has_error = 0;
    check(ui_main_state(&in) == UI_MAIN_ERROR,
          "direct ERROR phase alone still reports failure");

    in.direct_phase = 0;
    in.driver_state = DRV_NEED_REBOOT;
    ui_relay_view(&in, &r);
    check(ui_main_state(&in) == UI_MAIN_DRIVER_NOT_READY
          && has(r.tag, L"重启") && has(r.next, L"重新检查"),
          "direct idle + driver reboot: driver gate precedes the direct form");
}

/* ---------------------------------------------------------------- 驱动全状态 / 连接门控 */
static void test_driver_states(void)
{
    UiStateInput in;
    UiWifiForm f = valid_form();
    UiWifiValidation v;
    UiPrimaryView p;
    UiRelayView r;
    static const int not_ready[] = {
        DRV_NOT_INSTALLED, DRV_INSTALLING, DRV_WAIT_UAC, DRV_WRITING,
        DRV_NEED_REBOOT, DRV_ERROR, DRV_UNKNOWN
    };
    size_t i;

    validate(f, &v);

    check(wcscmp(ui_driver_badge(DRV_INSTALLING), L"安装中") == 0,
          "driver installing: badge is 安装中");
    check(wcscmp(ui_driver_badge(DRV_WAIT_UAC), L"等待 UAC") == 0,
          "driver waiting UAC: badge is 等待 UAC");
    check(wcscmp(ui_driver_badge(DRV_WRITING), L"正在写入") == 0,
          "driver writing: badge is 正在写入");
    check(wcscmp(ui_driver_badge(DRV_ERROR), L"驱动错误") == 0,
          "driver error: badge is 驱动错误");

    check(ui_driver_action_enabled(DRV_READY)
          && ui_driver_action_enabled(DRV_NOT_INSTALLED)
          && ui_driver_action_enabled(DRV_NEED_REBOOT)
          && ui_driver_action_enabled(DRV_ERROR)
          && ui_driver_action_enabled(DRV_UNKNOWN),
          "driver: ready/install/recheck/reinstall actions are clickable");
    check(!ui_driver_action_enabled(DRV_INSTALLING)
          && !ui_driver_action_enabled(DRV_WAIT_UAC)
          && !ui_driver_action_enabled(DRV_WRITING),
          "driver: transient install states expose no fake advance button");

    check(wcscmp(ui_driver_action_label(DRV_ERROR), L"重新安装驱动") == 0,
          "driver error: primary repair action is 重新安装驱动");
    check(has(ui_driver_action_label(DRV_INSTALLING), L"安装")
          && has(ui_driver_action_label(DRV_WAIT_UAC), L"权限")
          && has(ui_driver_action_label(DRV_WRITING), L"写入"),
          "driver transient action labels describe the real stage");
    check(has(ui_driver_description(DRV_INSTALLING), L"安装")
          && has(ui_driver_description(DRV_WAIT_UAC), L"权限")
          && has(ui_driver_description(DRV_WRITING), L"写入")
          && has(ui_driver_description(DRV_ERROR), L"重新安装"),
          "driver transient/error descriptions explain what is really happening");
    check(has(ui_driver_description(DRV_NEED_REBOOT), L"不需要再安装")
          && has(ui_driver_description(DRV_NEED_REBOOT), L"重新检查"),
          "driver need-restart description does not ask to install again");

    check(ui_driver_can_connect(DRV_READY) == 1, "driver ready: connection gate is open");
    check(ui_driver_can_uninstall(DRV_READY) && ui_driver_can_uninstall(DRV_NEED_REBOOT)
          && ui_driver_can_uninstall(DRV_ERROR)
          && !ui_driver_can_uninstall(DRV_NOT_INSTALLED)
          && !ui_driver_can_uninstall(DRV_INSTALLING)
          && !ui_driver_can_uninstall(DRV_WAIT_UAC)
          && !ui_driver_can_uninstall(DRV_WRITING),
          "driver uninstall is offered only for installed/failed states, never mid-install");
    for (i = 0; i < sizeof(not_ready) / sizeof(not_ready[0]); i++) {
        in = base_input();
        in.driver_state = not_ready[i];
        ui_primary_view(&in, &v, NULL, &p);
        check(!p.enabled && p.blocked && p.guard[0] != 0 && p.action == UI_ACT_CONNECT
              && wcscmp(p.label, L"连接手机") == 0,
              "driver not ready: connect button stays disabled with a written reason");
        check(ui_driver_can_connect(not_ready[i]) == 0,
              "driver not ready: can_connect is false");
        check(wcscmp(p.guard, ui_driver_guard(not_ready[i])) == 0,
              "driver not ready: connect guard is the driver guard");
        ui_relay_view(&in, &r);
        check(ui_main_state(&in) == UI_MAIN_DRIVER_NOT_READY,
              "driver not ready: main state is DRIVER_NOT_READY");
        check(!has(r.title, L"已连接") && !has(r.tag, L"已连接"),
              "driver not ready: relay never claims connected");
    }

    in = base_input();
    in.driver_state = DRV_INSTALLING;
    ui_relay_view(&in, &r);
    check(has(r.tag, L"安装") && has(r.next, L"权限"),
          "driver installing: relay says installer is starting and UAC will follow");
    in.driver_state = DRV_WAIT_UAC;
    ui_relay_view(&in, &r);
    check(has(r.tag, L"UAC") && has(r.title, L"允许") && has(r.next, L"权限提示"),
          "driver waiting UAC: relay asks the user to allow the Windows prompt");
    in.driver_state = DRV_WRITING;
    ui_relay_view(&in, &r);
    check(has(r.tag, L"写入") && has(r.title, L"写入")
          && has(r.next, L"不用操作"),
          "driver writing: relay says files are being written and no action is needed");
    in.driver_state = DRV_ERROR;
    ui_relay_view(&in, &r);
    check(has(r.tag, L"错误") && has(r.next, L"重新安装") && has(r.next, L"排查"),
          "driver error: relay offers reinstall or troubleshooting");
    check(has(r.next, L"无法确定") && has(ui_driver_description(DRV_ERROR), L"无法确定")
          && has(ui_driver_description(DRV_ERROR), L"重新安装")
          && has(ui_driver_description(DRV_ERROR), L"排查"),
          "driver error: in-place copy states the cause cannot be determined and gives one next step");

    check(wcscmp(ui_driver_guard(DRV_INSTALLING), L"驱动正在安装，装好后才能连接。") == 0
          && has(ui_driver_guard(DRV_WAIT_UAC), L"UAC")
          && has(ui_driver_guard(DRV_WRITING), L"写入")
          && has(ui_driver_guard(DRV_ERROR), L"驱动")
          && !has(ui_driver_guard(DRV_NEED_REBOOT), L"安装"),
          "driver guards are specific and reboot guard never says install");

    check(wcscmp(ui_driver_alt_label(DRV_ERROR), L"查看排查") == 0
          && wcscmp(ui_driver_alt_label(DRV_READY), L"重新检查") == 0
          && ui_driver_alt_label(DRV_INSTALLING)[0] == 0
          && ui_driver_alt_label(DRV_WAIT_UAC)[0] == 0
          && ui_driver_alt_label(DRV_WRITING)[0] == 0,
          "driver secondary actions: error can open troubleshooting, ready can re-check, transient stages have none");
}

/* ---------------------------------------------------------------- Wi-Fi 校验 */
static void test_wifi_validation(void)
{
    UiWifiForm f;
    UiWifiValidation v;
    UiStateInput in = base_input();
    UiPrimaryView p;

    f = valid_form();
    validate(f, &v);
    check(v.ok && v.host_error[0] == 0 && v.port_error[0] == 0 && v.media_error[0] == 0,
          "valid form: no errors");
    check(v.port == 8125 && v.media_port == 0 && strcmp(v.host_utf8, "192.168.1.24") == 0,
          "valid form: host utf8, port 8125 and empty media -> random 0");
    check(v.first_bad == UI_FIELD_NONE, "valid form: no first bad field");

    f = valid_form();
    f.host[0] = 0;
    validate(f, &v);
    ui_primary_view(&in, &v, NULL, &p);
    check(!v.ok && v.host_error[0] != 0 && v.first_bad == UI_FIELD_HOST,
          "empty host: inline host error and first_bad=HOST");
    check(wcscmp(p.label, L"连接手机") == 0 && !p.enabled && p.blocked
          && p.focus_field == UI_FIELD_HOST && has(p.guard, L"手机地址"),
          "empty host: primary blocked, guard explains, focus returns to host");

    f = valid_form();
    wcscpy(f.host, L"192.168.1.300");
    validate(f, &v);
    check(!v.ok && v.first_bad == UI_FIELD_HOST, "IPv4 octet > 255 is rejected with host error");
    f = valid_form();
    wcscpy(f.host, L"192.168.1");
    validate(f, &v);
    check(!v.ok && v.first_bad == UI_FIELD_HOST, "short IPv4 is rejected");
    f = valid_form();
    wcscpy(f.host, L"bad host");
    validate(f, &v);
    check(!v.ok && v.first_bad == UI_FIELD_HOST, "host with a space is rejected");
    f = valid_form();
    wcscpy(f.host, L"phone_local");
    validate(f, &v);
    check(!v.ok && v.first_bad == UI_FIELD_HOST, "host with underscore is rejected");
    f = valid_form();
    wcscpy(f.host, L"  phone.local  ");
    validate(f, &v);
    check(v.ok && v.first_bad == UI_FIELD_NONE && strcmp(v.host_utf8, "phone.local") == 0,
          "hostname is accepted and trimmed");

    f = valid_form();
    f.port[0] = 0;
    validate(f, &v);
    check(!v.ok && v.port_error[0] != 0 && v.first_bad == UI_FIELD_PORT,
          "empty control port is invalid (no silent default)");
    {
        static const wchar_t *bad_ports[] = { L"0", L"65536", L"-1", L"+8125", L"8125abc", L"80 80" };
        size_t i;
        for (i = 0; i < sizeof(bad_ports) / sizeof(bad_ports[0]); i++) {
            char label[96];
            f = valid_form();
            wcscpy(f.port, bad_ports[i]);
            validate(f, &v);
            snprintf(label, sizeof(label), "invalid control port '%ls' rejected", bad_ports[i]);
            check(!v.ok && v.port_error[0] != 0 && v.first_bad == UI_FIELD_PORT, label);
        }
        f = valid_form();
        wcscpy(f.port, L" 8125 ");
        validate(f, &v);
        check(v.ok && v.port == 8125, "control port with surrounding spaces is trimmed");
        f = valid_form();
        wcscpy(f.port, L"65535");
        validate(f, &v);
        check(v.ok && v.port == 65535, "control port 65535 accepted");
        f = valid_form();
        wcscpy(f.port, L"008125");
        validate(f, &v);
        check(v.ok && v.port == 8125, "control port with leading zeros accepted as digits");
    }

    f = valid_form();
    wcscpy(f.media, L"abc");
    validate(f, &v);
    ui_primary_view(&in, &v, NULL, &p);
    check(!v.ok && v.media_error[0] != 0 && v.first_bad == UI_FIELD_MEDIA,
          "non-numeric media port rejected");
    check(p.focus_field == UI_FIELD_MEDIA && has(p.guard, L"媒体端口") && !p.enabled,
          "bad media port: guard mentions 媒体端口 and focus returns there");
    f = valid_form();
    wcscpy(f.media, L"5004");
    validate(f, &v);
    check(v.ok && v.media_port == 5004, "fixed media port accepted");
    f = valid_form();
    wcscpy(f.media, L"   ");
    validate(f, &v);
    check(v.ok && v.media_port == 0, "whitespace-only media port keeps random semantics");
    f = valid_form();
    wcscpy(f.media, L"70000");
    validate(f, &v);
    check(!v.ok && v.first_bad == UI_FIELD_MEDIA, "media port above 65535 rejected");

    /* 多个字段同时错：按地址→控制端口→媒体端口的顺序把焦点带回第一处。 */
    f = valid_form();
    f.host[0] = 0;
    wcscpy(f.port, L"70000");
    wcscpy(f.media, L"x");
    validate(f, &v);
    check(!v.ok && v.first_bad == UI_FIELD_HOST, "first bad field is host when host is also wrong");
    f = valid_form();
    wcscpy(f.port, L"70000");
    wcscpy(f.media, L"x");
    validate(f, &v);
    check(v.first_bad == UI_FIELD_PORT, "first bad field is port before media");
    ui_primary_view(&in, &v, NULL, &p);
    check(p.focus_field == UI_FIELD_PORT && has(p.guard, L"控制端口"), "guard names the first bad field");
}

/* ---------------------------------------------------------------- 通道 / 主表 */
static void test_channel(void)
{
    UiStateInput in = base_input();
    UiChannelView c;

    in.running = 1;
    in.engine_state = ST_STREAMING;
    mark_fresh_media(&in, 10);
    ui_channel_view(&in, -12.0f, -6.0f, -5.0f, &c);
    check(c.live && c.from_known && c.signal_known && c.can_mute,
          "receiving with signal: live, both meters known, mute available");
    check(wcscmp(c.from_text, L"-12.0 dBFS") == 0, "来自手机 shows its own dBFS reading");
    check(wcscmp(c.signal_text, L"-6.0") == 0, "signal level shows main dBFS value");
    check(!c.clip && !c.flag_on && c.signal_flag[0] == 0, "normal signal has no warning flag");
    check(has(c.peak_text, L"-5.0"), "peak text carries the peak reading");
    check(has(c.note, L"主表 = 来自手机 + 本地增益"), "receiving note explains the gain chain");
    check(c.from_bar_pm > 0 && c.from_bar_pm < 1000 && c.signal_bar_pm > c.from_bar_pm,
          "main bar is higher than 来自手机 after positive gain");

    in.gain_db10 = 60;
    ui_channel_view(&in, -12.0f, -6.0f, -5.0f, &c);
    check(wcscmp(c.from_text, L"-12.0 dBFS") == 0 && wcscmp(c.signal_text, L"-6.0") == 0,
          "gain shows up in the main meter only, not in 来自手机");

    {
        wchar_t before_sig[32], before_from[32], before_peak[48];
        UiStateInput m = in;
        m.mute = 1;
        ui_channel_view(&in, -12.0f, -6.0f, -5.0f, &c);
        wcscpy(before_sig, c.signal_text);
        wcscpy(before_from, c.from_text);
        wcscpy(before_peak, c.peak_text);
        ui_channel_view(&m, -12.0f, -6.0f, -5.0f, &c);
        check(c.live && c.signal_known && wcscmp(c.signal_text, before_sig) == 0
              && wcscmp(c.from_text, before_from) == 0 && wcscmp(c.peak_text, before_peak) == 0,
              "local mute leaves signal, 来自手机 and peak readings unchanged");
        check(!c.flag_on && !c.clip, "local mute does not turn the main meter into 无信号");
        check(has(c.note, L"本地静音前") && has(c.note, L"输出已被静音") && c.note_strong,
              "local mute note says main meter is pre-mute and output is muted");
    }

    in = base_input();
    ui_channel_view(&in, -96.0f, -96.0f, -96.0f, &c);
    check(!c.live && !c.from_known && !c.signal_known && c.signal_text[0] == 0x2014
          && wcscmp(c.from_text, L"—") == 0 && c.signal_flag[0] != 0 && c.flag_on,
          "idle: both meters show em dash, not 0 dBFS");
    check(!c.can_mute && has(c.note, L"连接并收到声音后"), "idle: mute unavailable and note explains");

    in = base_input();
    in.running = 1;
    in.engine_state = ST_STREAMING;
    in.frames = 0;
    ui_channel_view(&in, -96.0f, -96.0f, -96.0f, &c);
    check(!c.live && c.can_mute && has(c.note, L"控制连接已好") && has(c.note, L"来自手机"),
          "connected before media: note separates control connected from media arrival");
    check(wcscmp(c.signal_text, L"—") == 0 && c.flag_on && has(c.signal_flag, L"无信号"),
          "connected before media: main meter is — / 无信号");

    mark_fresh_media(&in, 10);
    ui_channel_view(&in, -80.0f, -80.0f, -80.0f, &c);
    check(c.live && !c.from_known && !c.signal_known && c.flag_on
          && has(c.signal_flag, L"无信号") && wcscmp(c.signal_text, L"—") == 0,
          "receiving with silent phone: — / 无信号, not a numeric 0");
    check(has(c.note, L"发送静音") && has(c.note, L"推流音量"),
          "silent phone note points at phone-side send mute / push volume");

    in = base_input();
    in.running = 1;
    in.engine_state = ST_STREAMING;
    mark_fresh_media(&in, 10);
    in.gain_db10 = 140;
    ui_channel_view(&in, -6.0f, 0.0f, 0.0f, &c);
    check(c.clip && c.flag_on && has(c.signal_flag, L"削波"), "high gain + hot input flags clipping");
    check(wcscmp(c.signal_text, L"0.0") == 0, "main reading saturates at 0.0 dBFS");
    check(has(c.note, L"削波") && has(c.note, L"本地增益"), "clip note suggests lowering local gain");

    in.gain_db10 = -600;
    ui_channel_view(&in, -3.0f, -63.0f, -63.0f, &c);
    check(!c.signal_known && c.from_known && !c.flag_on && c.signal_flag[0] == 0,
          "very low local gain hides the main reading without claiming 无信号");
    check(has(c.note, L"本地增益很低"), "very low local gain note explains the low main meter");

    in = base_input();
    in.running = 1;
    in.engine_state = ST_STREAMING;
    mark_fresh_media(&in, 10);
    ui_channel_view(&in, -12.0f, -6.0f, -96.0f, &c);
    check(has(c.peak_text, L"—"), "unknown peak shows em dash");

    {
        wchar_t s[32];
        ui_phone_vol_text(5, s, 32);
        check(wcscmp(s, L"5 档 · 0 dB") == 0, "phone vol 5 shows 5 档 · 0 dB");
        ui_phone_vol_text(0, s, 32);
        check(wcscmp(s, L"0 档 · 静音") == 0, "phone vol 0 shows 0 档 · 静音");
        ui_phone_vol_text(9, s, 32);
        check(wcscmp(s, L"9 档 · +24 dB") == 0, "phone vol 9 shows +24 dB");
        ui_phone_vol_text(1, s, 32);
        check(wcscmp(s, L"1 档 · -24 dB") == 0, "phone vol 1 shows -24 dB");
        ui_phone_vol_text(-1, s, 32);
        check(wcscmp(s, L"—") == 0, "unknown phone vol shows em dash");
        ui_phone_vol_text(12, s, 32);
        check(wcscmp(s, L"—") == 0, "out-of-range phone vol shows em dash");
    }
}

/* ---------------------------------------------------------------- 输出状态 */
static void test_output(void)
{
    UiStateInput in = base_input();
    UiOutputView o;

    ui_output_view(&in, &o);
    check(o.state == UI_OUT_WAITING_CONNECT && wcscmp(o.label, L"等待连接") == 0,
          "output idle: 等待连接");

    in.driver_state = DRV_NOT_INSTALLED;
    ui_output_view(&in, &o);
    check(o.state == UI_OUT_NONE && wcscmp(o.label, L"没有输出") == 0,
          "output driver missing: 没有输出");

    in = base_input();
    in.running = 1;
    in.engine_state = ST_STREAMING;
    in.frames = 0;
    ui_output_view(&in, &o);
    check(o.state == UI_OUT_WAITING_MEDIA && wcscmp(o.label, L"等待手机送来声音") == 0,
          "output connected before media: 等待手机送来声音");

    mark_fresh_media(&in, 10);
    ui_output_view(&in, &o);
    check(o.state == UI_OUT_WRITING && wcscmp(o.label, L"正在写入") == 0,
          "output receiving + injected bytes: 正在写入");

    in.mute = 1;
    ui_output_view(&in, &o);
    check(o.state == UI_OUT_MUTED && wcscmp(o.label, L"输出已静音") == 0
          && has(o.note, L"本地静音") && has(o.note, L"手机仍在发送"),
          "output muted: 输出已静音 and phone still sending");

    in.injected = 0;
    in.device_ready = 0;
    ui_output_view(&in, &o);
    check(o.state == UI_OUT_MUTED && wcscmp(o.label, L"输出已静音") == 0,
          "output muted with nothing written yet still shows 输出已静音");

    /* 本地静音在「已连上但还没声音」时也必须出现，且不能谎称手机正在发送。 */
    in = base_input();
    in.running = 1;
    in.engine_state = ST_STREAMING;
    in.frames = 0;
    in.mute = 1;
    ui_output_view(&in, &o);
    check(o.state == UI_OUT_MUTED && wcscmp(o.label, L"输出已静音") == 0,
          "output muted before first media frame: 输出已静音");
    check(has(o.note, L"本地静音") && !has(o.note, L"手机仍在发送")
          && !has(o.note, L"手机还在发送"),
          "output muted before media: note does not claim the phone is already sending");
    {
        UiRelayView r;
        UiChannelView c;
        ui_relay_view(&in, &r);
        check(ui_main_state(&in) == UI_MAIN_LOCAL_MUTED,
              "muted before media: main state is LOCAL_MUTED");
        check(wcscmp(r.tag, L"已连接 · 输出已静音") == 0,
              "muted before media: relay tag shows connected + output muted");
        check(has(r.title, L"输出已静音") || has(r.title, L"输出被静音")
              || has(r.title, L"静音"),
              "muted before media: relay title names output muted");
        check(!has(r.title, L"手机还在发送") && !has(r.next, L"手机那边不用动"),
              "muted before media: relay does not claim the phone is already sending");
        ui_channel_view(&in, -96.0f, -96.0f, -96.0f, &c);
        check(!c.signal_known && !c.from_known && has(c.signal_flag, L"无信号")
              && has(c.note, L"输出已静音") && has(c.note, L"还没送来声音"),
              "muted before media: channel stays at no signal and explains output muted");
        check(c.can_mute, "muted before media: mute control stays available");
    }

    in = base_input();
    in.running = 1;
    in.engine_state = ST_STREAMING;
    mark_fresh_media(&in, 10);
    in.injected = 0;
    in.device_ready = 0;
    ui_output_view(&in, &o);
    check(o.state == UI_OUT_NONE && wcscmp(o.label, L"没有输出") == 0,
          "output receiving but nothing injected/ready: 没有输出, not fake success");

    in = base_input();
    in.engine_state = ST_ERROR;
    in.has_error = 1;
    ui_output_view(&in, &o);
    check(o.state == UI_OUT_NONE && wcscmp(o.label, L"没有输出") == 0,
          "output error: 没有输出");

    /* 连接中但还没有输出：是等待连接，不是正在写入。 */
    in = base_input();
    in.running = 1;
    in.engine_state = ST_CONNECTING;
    ui_output_view(&in, &o);
    check(o.state == UI_OUT_WAITING_CONNECT && wcscmp(o.label, L"等待连接") == 0,
          "connecting: output still 等待连接");

    /* 驱动处于安装瞬时态：没有输出，状态来自驱动而不是连接。 */
    in = base_input();
    in.driver_state = DRV_WRITING;
    ui_output_view(&in, &o);
    check(o.state == UI_OUT_NONE && wcscmp(o.label, L"没有输出") == 0,
          "driver writing: output is 没有输出 until the driver is ready");
}

/* ---------------------------------------------------------------- 本机监听 / 监听实验室 */
static void test_monitor(void)
{
    UiStateInput in = base_input();
    MonitorStatus m = base_monitor();
    UiMonitorView v;

    ui_monitor_view(&in, &m, &v);
    check(v.state == UI_MON_OFF && !v.on && !v.active && !v.muted,
          "monitor default: off and not playing");
    check(wcscmp(v.badge, L"关") == 0, "monitor default: badge is 关");
    check(has(v.note, L"默认关闭") && has(v.note, L"不会自动开启"),
          "monitor default: note says off by default and never auto-starts");
    check(wcscmp(v.volume, L"70%") == 0, "monitor default: volume shows 70%");
    check(has(v.device, L"跟随系统默认"), "monitor default: device follows system default");
    check(has(v.effect, L"原声") && !has(v.effect, L"正在处理"),
          "monitor default: effect is untreated original");
    check(v.mute_note[0] == 0 && !v.warning, "monitor default: no warning note");

    /* 监听开启并播放：只说明监听副本，不宣称虚拟麦克风成功。 */
    in = base_input();
    m = base_monitor();
    m.wanted = 1;
    m.active = 1;
    wcscpy(m.device, L"扬声器 (Realtek)");
    ui_monitor_view(&in, &m, &v);
    check(v.state == UI_MON_PLAYING && v.on && v.active && !v.muted,
          "monitor playing: wanted + active = PLAYING");
    check(wcscmp(v.badge, L"开") == 0, "monitor playing: badge is 开");
    check(has(v.device, L"跟随系统默认") && has(v.device, L"扬声器 (Realtek)"),
          "monitor playing: device names default and active endpoint");
    check(has(v.note, L"虚拟麦克风") && has(v.note, L"副本") && has(v.note, L"不代表"),
          "monitor playing: states it is a monitor copy and not the virtual mic");
    check(!has(v.note, L"已成功") && !has(v.note, L"正在写入"),
          "monitor playing: never claims virtual microphone success");

    /* 本地静音会拦住监听：即使监听当开，也要单独给出警告。 */
    in.mute = 1;
    in.running = 1;
    in.engine_state = ST_STREAMING;
    ui_monitor_view(&in, &m, &v);
    check(v.state == UI_MON_MUTED && v.muted && v.warning,
          "monitor muted: local mute changes state to MUTED with warning");
    check(has(v.badge, L"开") && has(v.badge, L"静音"),
          "monitor muted: badge says on but blocked by mute");
    check(has(v.mute_note, L"本地静音") && has(v.mute_note, L"拦住本机监听")
          && has(v.mute_note, L"取消本地静音"),
          "monitor muted: clearly says local mute blocks monitor and how to recover");

    /* 监听关闭时，本地静音仍要说明监听也会被拦住。 */
    in = base_input();
    in.mute = 1;
    in.running = 1;
    in.engine_state = ST_STREAMING;
    m = base_monitor();
    ui_monitor_view(&in, &m, &v);
    check(v.state == UI_MON_OFF && wcscmp(v.badge, L"关") == 0,
          "monitor off with local mute: still shown off");
    check(has(v.mute_note, L"拦住本机监听"),
          "monitor off with local mute: still warns that mute blocks monitor");

    /* 已请求开启、但还没有可用输出：启动中。 */
    in = base_input();
    m = base_monitor();
    m.wanted = 1;
    ui_monitor_view(&in, &m, &v);
    check(v.state == UI_MON_OPENING && has(v.badge, L"启动中"),
          "monitor opening: wanted but not active yet = OPENING");
    check(has(v.note, L"正在打开"), "monitor opening: note says opening output device");
    check(!has(v.note, L"正在播放"), "monitor opening: does not claim playing");

    /* 未接输出设备。 */
    m = base_monitor();
    m.wanted = 1;
    m.issue = MON_ISSUE_NO_DEVICE;
    ui_monitor_view(&in, &m, &v);
    check(v.state == UI_MON_UNAVAILABLE && v.warning,
          "monitor no device: UNAVAILABLE with warning");
    check(has(v.badge, L"开") && has(v.badge, L"无输出"),
          "monitor no device: badge admits no output");
    check(has(v.note, L"没有可用的播放设备") && has(v.note, L"耳机或扬声器")
          && has(v.note, L"自动重试"),
          "monitor no device: readable reason and next step");
    check(has(v.device, L"未发现播放设备"), "monitor no device: device line says no playback device");
    check(!has(v.effect, L"正在处理"), "monitor no device: effect not claimed active");

    /* 所选设备失效：明确不偷偷换到其他扬声器。 */
    m = base_monitor();
    m.wanted = 1;
    m.issue = MON_ISSUE_DEVICE_MISSING;
    wcscpy(m.selected_id, L"{absent-endpoint}");
    wcscpy(m.selected_name, L"耳机 (USB)");
    ui_monitor_view(&in, &m, &v);
    check(v.state == UI_MON_UNAVAILABLE && has(v.device, L"耳机 (USB)")
          && has(v.device, L"不可用"),
          "monitor endpoint missing: names unavailable selected device");
    check(has(v.note, L"不会改用其他扬声器") && has(v.note, L"改选")
          && has(v.note, L"重新接上"),
          "monitor endpoint missing: explains no fallback and next steps");

    /* 播放中设备断开。 */
    m = base_monitor();
    m.wanted = 1;
    m.issue = MON_ISSUE_DEVICE_LOST;
    wcscpy(m.selected_id, L"{usb-headset}");
    wcscpy(m.selected_name, L"耳机 (USB)");
    ui_monitor_view(&in, &m, &v);
    check(v.state == UI_MON_UNAVAILABLE && has(v.note, L"断开")
          && has(v.note, L"检查") && has(v.note, L"重试"),
          "monitor device lost: readable reason and retry next step");
    check(!v.active, "monitor device lost: not shown active");

    /* 初始化失败。 */
    m = base_monitor();
    m.wanted = 1;
    m.issue = MON_ISSUE_INIT_FAILED;
    ui_monitor_view(&in, &m, &v);
    check(v.state == UI_MON_UNAVAILABLE && has(v.note, L"初始化失败")
          && has(v.note, L"重新打开") && has(v.note, L"Windows 音频服务"),
          "monitor init failed: explains failure and what to try next");

    /* 处理效果状态：选项不等于生效。 */
    in = base_input();
    m = base_monitor();
    m.suppression = 1;
    m.module = 0;
    m.wanted = 0;
    ui_monitor_view(&in, &m, &v);
    check(has(v.effect, L"Ring Out") && has(v.effect, L"打开监听后生效")
          && !has(v.effect, L"正在处理"),
          "Ring Out selected while monitor off: shown as selected, not effective");

    m.wanted = 1;
    m.active = 0;
    ui_monitor_view(&in, &m, &v);
    check(has(v.effect, L"Ring Out") && has(v.effect, L"等待监听开始")
          && !has(v.effect, L"正在处理"),
          "Ring Out selected before playback: waiting, not effective");

    m.active = 1;
    m.switching = 1;
    m.filters = 4;
    ui_monitor_view(&in, &m, &v);
    check(has(v.effect, L"正在切换") && !has(v.effect, L"正在处理"),
          "Ring Out switching: never pretends the effect already applies");

    m.switching = 0;
    m.filters = 3;
    ui_monitor_view(&in, &m, &v);
    check(has(v.effect, L"Ring Out") && has(v.effect, L"正在处理")
          && has(v.effect, L"陷波 3"),
          "Ring Out active: reports effective processing and learned notches");

    m.ring_available = 0;
    ui_monitor_view(&in, &m, &v);
    check(has(v.effect, L"不可用") && has(v.effect, L"原声")
          && !has(v.effect, L"正在处理"),
          "Ring Out unavailable: says unavailable and actual output is original");

    /* SpeexDSP AEC：实验边界、可用性与延迟。 */
    m = base_monitor();
    m.suppression = 1;
    m.module = 1;
    m.wanted = 1;
    m.active = 1;
    m.delay_ms = 170;
    ui_monitor_view(&in, &m, &v);
    check(has(v.effect, L"SpeexDSP AEC") && has(v.effect, L"实验")
          && has(v.effect, L"正在处理") && has(v.effect, L"170 ms"),
          "AEC active: labels experiment, effective processing and delay");

    m.wanted = 0;
    ui_monitor_view(&in, &m, &v);
    check(has(v.effect, L"SpeexDSP AEC") && has(v.effect, L"打开监听后生效")
          && !has(v.effect, L"正在处理"),
          "AEC selected while monitor off: not claimed effective");

    m.wanted = 1;
    m.active = 1;
    m.aec_available = 0;
    ui_monitor_view(&in, &m, &v);
    check(has(v.effect, L"不可用") && has(v.effect, L"原声")
          && !has(v.effect, L"正在处理"),
          "AEC unavailable: says unavailable and actual output is original");

    /* suppression off overrides selected module. */
    m = base_monitor();
    m.module = 1;
    m.wanted = 1;
    m.active = 1;
    ui_monitor_view(&in, &m, &v);
    check(has(v.effect, L"原声") && !has(v.effect, L"SpeexDSP"),
          "processing disabled: effect is original even with a module remembered");

    /* 监听音量独立显示并夹在 0..100。 */
    m = base_monitor();
    m.volume = 150;
    ui_monitor_view(&in, &m, &v);
    check(wcscmp(v.volume, L"100%") == 0, "monitor volume: out-of-range high clamps to 100%");
    m.volume = -20;
    ui_monitor_view(&in, &m, &v);
    check(wcscmp(v.volume, L"0%") == 0, "monitor volume: out-of-range low clamps to 0%");
}

static void test_bt_usb_primary(void)
{
    UiStateInput in = base_input();
    UiWifiForm f = valid_form();
    UiWifiValidation v;
    UiPrimaryView p;
    UiBluetoothView bt;
    UiUsbView us;

    validate(f, &v);
    memset(&bt, 0, sizeof(bt));
    bt.ready = 1;
    strcpy(bt.endpoint, "AABBCCDDEEFF");
    memset(&us, 0, sizeof(us));
    us.ready = 1;
    us.state = UI_USB_ONE;
    wcscpy(us.selected_serial, L"TESTUSB");

    in.transport = TRANSPORT_MODE_BLUETOOTH;
    ui_primary_view_full(&in, &v, NULL, &bt, &us, &p);
    check(p.action == UI_ACT_CONNECT && wcscmp(p.label, L"连接蓝牙手机") == 0
          && p.enabled && !p.blocked && p.guard[0] == 0,
          "bluetooth ready + driver ready: connect enabled with method label");

    in.driver_state = DRV_NOT_INSTALLED;
    ui_primary_view_full(&in, &v, NULL, &bt, &us, &p);
    check(!p.enabled && p.blocked && has(p.guard, L"驱动"),
          "bluetooth: driver guard still gates connect");
    in.driver_state = DRV_READY;

    bt.ready = 0;
    wcscpy(bt.guard, L"还没有已配对的手机；先在 Windows 设置里配对。");
    ui_primary_view_full(&in, &v, NULL, &bt, &us, &p);
    check(!p.enabled && p.blocked && has(p.guard, L"配对") && p.focus_field == UI_FIELD_NONE,
          "bluetooth unpaired: blocked, guard points at Windows settings pairing");

    wcscpy(bt.guard, L"手动蓝牙地址要填对：手动地址要 12 位十六进制字符，例如 AA:BB:CC:DD:EE:FF。");
    bt.focus_manual = 1;
    ui_primary_view_full(&in, &v, NULL, &bt, &us, &p);
    check(!p.enabled && p.blocked && has(p.guard, L"手动蓝牙地址")
          && p.focus_field == UI_FIELD_BT_MANUAL,
          "bluetooth manual error: blocked and focus targets manual field");

    in.has_error = 1;
    bt.ready = 1;
    bt.focus_manual = 0;
    bt.guard[0] = 0;
    ui_primary_view_full(&in, &v, NULL, &bt, &us, &p);
    check(p.action == UI_ACT_RETRY && wcscmp(p.label, L"重新连接") == 0 && p.enabled,
          "bluetooth error + ready: primary is enabled 重新连接");
    in.has_error = 0;

    in.transport = TRANSPORT_MODE_USB;
    ui_primary_view_full(&in, &v, NULL, &bt, &us, &p);
    check(p.action == UI_ACT_CONNECT && wcscmp(p.label, L"连接 USB 手机") == 0
          && p.enabled && !p.blocked && p.guard[0] == 0,
          "usb ready + driver ready: connect enabled with method label");

    us.ready = 0;
    us.state = UI_USB_MULTI;
    wcscpy(us.guard, L"检测到多台手机，先选一台。");
    ui_primary_view_full(&in, &v, NULL, &bt, &us, &p);
    check(!p.enabled && p.blocked && has(p.guard, L"先选一台")
          && p.focus_field == UI_FIELD_USB_DEVICE,
          "usb multiple without selection: blocked and focus targets device list");

    us.state = UI_USB_NO_ADB;
    wcscpy(us.guard, L"电脑上还没有 ADB；USB 连接需要它。");
    ui_primary_view_full(&in, &v, NULL, &bt, &us, &p);
    check(!p.enabled && p.blocked && has(p.guard, L"ADB"),
          "usb missing ADB: blocked with ADB reason");
    us.state = UI_USB_UNAUTHORIZED;
    wcscpy(us.guard, L"手机还没有允许这台电脑的 USB 调试。");
    ui_primary_view_full(&in, &v, NULL, &bt, &us, &p);
    check(!p.enabled && p.blocked && has(p.guard, L"允许"), "usb unauthorized: blocked with reason");
    us.state = UI_USB_NO_DEVICE;
    wcscpy(us.guard, L"没有发现开启 USB 调试的手机。");
    ui_primary_view_full(&in, &v, NULL, &bt, &us, &p);
    check(!p.enabled && p.blocked && has(p.guard, L"没有发现"), "usb no device: blocked with reason");
    us.state = UI_USB_CHECKING;
    wcscpy(us.guard, L"正在检查 USB 设备，稍等。");
    ui_primary_view_full(&in, &v, NULL, &bt, &us, &p);
    check(!p.enabled && p.blocked && has(p.guard, L"正在检查"), "usb checking: connect blocked while probing");

    /* 运行态：蓝牙 / USB 的取消、断开与 Wi-Fi 同一套派生。 */
    in = base_input();
    in.transport = TRANSPORT_MODE_BLUETOOTH;
    in.running = 1;
    in.engine_state = ST_CONNECTING;
    ui_primary_view_full(&in, &v, NULL, &bt, &us, &p);
    check(p.action == UI_ACT_CANCEL && wcscmp(p.label, L"取消连接") == 0 && p.enabled,
          "bluetooth connecting: primary is 取消连接");
    in.engine_state = ST_STREAMING;
    in.frames = 3;
    ui_primary_view_full(&in, &v, NULL, &bt, &us, &p);
    check(p.action == UI_ACT_DISCONNECT && wcscmp(p.label, L"断开连接") == 0 && p.enabled,
          "bluetooth connected: primary is 断开连接");

    in = base_input();
    in.transport = TRANSPORT_MODE_USB;
    in.running = 1;
    in.engine_state = ST_HANDSHAKE;
    ui_primary_view_full(&in, &v, NULL, &bt, &us, &p);
    check(p.action == UI_ACT_CANCEL && wcscmp(p.label, L"取消连接") == 0 && p.enabled,
          "usb handshake: primary is 取消连接");
    in.engine_state = ST_STREAMING;
    in.frames = 1;
    ui_primary_view_full(&in, &v, NULL, &bt, &us, &p);
    check(p.action == UI_ACT_DISCONNECT && wcscmp(p.label, L"断开连接") == 0 && p.enabled,
          "usb connected: primary is 断开连接");
}

/* ---------------------------------------------------------------- 蓝牙 / USB 接力句与错误 */
static void test_bt_usb_relay_error(void)
{
    UiStateInput in = base_input();
    UiRelayView r;
    UiErrorView e;

    in.transport = TRANSPORT_MODE_BLUETOOTH;
    ui_relay_view(&in, &r);
    check(ui_main_state(&in) == UI_MAIN_IDLE && wcscmp(r.tag, L"等手机先开始") == 0
          && wcscmp(r.title, L"手机先开始，电脑再连接。") == 0 && wcscmp(r.turn, L"手机") == 0
          && has(r.next, L"蓝牙") && has(r.next, L"开始采集"),
          "bluetooth idle: relay uses the shared phone-first sentence and BT next step");

    in.transport = TRANSPORT_MODE_USB;
    ui_relay_view(&in, &r);
    check(wcscmp(r.title, L"手机先开始，电脑再连接。") == 0 && wcscmp(r.turn, L"手机") == 0
          && has(r.next, L"USB 调试") && has(r.next, L"开始采集") && has(r.next, L"授权"),
          "usb idle: relay next step mentions USB debugging and authorization");

    in = base_input();
    in.transport = TRANSPORT_MODE_BLUETOOTH;
    in.running = 1;
    in.engine_state = ST_CONNECTING;
    ui_relay_view(&in, &r);
    check(ui_main_state(&in) == UI_MAIN_CONNECTING && wcscmp(r.tag, L"正在连接") == 0
          && wcscmp(r.title, L"正在连接蓝牙手机…") == 0
          && has(r.next, L"蓝牙") && wcscmp(r.turn, L"电脑") == 0,
          "bluetooth connecting: relay says it is connecting the BT phone");

    in = base_input();
    in.transport = TRANSPORT_MODE_USB;
    in.running = 1;
    in.engine_state = ST_CONNECTING;
    ui_relay_view(&in, &r);
    check(wcscmp(r.title, L"正在通过 USB 找手机…") == 0
          && has(r.next, L"ADB") && has(r.next, L"USB 调试"),
          "usb connecting: relay says it is finding the USB phone through ADB");

    /* 错误下一步按当前方式给出，不把 Wi-Fi 的「地址」套到蓝牙 / USB 上。 */
    in = base_input();
    in.transport = TRANSPORT_MODE_BLUETOOTH;
    in.has_error = 1;
    ui_relay_view(&in, &r);
    check(ui_main_state(&in) == UI_MAIN_ERROR && has(r.next, L"设置") && has(r.next, L"配对")
          && has(r.next, L"重新连接") && !has(r.next, L"地址"),
          "bluetooth error: relay next step points at system settings pairing, not an address");
    in = base_input();
    in.transport = TRANSPORT_MODE_USB;
    in.has_error = 1;
    ui_relay_view(&in, &r);
    check(has(r.next, L"USB 调试") && has(r.next, L"重新连接") && !has(r.next, L"地址"),
          "usb error: relay next step points at USB debugging, not an address");

    /* 就地错误块：事实 / 原因 / 下一步；不带原始错误码或协议字段。 */
    in = base_input();
    ui_error_view(&in, &e);
    check(has(e.fact, L"没有建立") && has(e.cause, L"手机") && has(e.next, L"重新连接"),
          "error view wifi: fact / cause / retry next step");
    in.transport = TRANSPORT_MODE_BLUETOOTH;
    ui_error_view(&in, &e);
    check(has(e.fact, L"蓝牙") && has(e.cause, L"配对") && has(e.next, L"设置"),
          "error view bluetooth: fact / pairing cause / settings next step");
    in.transport = TRANSPORT_MODE_USB;
    ui_error_view(&in, &e);
    check(has(e.fact, L"USB") && has(e.cause, L"USB 调试") && has(e.next, L"允许"),
          "error view usb: fact / cable-or-debug cause / authorization next step");
    {
        static const wchar_t *raw[] = { L"WSA", L"TIMEOUT", L"ADB未就绪", L"错误码", L"error", L"http", L"端口" };
        int t, k, clean = 1;
        for (t = TRANSPORT_MODE_WIFI; t <= TRANSPORT_MODE_USB; t++) {
            in = base_input();
            in.transport = t;
            ui_error_view(&in, &e);
            for (k = 0; k < (int)(sizeof(raw) / sizeof(raw[0])); k++) {
                if (has(e.fact, raw[k]) || has(e.cause, raw[k]) || has(e.next, raw[k])) clean = 0;
            }
        }
        check(clean, "error view: main copy never carries raw error codes, HTTP or port fields");
    }
}

/* ---------------------------------------------------------------- 只读摘要行 */
static void test_lock_summary(void)
{
    UiStateInput in = base_input();
    UiWifiForm f = valid_form();
    UiWifiValidation v;
    UiBluetoothView bt;
    UiUsbView us;
    UiSummaryRow rows[8];
    int n, i;

    validate(f, &v);
    memset(&bt, 0, sizeof(bt));
    memset(&us, 0, sizeof(us));
    n = ui_lock_summary_rows(&in, &v, &bt, &us, rows, 8);
    check(n == 4 && wcscmp(rows[0].label, L"手机地址") == 0
          && wcscmp(rows[0].value, L"192.168.1.24") == 0
          && wcscmp(rows[1].label, L"控制端口") == 0 && wcscmp(rows[1].value, L"8125") == 0
          && wcscmp(rows[2].label, L"媒体端口") == 0 && wcscmp(rows[2].value, L"自动随机") == 0
          && wcscmp(rows[3].label, L"采样率 · 缓冲") == 0
          && wcscmp(rows[3].value, L"48 kHz · 60 ms") == 0,
          "summary wifi: four rows keep address / port / media / rate-buffer");

    f = valid_form();
    wcscpy(f.media, L"5004");
    f.rate = 16000;
    f.buffer_ms = 120;
    validate(f, &v);
    n = ui_lock_summary_rows(&in, &v, &bt, &us, rows, 8);
    check(n == 4 && wcscmp(rows[2].value, L"5004") == 0
          && wcscmp(rows[3].value, L"16 kHz · 120 ms") == 0,
          "summary wifi: fixed media port and 16 kHz / 120 ms are reflected");

    in.transport = TRANSPORT_MODE_BLUETOOTH;
    wcscpy(bt.target, L"书桌上的手机");
    n = ui_lock_summary_rows(&in, &v, &bt, &us, rows, 8);
    check(n == 1 && wcscmp(rows[0].label, L"已配对手机") == 0
          && wcscmp(rows[0].value, L"书桌上的手机") == 0,
          "summary bluetooth: only the paired device name is shown");
    wcscpy(bt.target, L"AABBCCDDEEFF");
    bt.manual = 1;
    n = ui_lock_summary_rows(&in, &v, &bt, &us, rows, 8);
    check(n == 1 && wcscmp(rows[0].label, L"手动蓝牙地址") == 0
          && wcscmp(rows[0].value, L"AABBCCDDEEFF") == 0
          && !has(rows[0].value, L"端口"),
          "summary bluetooth: no port or address row leaks into the paired-device summary");
    bt.manual = 0;

    in.transport = TRANSPORT_MODE_USB;
    us.ready = 1;
    wcscpy(us.selected_serial, L"TESTUSB");
    n = ui_lock_summary_rows(&in, &v, &bt, &us, rows, 8);
    check(n == 1 && wcscmp(rows[0].label, L"USB 手机") == 0
          && wcscmp(rows[0].value, L"TESTUSB") == 0,
          "summary usb: only the chosen serial is shown");
    {
        int no_port = 1;
        for (i = 0; i < n; i++)
            if (has(rows[i].label, L"端口") || has(rows[i].value, L"端口")) no_port = 0;
        check(no_port, "summary usb: USB never shows a port field");
    }
    check(ui_lock_summary_rows(&in, &v, &bt, &us, rows, 0) == 0,
          "summary: zero-capacity caller gets zero rows");
}

/* ---------------------------------------------------------------- Wi-Fi 校验 */

static void test_bt_address(void)
{
    wchar_t norm[16], err[128];
    int ok;

    ui_bt_address_validate(L"AABBCCDDEEFF", norm, 16, err, 128, &ok);
    check(ok && wcscmp(norm, L"AABBCCDDEEFF") == 0 && err[0] == 0,
          "bluetooth: plain 12 hex digits accepted as-is");
    ui_bt_address_validate(L"aa:bb:cc:dd:ee:ff", norm, 16, err, 128, &ok);
    check(ok && wcscmp(norm, L"AABBCCDDEEFF") == 0 && err[0] == 0,
          "bluetooth: colon-separated address is accepted and normalized upper-case");
    ui_bt_address_validate(L" AA-BB CC:DD-EE FF ", norm, 16, err, 128, &ok);
    check(ok && wcscmp(norm, L"AABBCCDDEEFF") == 0,
          "bluetooth: mixed separators and outer spaces are accepted");

    ui_bt_address_validate(L"", norm, 16, err, 128, &ok);
    check(!ok && err[0] != 0 && has(err, L"12") && has(err, L"蓝牙地址"),
          "bluetooth: empty manual address rejected with inline error");
    ui_bt_address_validate(L"   ", norm, 16, err, 128, &ok);
    check(!ok && err[0] != 0, "bluetooth: whitespace-only manual address rejected");
    ui_bt_address_validate(L"AABBCCDDEEF", norm, 16, err, 128, &ok);
    check(!ok && has(err, L"12") && has(err, L"十六进制"),
          "bluetooth: 11-digit address rejected and explains 12 hex digits");
    ui_bt_address_validate(L"AABBCCDDEEFFF", norm, 16, err, 128, &ok);
    check(!ok && err[0] != 0, "bluetooth: 13-digit address rejected");
    ui_bt_address_validate(L"AABBCCDDEEFZ", norm, 16, err, 128, &ok);
    check(!ok && err[0] != 0, "bluetooth: non-hex digit rejected");
    ui_bt_address_validate(L"::::", norm, 16, err, 128, &ok);
    check(!ok && err[0] != 0, "bluetooth: separators alone do not form an address");
    ui_bt_address_validate(L"0xAABBCCDDEEFF", norm, 16, err, 128, &ok);
    check(!ok && err[0] != 0, "bluetooth: 0x prefix is not accepted as a manual address");
    ui_bt_address_validate(L"AA:BB:CC:DD:EE:FF", norm, 16, err, 128, &ok);
    check(ok && wcscmp(norm, L"AABBCCDDEEFF") == 0,
          "bluetooth: canonical colon form example from the UI is accepted");
}

/* ---------------------------------------------------------------- 蓝牙字段派生 */
static void test_bluetooth_view(void)
{
    UiBtDevice devs[2];
    UiBluetoothForm f;
    UiBluetoothView v;

    memset(devs, 0, sizeof(devs));
    wcscpy(devs[0].name, L"书桌上的手机");
    wcscpy(devs[0].address, L"AABBCCDDEE01");
    wcscpy(devs[1].name, L"会议室的手机");
    wcscpy(devs[1].address, L"AABBCCDDEE02");

    memset(&f, 0, sizeof(f));
    ui_bluetooth_view(&f, &v);
    check(!v.ready && has(v.guard, L"还没有已配对") && has(v.guard, L"设置") && has(v.guard, L"配对"),
          "bluetooth: no paired devices -> guard points to Windows settings pairing");
    check(v.manual_error[0] == 0 && v.endpoint[0] == 0 && v.target[0] == 0,
          "bluetooth: unpaired idle has no error, endpoint or target");

    f.devices = devs;
    f.count = 2;
    wcscpy(f.selected, L"AABBCCDDEE02");
    ui_bluetooth_view(&f, &v);
    check(v.ready && v.guard[0] == 0 && wcscmp(v.target, L"会议室的手机") == 0
          && strcmp(v.endpoint, "AABBCCDDEE02") == 0 && !v.focus_manual,
          "bluetooth: selected paired device is ready with its name and address");

    f.selected[0] = 0;
    ui_bluetooth_view(&f, &v);
    check(!v.ready && has(v.guard, L"先选一台已配对"),
          "bluetooth: paired devices but none selected -> asks to choose");
    wcscpy(f.selected, L"112233445566");
    ui_bluetooth_view(&f, &v);
    check(!v.ready && v.guard[0] != 0 && v.endpoint[0] == 0,
          "bluetooth: selection absent from the paired list is refused");

    /* 手动地址：只在高级开关打开时生效，也不要求先有已配对设备。 */
    memset(&f, 0, sizeof(f));
    f.manual = 1;
    wcscpy(f.manual_text, L"aa:bb:cc:dd:ee:ff");
    ui_bluetooth_view(&f, &v);
    check(v.ready && v.manual_ok && wcscmp(v.manual_normalized, L"AABBCCDDEEFF") == 0
          && strcmp(v.endpoint, "AABBCCDDEEFF") == 0 && v.manual_error[0] == 0
          && wcscmp(v.target, L"AABBCCDDEEFF") == 0,
          "bluetooth: valid manual address works without paired devices");

    wcscpy(f.manual_text, L"XYZ");
    ui_bluetooth_view(&f, &v);
    check(!v.ready && v.manual_error[0] != 0 && v.focus_manual
          && has(v.guard, L"手动蓝牙地址") && has(v.guard, L"填对"),
          "bluetooth: invalid manual address blocks with inline error and focus target");

    /* 非手动时，高级里残留的非法文本不得出现或拦住已配对选择。 */
    memset(&f, 0, sizeof(f));
    f.devices = devs;
    f.count = 2;
    wcscpy(f.selected, L"AABBCCDDEE01");
    f.manual = 0;
    wcscpy(f.manual_text, L"not-an-address");
    ui_bluetooth_view(&f, &v);
    check(v.ready && v.guard[0] == 0 && v.manual_error[0] == 0 && !v.focus_manual,
          "bluetooth: stale manual text is ignored while paired-device mode is active");

    devs[0].name[0] = 0;
    ui_bluetooth_view(&f, &v);
    check(v.ready && wcscmp(v.target, L"AABBCCDDEE01") == 0,
          "bluetooth: empty device name falls back to its address");
}

/* ---------------------------------------------------------------- USB 状态派生 */
static void test_usb_view(void)
{
    UiUsbProbe p;
    UiUsbForm f;
    UiUsbView v;

    memset(&p, 0, sizeof(p));
    memset(&f, 0, sizeof(f));
    f.probe = NULL;
    ui_usb_view(&f, &v);
    check(!v.ready && v.state == UI_USB_UNCHECKED && v.guard[0] != 0,
          "usb: no probe yet -> unchecked and blocked");

    f.probe = &p;
    p.checking = 1;
    ui_usb_view(&f, &v);
    check(!v.ready && v.state == UI_USB_CHECKING && has(v.guard, L"正在检查")
          && has(v.title, L"正在检查"),
          "usb: checking blocks connect and says it is checking");

    p.checking = 0;
    p.adb_available = 0;
    ui_usb_view(&f, &v);
    check(!v.ready && v.state == UI_USB_NO_ADB && has(v.guard, L"ADB")
          && has(v.title, L"还没有 ADB") && has(v.detail, L"Platform-Tools")
          && has(v.detail, L"adb.exe") && v.detail[0] != 0,
          "usb: missing ADB has its own explanation and next step");
    check(has(v.detail, L"可能") && has(v.detail, L"先") && has(v.detail, L"重新检查"),
          "usb missing ADB: detail names a likely cause and the next concrete action");

    memset(&p, 0, sizeof(p));
    p.adb_available = 1;
    p.saw_unauthorized = 1;
    ui_usb_view(&f, &v);
    check(!v.ready && v.state == UI_USB_UNAUTHORIZED && has(v.title, L"还没有允许")
          && has(v.detail, L"允许 USB 调试") && has(v.detail, L"解锁"),
          "usb: unauthorized device has its own explanation and next step");
    check(has(v.detail, L"可能") && has(v.detail, L"再点") && has(v.detail, L"重新检查"),
          "usb unauthorized: detail names a likely cause and the next concrete action");

    p.saw_unauthorized = 0;
    ui_usb_view(&f, &v);
    check(!v.ready && v.state == UI_USB_NO_DEVICE && has(v.title, L"没有发现")
          && has(v.detail, L"USB 调试") && has(v.detail, L"数据线"),
          "usb: no device has its own explanation and next step");
    check(has(v.detail, L"可能") && has(v.detail, L"先") && has(v.detail, L"开发者选项"),
          "usb no device: detail names a likely cause and the next concrete action");

    /* 单台：自动选中，不需要用户再选。 */
    memset(&p, 0, sizeof(p));
    p.adb_available = 1;
    p.count = 1;
    wcscpy(p.serials[0], L"TESTUSB");
    f.selected[0] = 0;
    ui_usb_view(&f, &v);
    check(v.ready && v.state == UI_USB_ONE && v.guard[0] == 0
          && wcscmp(v.selected_serial, L"TESTUSB") == 0
          && has(v.detail, L"TESTUSB") && has(v.title, L"已找到 1 台"),
          "usb: single authorized device is auto-selected and ready");

    /* 多台：必须选中列表里的序列号。 */
    p.count = 2;
    wcscpy(p.serials[1], L"SER-B");
    f.selected[0] = 0;
    ui_usb_view(&f, &v);
    check(!v.ready && v.state == UI_USB_MULTI && has(v.guard, L"先选一台"),
          "usb: multiple devices without a selection -> asks to choose serial");
    wcscpy(f.selected, L"SER-B");
    ui_usb_view(&f, &v);
    check(v.ready && v.state == UI_USB_MULTI && v.guard[0] == 0
          && wcscmp(v.selected_serial, L"SER-B") == 0,
          "usb: selected serial from the list is used for connect");
    wcscpy(f.selected, L"SER-OLD");
    ui_usb_view(&f, &v);
    check(!v.ready && v.guard[0] != 0 && v.selected_serial[0] == 0,
          "usb: stale serial selection is refused");

    /* 多于容量时只按前 UI_USB_MAX_DEVICES 台处理，不越界。 */
    p.count = 999;
    wcscpy(f.selected, L"NO-SUCH");
    ui_usb_view(&f, &v);
    check(!v.ready && v.state == UI_USB_MULTI && v.guard[0] != 0,
          "usb: oversized probe result is clamped and cannot fake readiness");
}

/* ---------------------------------------------------------------- 07 记忆 */
static void test_prefs(void)
{
    Prefs p, q;
    wchar_t buf[4096];
    wchar_t path[MAX_PATH];
    wchar_t old_env[MAX_PATH];
    DWORD old_len;

    prefs_defaults(&p);
    check(p.auto_reconnect == 0 && p.auto_connect_start == 0,
          "prefs: both automatic options default off");
    check(p.last_transport == TRANSPORT_MODE_WIFI, "prefs: default method is Wi-Fi");
    check(p.wifi_host[0] == 0 && wcscmp(p.wifi_port, L"8125") == 0,
          "prefs: first run has no remembered address or device");
    check(p.gain_db10 == 0 && p.gain_ext == 0 && p.monitor_volume == 70,
          "prefs: default gain is 0 dB and monitor volume is 70%");

    p.auto_reconnect = 1;
    p.auto_connect_start = 1;
    p.last_transport = TRANSPORT_MODE_DIRECT;
    wcscpy(p.wifi_host, L"192.168.7.42");
    wcscpy(p.wifi_port, L"8325");
    wcscpy(p.direct_group, L"DIRECT-4X-测试");
    wcscpy(p.bt_addr, L"AABBCCDDEEFF");
    wcscpy(p.bt_name, L"Pixel 9");
    wcscpy(p.usb_serial, L"R58M1234ABC");
    p.gain_db10 = 95;
    p.gain_ext = 1;
    p.monitor_volume = 55;
    check(prefs_serialize(&p, buf, 4096) > 0, "prefs: serialize produces text");
    check(has(buf, L"auto_reconnect=1") && has(buf, L"auto_connect_start=1")
          && has(buf, L"last_transport=1") && has(buf, L"wifi_host=192.168.7.42")
          && has(buf, L"wifi_port=8325") && has(buf, L"direct_group=DIRECT-4X-测试")
          && has(buf, L"bt_addr=AABBCCDDEEFF") && has(buf, L"bt_name=Pixel 9")
          && has(buf, L"usb_serial=R58M1234ABC")
          && has(buf, L"gain_db10=95") && has(buf, L"gain_ext=1")
          && has(buf, L"monitor_volume=55"),
          "prefs: serialize contains every remembered field");
    check(!has(buf, L"pass") && !has(buf, L"mute") && !has(buf, L"monitor_on")
          && !has(buf, L"running") && !has(buf, L"connected"),
          "prefs: serialize stores no passphrase and no session state keys");

    memset(&q, 0xCC, sizeof(q));
    prefs_parse(buf, &q);
    check(q.auto_reconnect == 1 && q.auto_connect_start == 1
          && q.last_transport == TRANSPORT_MODE_DIRECT
          && wcscmp(q.wifi_host, L"192.168.7.42") == 0
          && wcscmp(q.wifi_port, L"8325") == 0
          && wcscmp(q.direct_group, L"DIRECT-4X-测试") == 0
          && wcscmp(q.bt_addr, L"AABBCCDDEEFF") == 0
          && wcscmp(q.bt_name, L"Pixel 9") == 0
          && wcscmp(q.usb_serial, L"R58M1234ABC") == 0
          && q.gain_db10 == 95 && q.gain_ext == 1 && q.monitor_volume == 55,
          "prefs: parse restores every remembered field");

    prefs_parse(L"auto_reconnect=0\nlast_transport=3\nmonitor_on=1\nmute=1\n"
                L"running=1\nconnected=1\npassphrase=Secret123\nwifi_host=10.0.0.5\n",
                &q);
    check(q.auto_reconnect == 0 && q.last_transport == TRANSPORT_MODE_USB
          && wcscmp(q.wifi_host, L"10.0.0.5") == 0,
          "prefs: unknown session keys are ignored");
    check(!has(buf, L"Secret123") && !has(buf, L"passphrase"),
          "prefs: tampered passphrase text is never parsed or re-serialized");

    prefs_parse(L"last_transport=99\ngain_db10=9999\nmonitor_volume=-5\n"
                L"auto_reconnect=7\ngain_ext=1\n", &q);
    check(q.last_transport == TRANSPORT_MODE_WIFI, "prefs: invalid method falls back to Wi-Fi");
    check(q.gain_db10 == GAIN_DB10_MAX_EXT, "prefs: gain clamps to extended maximum");
    check(q.monitor_volume == 0, "prefs: monitor volume clamps to 0..100");
    check(q.auto_reconnect == 1, "prefs: boolean flags normalize to 0/1");
    check(q.gain_ext == 1, "prefs: positive gain_ext normalizes to 1");
    prefs_parse(L"gain_ext=-2\n", &q);
    check(q.gain_ext == 0, "prefs: negative gain_ext normalizes to 0");

    q.auto_reconnect = 1;
    q.auto_connect_start = 1;
    q.last_transport = TRANSPORT_MODE_BLUETOOTH;
    wcscpy(q.wifi_host, L"192.168.1.9");
    wcscpy(q.direct_group, L"GROUP-KEEP?");
    wcscpy(q.bt_addr, L"AABBCCDDEEFF");
    wcscpy(q.bt_name, L"Pixel 9");
    wcscpy(q.usb_serial, L"R58M1234ABC");
    q.gain_db10 = 30;
    q.gain_ext = 1;
    q.monitor_volume = 12;
    prefs_clear_remembered(&q);
    check(q.auto_reconnect == 1 && q.auto_connect_start == 1,
          "prefs: clearing memory leaves the two independent automatic switches alone");
    check(q.last_transport == TRANSPORT_MODE_WIFI && q.wifi_host[0] == 0
          && q.direct_group[0] == 0 && q.bt_addr[0] == 0 && q.bt_name[0] == 0
          && q.usb_serial[0] == 0
          && q.gain_db10 == 0 && q.gain_ext == 0 && q.monitor_volume == 70,
          "prefs: clearing memory resets remembered method, address/device hints, gain and monitor volume");

    GetTempPathW(MAX_PATH, path);
    wcscat(path, L"miclink_prefs_ticket07_test.txt");
    DeleteFileW(path);
    check(prefs_load(path, &q) == 0 && q.auto_reconnect == 0
          && q.monitor_volume == 70,
          "prefs: missing file loads defaults without inventing remembered values");
    check(prefs_save(path, &p) != 0, "prefs: save writes the preferences file");
    memset(&q, 0, sizeof(q));
    check(prefs_load(path, &q) == 1, "prefs: load reads the saved preferences file");
    check(q.auto_reconnect == 1 && q.auto_connect_start == 1
          && q.last_transport == TRANSPORT_MODE_DIRECT
          && wcscmp(q.wifi_host, L"192.168.7.42") == 0
          && wcscmp(q.direct_group, L"DIRECT-4X-测试") == 0
          && wcscmp(q.bt_name, L"Pixel 9") == 0
          && wcscmp(q.usb_serial, L"R58M1234ABC") == 0
          && q.gain_db10 == 95 && q.gain_ext == 1 && q.monitor_volume == 55,
          "prefs: file round-trips all remembered fields");
    DeleteFileW(path);

    old_len = GetEnvironmentVariableW(L"MICLINK_PREFS_PATH", old_env, MAX_PATH);
    SetEnvironmentVariableW(L"MICLINK_PREFS_PATH", L"C:\\Temp\\miclink-prefs-x.txt");
    {
        wchar_t dp[512];
        prefs_default_path(dp, 512);
        check(wcscmp(dp, L"C:\\Temp\\miclink-prefs-x.txt") == 0,
              "prefs: MICLINK_PREFS_PATH override is honored");
    }
    if (old_len > 0 && old_len < MAX_PATH) SetEnvironmentVariableW(L"MICLINK_PREFS_PATH", old_env);
    else SetEnvironmentVariableW(L"MICLINK_PREFS_PATH", NULL);
}

/* ------------------------------------------------------- 07 自动重连状态机 */
static void test_auto_reconnect(void)
{
    AutoReconnect ar;

    check(ar_backoff_ms(1) == 1600 && ar_backoff_ms(2) == 2400
          && ar_backoff_ms(3) == 3600 && ar_backoff_ms(0) == 0
          && ar_backoff_ms(4) == 0,
          "reconnect: backoff is 1.6s, 2.4s, 3.6s for attempts 1..3 only");

    ar_init(&ar, 0);
    check(!ar_is_active(&ar), "reconnect: default is not active");
    check(ar_on_session_end(&ar, AR_END_UNEXPECTED, 1, 1000) == 0 && !ar_is_active(&ar),
          "reconnect: default-off never starts after an unexpected drop");
    check(ar_poll(&ar, 999999) == 0, "reconnect: default-off never becomes due");

    ar_init(&ar, 1);
    check(ar_on_session_end(&ar, AR_END_MANUAL, 1, 1000) == 0 && !ar_is_active(&ar),
          "reconnect: a manual disconnect never triggers automatic reconnect");
    check(ar_poll(&ar, 999999) == 0, "reconnect: manual disconnect leaves no pending attempt");
    check(ar_on_session_end(&ar, AR_END_UNEXPECTED, 0, 1000) == 0 && !ar_is_active(&ar),
          "reconnect: an initial connection failure is not an unexpected drop");
    check(ar_on_session_end(&ar, AR_END_CONNECT_FAILED, 1, 1000) == 0 && !ar_is_active(&ar),
          "reconnect: connect-failed ends without automatic retry");
    check(ar_on_session_end(&ar, AR_END_STARTUP_FAILED, 1, 1000) == 0 && !ar_is_active(&ar),
          "reconnect: a failed startup auto-connect is not retried by auto-reconnect");

    check(ar_on_session_end(&ar, AR_END_UNEXPECTED, 1, 1000) == 1, "reconnect: unexpected drop starts the cycle");
    check(ar.state == AR_ST_WAITING && ar.attempt == 1 && ar.wait_ms == 1600,
          "reconnect: first wait is 1.6s before attempt 1");
    check(ar_remaining_ms(&ar, 1000) == 1600 && ar_remaining_ms(&ar, 1500) == 1100
          && ar_remaining_ms(&ar, 2599) == 1,
          "reconnect: countdown reports remaining milliseconds");
    check(ar_poll(&ar, 2599) == 0, "reconnect: attempt 1 is not due before 1.6s elapsed");
    check(ar_poll(&ar, 2600) == 1 && ar.state == AR_ST_TRYING && ar.attempt == 1,
          "reconnect: attempt 1 starts when 1.6s elapsed");
    check(ar_poll(&ar, 4000) == 0, "reconnect: poll during trying does not start another attempt");
    check(ar_attempt_failed(&ar, 2700) == 1, "reconnect: failed attempt 1 schedules attempt 2");
    check(ar.state == AR_ST_WAITING && ar.attempt == 2 && ar.wait_ms == 2400
          && ar_remaining_ms(&ar, 2700) == 2400,
          "reconnect: second wait is 2.4s");
    check(ar_poll(&ar, 5099) == 0 && ar_poll(&ar, 5100) == 1 && ar.state == AR_ST_TRYING,
          "reconnect: attempt 2 starts when 2.4s elapsed");
    check(ar_attempt_failed(&ar, 5200) == 1, "reconnect: failed attempt 2 schedules attempt 3");
    check(ar.state == AR_ST_WAITING && ar.attempt == 3 && ar.wait_ms == 3600
          && ar_remaining_ms(&ar, 5200) == 3600,
          "reconnect: third wait is 3.6s");
    check(ar_poll(&ar, 8799) == 0 && ar_poll(&ar, 8800) == 1 && ar.state == AR_ST_TRYING,
          "reconnect: attempt 3 starts when 3.6s elapsed");
    check(ar_attempt_failed(&ar, 9000) == 0, "reconnect: failed attempt 3 stops the cycle");
    check(ar.state == AR_ST_EXHAUSTED && !ar_is_active(&ar) && ar_remaining_ms(&ar, 9000) == 0,
          "reconnect: after 3 failures it is exhausted and inactive");
    check(ar_poll(&ar, 9999999) == 0, "reconnect: exhausted state never schedules a 4th attempt");

    ar_reset_outcome(&ar);
    check(ar.state == AR_ST_IDLE && ar.enabled == 1 && ar.attempt == 0,
          "reconnect: manual retry clears the terminal state but keeps the setting");
    check(ar_on_session_end(&ar, AR_END_UNEXPECTED, 1, 100000) == 1 && ar.attempt == 1,
          "reconnect: a later unexpected drop starts again from attempt 1");
    check(ar_poll(&ar, 101600) == 1, "reconnect: restarted cycle attempts again");
    ar_attempt_succeeded(&ar);
    check(ar.state == AR_ST_IDLE && !ar_is_active(&ar) && ar.enabled == 1 && ar.attempt == 0,
          "reconnect: a successful attempt returns to idle and stays enabled");
    check(ar_attempt_failed(&ar, 101700) == 0 && ar.state == AR_ST_IDLE,
          "reconnect: a late failure after success does not schedule another attempt");

    ar_init(&ar, 1);
    check(ar_on_session_end(&ar, AR_END_UNEXPECTED, 1, 1000) == 1, "reconnect: wait started for cancel");
    check(ar_cancel(&ar, AR_CANCEL_USER) == 1 && ar.state == AR_ST_CANCELED && !ar_is_active(&ar),
          "reconnect: user can cancel while waiting");
    check(ar_poll(&ar, 999999) == 0, "reconnect: canceled while waiting never attempts");
    check(ar_cancel(&ar, AR_CANCEL_USER) == 0, "reconnect: cancel is idempotent");

    ar_init(&ar, 1);
    ar_on_session_end(&ar, AR_END_UNEXPECTED, 1, 1000);
    check(ar_poll(&ar, 2600) == 1 && ar.state == AR_ST_TRYING, "reconnect: trying state for cancel test");
    check(ar_cancel(&ar, AR_CANCEL_USER) == 1 && ar.state == AR_ST_CANCELED && !ar_is_active(&ar),
          "reconnect: user can cancel while an attempt is in progress");
    check(ar_attempt_failed(&ar, 2700) == 0 && ar.state == AR_ST_CANCELED,
          "reconnect: a canceled in-flight attempt does not schedule another");

    ar_init(&ar, 1);
    ar_on_session_end(&ar, AR_END_UNEXPECTED, 1, 1000);
    check(ar_set_enabled(&ar, 0, 1300) == 1 && ar.state == AR_ST_DISABLED && !ar_is_active(&ar),
          "reconnect: turning the setting off while waiting stops immediately");
    check(ar_poll(&ar, 999999) == 0, "reconnect: disabled setting cancels the pending wait");
    check(ar_set_enabled(&ar, 1, 5000) == 0 && ar_poll(&ar, 999999) == 0,
          "reconnect: re-enabling the setting does not silently resume the old cycle");

    ar_init(&ar, 1);
    ar_on_session_end(&ar, AR_END_UNEXPECTED, 1, 1000);
    ar_poll(&ar, 2600);
    check(ar_set_enabled(&ar, 0, 2700) == 1 && ar.state == AR_ST_DISABLED && !ar_is_active(&ar),
          "reconnect: turning the setting off while trying cancels");
    check(ar_attempt_failed(&ar, 2800) == 0 && ar.state == AR_ST_DISABLED,
          "reconnect: disabled in-flight attempt failure does not continue");

    ar_init(&ar, 1);
    ar_on_session_end(&ar, AR_END_UNEXPECTED, 1, 1000);
    check(ar_on_session_end(&ar, AR_END_MANUAL, 1, 1400) == 0 && !ar_is_active(&ar)
          && ar.state == AR_ST_CANCELED,
          "reconnect: a manual stop during a retry cycle cancels it");
}

/* -------------------------------------------------- 07 启动时自动连接一次 */
static void test_startup_auto_connect(void)
{
    Prefs p;
    StartupPlan plan;
    StartupOnce once;

    prefs_defaults(&p);
    wcscpy(p.wifi_host, L"192.168.1.24");
    wcscpy(p.wifi_port, L"8125");
    plan = startup_plan(&p, 0);
    check(plan.kind == STARTUP_PLAN_OFF && !plan.should_attempt,
          "startup: auto-connect is off by default even with a remembered address");

    p.auto_connect_start = 1;
    p.wifi_host[0] = 0;
    plan = startup_plan(&p, 0);
    check(!plan.should_attempt && (plan.kind == STARTUP_PLAN_NO_TARGET
          || plan.kind == STARTUP_PLAN_INVALID_WIFI),
          "startup: enabled with no remembered Wi-Fi address does not attempt");
    check(plan.note && (has(plan.note, L"手动") || has(plan.note, L"没有记住")),
          "startup: no remembered target explains that manual input is needed");

    wcscpy(p.wifi_host, L"192.168.1.24");
    plan = startup_plan(&p, 0);
    check(plan.kind == STARTUP_PLAN_WIFI && plan.should_attempt
          && plan.transport == TRANSPORT_MODE_WIFI,
          "startup: enabled with a remembered Wi-Fi address plans exactly one Wi-Fi attempt");

    wcscpy(p.wifi_port, L"99999");
    plan = startup_plan(&p, 0);
    check(plan.kind == STARTUP_PLAN_INVALID_WIFI && !plan.should_attempt,
          "startup: an invalid remembered Wi-Fi port never attempts");

    prefs_defaults(&p);
    p.auto_connect_start = 1;
    p.last_transport = TRANSPORT_MODE_DIRECT;
    wcscpy(p.direct_group, L"DIRECT-4X-bbbb");
    plan = startup_plan(&p, 0);
    check(!plan.should_attempt && plan.kind == STARTUP_PLAN_MANUAL_DIRECT
          && has(plan.note, L"口令") && has(plan.note, L"手动"),
          "startup: direct join never attempts automatically because the passphrase is not remembered");

    p.last_transport = TRANSPORT_MODE_USB;
    plan = startup_plan(&p, 0);
    check(!plan.should_attempt && plan.kind == STARTUP_PLAN_MANUAL_USB
          && has(plan.note, L"USB") && has(plan.note, L"手动") && has(plan.note, L"还没有记住"),
          "startup: USB without a remembered device never auto-connects and asks for manual choice");
    wcscpy(p.usb_serial, L"R58M1234ABC");
    plan = startup_plan(&p, 0);
    check(!plan.should_attempt && plan.kind == STARTUP_PLAN_MANUAL_USB
          && has(plan.note, L"USB") && has(plan.note, L"记住") && has(plan.note, L"手动"),
          "startup: remembered USB device hint is restored but never auto-connects");

    p.last_transport = TRANSPORT_MODE_BLUETOOTH;
    wcscpy(p.bt_addr, L"AABBCCDDEEFF");
    plan = startup_plan(&p, 0);
    check(!plan.should_attempt && plan.kind == STARTUP_PLAN_MANUAL_BLUETOOTH
          && has(plan.note, L"手动"),
          "startup: a remembered Bluetooth device that is not currently paired does not attempt");
    plan = startup_plan(&p, 1);
    check(plan.should_attempt && plan.kind == STARTUP_PLAN_BLUETOOTH
          && plan.transport == TRANSPORT_MODE_BLUETOOTH,
          "startup: a remembered paired Bluetooth device plans exactly one attempt");

    p.last_transport = TRANSPORT_MODE_WIFI;
    wcscpy(p.wifi_host, L"10.0.0.8");
    wcscpy(p.wifi_port, L"8125");
    plan = startup_plan(&p, 0);
    startup_once_init(&once, &plan);
    check(startup_once_should_attempt(&once) == 1 && once.attempts == 1,
          "startup one-shot: the first eligible check allows one attempt");
    check(startup_once_should_attempt(&once) == 0 && once.attempts == 1,
          "startup one-shot: a second check never starts another attempt");
    startup_once_result(&once, 0);
    check(once.failed && once.done && !once.succeeded && once.attempts == 1,
          "startup one-shot: failure is recorded and the attempt count stays at one");
    check(startup_once_should_attempt(&once) == 0 && once.attempts == 1,
          "startup one-shot: failure stops automatic attempts and returns control to manual");

    startup_once_init(&once, &plan);
    check(startup_once_should_attempt(&once) == 1, "startup one-shot: success path starts once");
    startup_once_result(&once, 1);
    check(once.succeeded && once.done && once.attempts == 1,
          "startup one-shot: success is recorded with one attempt");
    check(startup_once_should_attempt(&once) == 0,
          "startup one-shot: success does not schedule another startup attempt");

    plan.should_attempt = 0;
    startup_once_init(&once, &plan);
    check(startup_once_should_attempt(&once) == 0 && once.attempts == 0,
          "startup one-shot: an ineligible plan never attempts");
}

/* ------------------------------------------------------ 07 自动重连显示派生 */
static void test_reconnect_views(void)
{
    UiStateInput in = base_input();
    UiRelayView r;
    UiPrimaryView pv;
    UiChannelView cv;
    UiOutputView ov;
    UiErrorView ev;
    UiWifiForm wf = valid_form();
    UiWifiValidation wv;
    UiDirectForm df = valid_direct_form();
    UiDirectAdapter das[5];
    UiDirectValidation dv;

    validate(wf, &wv);
    validate_direct(df, das, fill_direct_adapters(das), 0, &dv);

    in.reconnect_active = 1;
    in.reconnect_trying = 0;
    in.reconnect_attempt = 2;
    in.reconnect_total = 3;
    in.reconnect_remaining_ms = 2300;
    check(ui_main_state(&in) == UI_MAIN_RECONNECTING,
          "reconnect view: main state is UI_MAIN_RECONNECTING while waiting");
    ui_relay_view(&in, &r);
    check(wcscmp(r.tag, L"自动重连") == 0 && has(r.title, L"连接断了")
          && has(r.title, L"正在自动重连"),
          "reconnect view: relay shows the auto-reconnect tag and title");
    check(wcscmp(r.turn, L"电脑") == 0 && r.neutral,
          "reconnect view: relay says the computer is taking the next step");
    check(has(r.next, L"第 2 次") && has(r.next, L"共 3 次")
          && has(r.next, L"约 3 秒后重试") && has(r.next, L"取消"),
          "reconnect view: waiting relay shows attempt number, total and a countdown");
    ui_channel_view(&in, -96.0f, -96.0f, -96.0f, &cv);
    check(!cv.live && has(cv.note, L"自动重连"),
          "reconnect view: channel explains readings wait for reconnection");
    ui_output_view(&in, &ov);
    check(ov.state == UI_OUT_WAITING_CONNECT && has(ov.note, L"自动重连"),
          "reconnect view: output says auto-reconnect is in progress instead of writing");

    in.reconnect_trying = 1;
    in.reconnect_attempt = 1;
    in.reconnect_remaining_ms = 0;
    ui_relay_view(&in, &r);
    check(has(r.next, L"第 1 次") && has(r.next, L"共 3 次")
          && has(r.next, L"正在尝试") && !has(r.next, L"秒后重试"),
          "reconnect view: trying relay shows the attempt in progress instead of a countdown");
    ui_primary_view(&in, &wv, &dv, &pv);
    check(pv.action == UI_ACT_CANCEL && wcscmp(pv.label, L"取消自动重连") == 0
          && pv.enabled && has(pv.helper, L"取消"),
          "reconnect view: the primary action becomes cancel auto-reconnect");

    in = base_input();
    in.reconnect_active = 1;
    in.reconnect_attempt = 3;
    in.reconnect_total = 3;
    in.reconnect_remaining_ms = 3600;
    ui_relay_view(&in, &r);
    check(has(r.next, L"第 3 次") && has(r.next, L"共 3 次")
          && has(r.next, L"约 4 秒后重试"),
          "reconnect view: the third wait countdown is shown with the attempt number");

    /* 终态：3 次失败、用户取消、设置关闭、启动自动连接一次失败。 */
    in = base_input();
    in.has_error = 1;
    in.error_kind = UI_ERR_RECONNECT_EXHAUSTED;
    check(ui_main_state(&in) == UI_MAIN_ERROR, "reconnect view: exhausted is an error state");
    ui_relay_view(&in, &r);
    check(wcscmp(r.title, L"自动重连没有成功。") == 0
          && has(r.next, L"3 次") && has(r.next, L"重新连接")
          && wcscmp(r.turn, L"你") == 0,
          "reconnect view: exhausted relay says auto-reconnect failed and points to manual retry");
    ui_primary_view(&in, &wv, &dv, &pv);
    check(wcscmp(pv.label, L"重新连接") == 0 && pv.enabled,
          "reconnect view: exhausted error allows manual reconnect");
    ui_error_view(&in, &ev);
    check(has(ev.fact, L"自动重连") && has(ev.next, L"重新连接"),
          "reconnect view: in-place error explains exhausted auto-reconnect");

    in = base_input();
    in.has_error = 1;
    in.error_kind = UI_ERR_RECONNECT_CANCELED;
    ui_relay_view(&in, &r);
    check(wcscmp(r.title, L"已取消自动重连。") == 0 && has(r.next, L"重新连接"),
          "reconnect view: cancel relay says auto-reconnect was canceled and offers manual retry");
    ui_error_view(&in, &ev);
    check(has(ev.fact, L"取消") && has(ev.fact, L"自动重连"),
          "reconnect view: canceled error is explained in place");

    in = base_input();
    in.has_error = 1;
    in.error_kind = UI_ERR_RECONNECT_DISABLED;
    ui_relay_view(&in, &r);
    check(has(r.title, L"自动重连") && has(r.title, L"关闭") && has(r.next, L"重新连接"),
          "reconnect view: turning the setting off explains that retries stopped");
    ui_error_view(&in, &ev);
    check(has(ev.fact, L"自动重连") && has(ev.next, L"重新连接"),
          "reconnect view: disabled error is explained in place");

    in = base_input();
    in.has_error = 1;
    in.error_kind = UI_ERR_STARTUP_FAILED;
    ui_relay_view(&in, &r);
    check(has(r.title, L"启动时") && has(r.title, L"一次") && has(r.next, L"重新连接"),
          "reconnect view: startup auto-connect failure says it tried once and returned control");
    ui_error_view(&in, &ev);
    check(has(ev.fact, L"启动时") && has(ev.next, L"重新连接"),
          "reconnect view: startup failure is explained in place");

    in = base_input();
    in.transport = TRANSPORT_MODE_DIRECT;
    in.has_error = 1;
    in.error_kind = UI_ERR_RECONNECT_EXHAUSTED;
    ui_relay_view(&in, &r);
    check(wcscmp(r.title, L"自动重连没有成功。") == 0 && has(r.next, L"重新连接"),
          "reconnect view: exhausted auto-reconnect copy applies to wireless direct too");
    ui_primary_view(&in, &wv, &dv, &pv);
    check(wcscmp(pv.label, L"重新加入") == 0 && pv.enabled,
          "reconnect view: wireless direct keeps its rejoin action after exhausted auto-reconnect");
}

/* ---------------------------------------------------------- 07 设置抽屉视图 */
static void test_settings_view(void)
{
    Prefs p;
    UiSettingsView s;

    prefs_defaults(&p);
    ui_settings_view(&p, 0, &s);
    check(s.auto_reconnect == 0 && s.auto_connect_start == 0,
          "settings view: both independent automatic switches are shown off by default");
    check(wcscmp(s.remembered_method, L"Wi-Fi") == 0
          && wcscmp(s.remembered_target, L"还没有填过") == 0,
          "settings view: defaults show Wi-Fi with no remembered address");
    check(has(s.remembered_gain, L"100%") && has(s.remembered_gain, L"0.0 dB")
          && wcscmp(s.remembered_volume, L"70%") == 0,
          "settings view: default gain and monitor volume are shown");
    check(s.clear_enabled && has(s.clear_label, L"清空")
          && has(s.clear_label, L"连接方式") && has(s.clear_label, L"设备提示")
          && has(s.clear_label, L"增益")
          && has(s.clear_label, L"监听音量"),
          "settings view: clear-memory entry is available when idle and names what it clears");
    check(has(s.memory_note, L"不会记住") && has(s.memory_note, L"连接")
          && has(s.memory_note, L"静音") && has(s.memory_note, L"监听"),
          "settings view: memory note says connection, mute and monitor state are not remembered");
    check(has(s.pass_note, L"口令") && has(s.pass_note, L"不另存明文")
          && has(s.pass_note, L"不写日志") && has(s.pass_note, L"WLAN 配置"),
          "settings view: passphrase note says only Windows WLAN config holds it and clearing never deletes WLAN profiles");
    check(wcscmp(s.choice1_title, L"会话中断后自动重连") == 0
          && has(s.choice1_desc, L"最多 3 次") && has(s.choice1_desc, L"取消")
          && has(s.choice1_desc, L"手动断开"),
          "settings view: auto-reconnect description states limit, cancel and manual-disconnect boundary");
    check(wcscmp(s.choice2_title, L"启动时自动连接上次设备") == 0
          && has(s.choice2_desc, L"只尝试一次") && has(s.choice2_desc, L"不会自动开启本机监听"),
          "settings view: startup auto-connect description states one attempt and no auto monitor");
    check(has(s.startup_note, L"不会自动打开本机监听")
          && has(s.startup_note, L"口令") && has(s.startup_note, L"USB")
          && has(s.startup_note, L"记住") && !has(s.startup_note, L"USB 设备不保存"),
          "settings view: startup note says nothing starts listening, passphrase is not saved, USB hint is remembered");

    p.auto_reconnect = 1;
    p.auto_connect_start = 1;
    p.last_transport = TRANSPORT_MODE_WIFI;
    wcscpy(p.wifi_host, L"192.168.1.24");
    wcscpy(p.wifi_port, L"8125");
    p.gain_db10 = 95;
    p.gain_ext = 1;
    p.monitor_volume = 55;
    ui_settings_view(&p, 0, &s);
    check(s.auto_reconnect == 1 && s.auto_connect_start == 1,
          "settings view: switch states mirror remembered preferences");
    check(wcscmp(s.remembered_method, L"Wi-Fi") == 0
          && wcscmp(s.remembered_target, L"192.168.1.24:8125") == 0
          && has(s.remembered_gain, L"dB") && wcscmp(s.remembered_volume, L"55%") == 0,
          "settings view: Wi-Fi address and port, gain and monitor volume are summarized");

    p.last_transport = TRANSPORT_MODE_DIRECT;
    wcscpy(p.direct_group, L"DIRECT-4X-bbbb");
    ui_settings_view(&p, 0, &s);
    check(wcscmp(s.remembered_method, L"无线直连") == 0
          && wcscmp(s.remembered_target, L"DIRECT-4X-bbbb") == 0,
          "settings view: direct join summarizes only the group name hint");

    p.last_transport = TRANSPORT_MODE_BLUETOOTH;
    wcscpy(p.bt_addr, L"AABBCCDDEEFF");
    wcscpy(p.bt_name, L"Pixel 9");
    ui_settings_view(&p, 0, &s);
    check(wcscmp(s.remembered_method, L"蓝牙") == 0
          && wcscmp(s.remembered_target, L"Pixel 9") == 0,
          "settings view: Bluetooth summarizes the remembered device name");

    p.last_transport = TRANSPORT_MODE_USB;
    wcscpy(p.usb_serial, L"R58M1234ABC");
    ui_settings_view(&p, 0, &s);
    check(wcscmp(s.remembered_method, L"USB") == 0
          && wcscmp(s.remembered_target, L"R58M1234ABC") == 0
          && !has(s.remembered_target, L"不单独记住"),
          "settings view: USB summarizes the remembered device serial hint");
    p.usb_serial[0] = 0;
    ui_settings_view(&p, 0, &s);
    check(wcscmp(s.remembered_target, L"还没有填过") == 0,
          "settings view: USB without a remembered device says nothing has been entered yet");

    ui_settings_view(&p, 1, &s);
    check(!s.clear_enabled && has(s.clear_guard, L"先断开") && has(s.clear_guard, L"取消"),
          "settings view: clearing memory is unavailable while connecting or reconnecting");
}

/* ---------------------------------------------------------------- 排查：事件 / 快照 / 复制诊断 */
static int ts_looks_valid(const wchar_t *ts)
{
    return ts && wcslen(ts) == 12 && ts[2] == L':' && ts[5] == L':' && ts[8] == L'.';
}

static void test_diag_log_append(void)
{
    const LogLine *l0, *l1, *l2;
    int i;

    ui_log_clear();
    check(ui_log_count() == 0 && !ui_log_paused() && ui_log_offset() == 0,
          "log: starts empty, unpaused, at the top");
    ui_log_add("first event", 0);
    ui_log_add("second warning", 3);
    ui_log_add("third error", 1);
    l0 = ui_log_get(0);
    l1 = ui_log_get(1);
    l2 = ui_log_get(2);
    check(ui_log_count() == 3 && l0 && l1 && l2
          && strcmp(l0->text, "third error") == 0 && l0->kind == 1
          && strcmp(l1->text, "second warning") == 0 && l1->kind == 3
          && strcmp(l2->text, "first event") == 0 && l2->kind == 0,
          "log: newest event is first and keeps its own level and text");
    check(ts_looks_valid(l0->ts) && ts_looks_valid(l1->ts) && ts_looks_valid(l2->ts),
          "log: every event carries an HH:MM:SS.mmm timestamp");
    check(ui_log_get(3) == NULL && ui_log_get(-1) == NULL,
          "log: out-of-range lookups return NULL");
    check(wcscmp(ui_log_level_label(0), L"INFO") == 0
          && wcscmp(ui_log_level_label(1), L"ERROR") == 0
          && wcscmp(ui_log_level_label(2), L"OK") == 0
          && wcscmp(ui_log_level_label(3), L"WARN") == 0,
          "log: four levels have distinct readable labels");

    ui_log_clear();
    for (i = 0; i < LOG_LINES + 25; i++) {
        char line[48];
        snprintf(line, sizeof(line), "event-%d", i);
        ui_log_add(line, (i % 2) ? 1 : 0);
    }
    check(ui_log_count() == LOG_LINES
          && strcmp(ui_log_get(0)->text, "event-224") == 0
          && strcmp(ui_log_get(LOG_LINES - 1)->text, "event-25") == 0,
          "log: ring keeps the latest LOG_LINES events and drops the oldest");
    ui_log_clear();
}

static int valid_utf8(const char *s)
{
    return s && s[0] && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0) > 0;
}

static void test_diag_log_long_utf8(void)
{
    static const char *full =
        "无线直连[清理旧配对记录]：无法清理旧的配对记录；请让手机保持“无线直连”等待页并可发现后重试，仍失败可在 Windows 设置中移除该手机配对后重试；清理状态=3；旧端点清理=否(status=3，尝试=3) (0x80004005)";
    const LogLine *l;
    char overlong[4096];
    int i;
    size_t n = 0;

    ui_log_clear();
    ui_log_add(full, 1);
    l = ui_log_get(0);
    check(l && strlen(full) < LOG_LEN && strcmp(l->text, full) == 0,
          "log: long WPS diagnostic keeps its full tail and HRESULT without truncation");
    check(l && valid_utf8(l->text),
          "log: long WPS diagnostic remains valid UTF-8");

    for (i = 0; i < 500; i++) {
        memcpy(overlong + n, "测", 3);
        n += 3;
    }
    overlong[n] = 0;
    ui_log_add(overlong, 1);
    l = ui_log_get(0);
    check(l && strlen(l->text) > 0 && strlen(l->text) < LOG_LEN
          && strlen(l->text) % 3 == 0 && valid_utf8(l->text),
          "log: overlong UTF-8 keeps a whole-character prefix without replacement glyphs");
    ui_log_clear();
}

static void test_diag_log_pause_clear_copy(void)
{
    static wchar_t buf[8192];
    int n;

    ui_log_clear();
    ui_log_add("before pause", 0);
    ui_log_add("still before", 2);
    ui_log_toggle_pause();
    check(ui_log_paused() && ui_log_count() == 2,
          "log pause: freezes the displayed count");
    ui_log_add("recorded while paused", 3);
    ui_log_add("also recorded while paused", 1);
    check(ui_log_count() == 2
          && strcmp(ui_log_get(0)->text, "still before") == 0
          && strcmp(ui_log_get(1)->text, "before pause") == 0,
          "log pause: displayed events do not change while background keeps recording");
    n = ui_log_format_snapshot(buf, sizeof(buf) / sizeof(buf[0]));
    check(n == 2 && has(buf, L"before pause") && has(buf, L"still before")
          && !has(buf, L"recorded while paused") && !has(buf, L"also recorded while paused"),
          "log pause: copying the current snapshot uses the frozen display, not live events");
    check(ts_looks_valid(ui_log_get(0)->ts)
          && (has(buf, L"OK") || has(buf, L"INFO") || has(buf, L"WARN") || has(buf, L"ERROR")),
          "log copy: each line keeps time and a readable level label");
    ui_log_toggle_pause();
    check(!ui_log_paused() && ui_log_count() == 4
          && strcmp(ui_log_get(0)->text, "also recorded while paused") == 0
          && strcmp(ui_log_get(1)->text, "recorded while paused") == 0,
          "log resume: events recorded during pause are shown newest first");

    ui_log_toggle_pause();
    ui_log_clear();
    check(ui_log_count() == 0 && ui_log_paused() && ui_log_offset() == 0,
          "log clear: while paused empties both display and record, pause stays on");
    ui_log_add("after clear while paused", 0);
    check(ui_log_count() == 0,
          "log clear: new events keep recording in the background without reviving the cleared display");
    ui_log_toggle_pause();
    check(ui_log_count() == 1 && strcmp(ui_log_get(0)->text, "after clear while paused") == 0,
          "log clear: cleared history stays gone after resuming");
    ui_log_clear();
    check(ui_log_count() == 0 && !ui_log_paused() && ui_log_get(0) == NULL,
          "log clear: empty log has no entries and does not leave pause behind");

    ui_log_add("alpha", 0);
    ui_log_add("beta", 1);
    n = ui_log_format_snapshot(buf, sizeof(buf) / sizeof(buf[0]));
    check(n == 2 && has(buf, L"alpha") && has(buf, L"beta")
          && wcsstr(buf, L"alpha") < wcsstr(buf, L"beta")
          && has(buf, L"[") == 0,
          "log copy: snapshot lists events oldest first with their text");
    check(has(buf, L"ERROR") && has(buf, L"INFO"),
          "log copy: snapshot distinguishes INFO and ERROR levels");
    ui_log_clear();
}

static void test_diag_log_secrets(void)
{
    static wchar_t buf[8192];
    const char *stored;

    ui_log_clear();
    ui_log_add_secret_w(L"TESTPASS123");
    ui_log_add("direct join with TESTPASS123 failed: password=TESTPASS123", 1);
    stored = ui_log_get(0)->text;
    check(strstr(stored, "TESTPASS123") == NULL && strstr(stored, "***") != NULL,
          "log secret: a registered passphrase and password= value never reach the stored event");
    ui_log_add("normal message about 口令 and WLAN", 0);
    stored = ui_log_get(0)->text;
    check(strstr(stored, "normal message about") != NULL && strstr(stored, "***") == NULL,
          "log secret: ordinary messages that merely mention 口令 are not damaged");

    ui_log_clear();
    ui_log_add("late SECRET-LATE-888 logged", 0);
    ui_log_add_secret_w(L"SECRET-LATE-888");
    stored = ui_log_get(0)->text;
    check(strstr(stored, "SECRET-LATE-888") == NULL && strstr(stored, "***") != NULL,
          "log secret: registering a passphrase later also scrubs already recorded events");
    ui_log_add("use SECRET-LATE-888 again", 1);
    stored = ui_log_get(0)->text;
    check(strstr(stored, "SECRET-LATE-888") == NULL,
          "log secret: subsequent events are scrubbed with the same registered value");
    ui_log_add_secret_utf8("utf8-secret-999");
    ui_log_add("value utf8-secret-999 ends here", 0);
    check(strstr(ui_log_get(0)->text, "utf8-secret-999") == NULL,
          "log secret: UTF-8 registration covers parser/engine style messages too");
    ui_log_add("<keyMaterial>RAW-XML-KEY</keyMaterial>", 0);
    stored = ui_log_get(0)->text;
    check(strstr(stored, "RAW-XML-KEY") == NULL && strstr(stored, "keyMaterial") != NULL,
          "log secret: keyMaterial XML values are redacted even without registration");
    ui_log_add("passphrase: ANOTHER-RIGHT-SIDE-SECRET", 0);
    check(strstr(ui_log_get(0)->text, "ANOTHER-RIGHT-SIDE-SECRET") == NULL,
          "log secret: passphrase: key-value forms are redacted");
    ui_log_clear();
    ui_log_add_secret_w(L"PassWord");
    ui_log_add_secret_w(L"PassWord1");
    ui_log_add_secret_w(L"PassWord12");
    ui_log_add_secret_w(L"PassWord123");
    ui_log_add("typed PassWord then PassWord1 then PassWord12 then PassWord123", 0);
    stored = ui_log_get(0)->text;
    check(strstr(stored, "PassWord") == NULL && strstr(stored, "123") == NULL
          && strstr(stored, "***") != NULL,
          "log secret: incremental typing keeps every prefix masked without exhausting slots");

    ui_log_clear();
    ui_log_add_secret_w(L"TESTPASS123");
    ui_log_add("one TESTPASS123 two", 0);
    ui_log_add("three TESTPASS123 four", 0);
    ui_log_format_snapshot(buf, sizeof(buf) / sizeof(buf[0]));
    check(!has(buf, L"TESTPASS123") && has(buf, L"***"),
          "log secret: copied snapshot never contains the registered passphrase");
    ui_log_clear();
}

static void test_diag_format_feedback(void)
{
    static wchar_t buf[24576];
    wchar_t msg[256];
    UiDiagScene sc;
    int i, n;
    char line[64];

    memset(&sc, 0, sizeof(sc));
    wcscpy(sc.now, L"2026-12-18 19:30:00");
    wcscpy(sc.version, L"MicLink 1.0.0");
    wcscpy(sc.method, L"无线直连");
    wcscpy(sc.state_tag, L"需要处理");
    wcscpy(sc.title, L"没有加入手机组。");
    wcscpy(sc.next, L"核对手机上显示的组名、口令和网卡，再点「重新加入」。");
    wcscpy(sc.driver, L"驱动已就绪");
    wcscpy(sc.gain, L"100% · 0.0 dB · 扩展增益：关");
    wcscpy(sc.mute, L"关");
    wcscpy(sc.monitor, L"关 · 默认输出设备");
    wcscpy(sc.error, L"口令和手机组对不上。");
    wcscpy(sc.error_raw, L"join TESTPASS123 rejected: WLAN 802.1X=0x80070005");

    ui_log_clear();
    ui_log_add_secret_w(L"TESTPASS123");
    for (i = 0; i < UI_DIAG_RECENT_MAX + 5; i++) {
        snprintf(line, sizeof(line), "event-%d", i);
        ui_log_add(line, (i % 2) ? 1 : 0);
    }
    n = ui_diag_format(&sc, buf, sizeof(buf) / sizeof(buf[0]));
    check(n == UI_DIAG_RECENT_MAX,
          "diag: attaches exactly the configured number of recent events");
    check(has(buf, L"MicLink Open · 诊断摘要")
          && has(buf, L"生成时间：2026-12-18 19:30:00")
          && has(buf, L"版本：MicLink 1.0.0")
          && has(buf, L"连接方式：无线直连")
          && has(buf, L"当前状态：需要处理 · 没有加入手机组。")
          && has(buf, L"下一步：核对手机上显示的组名、口令和网卡"),
          "diag: includes the current connection scene and relay sentence");
    check(has(buf, L"驱动：驱动已就绪")
          && has(buf, L"本地增益：100% · 0.0 dB · 扩展增益：关")
          && has(buf, L"本地静音：关")
          && has(buf, L"本机监听：关 · 默认输出设备")
          && has(buf, L"当前错误：口令和手机组对不上。"),
          "diag: includes driver, gain, mute, monitor and current error");
    check(has(buf, L"event-24") && has(buf, L"event-5")
          && !has(buf, L"event-4") && wcsstr(buf, L"event-24") < wcsstr(buf, L"event-23"),
          "diag: recent events are newest first and older events are omitted");
    check(has(buf, L"[ERROR]") && has(buf, L"[INFO]"),
          "diag: event lines carry their level labels");
    check(!has(buf, L"TESTPASS123") && has(buf, L"***"),
          "diag: passphrase never leaks into diagnostics");
    check(has(buf, L"0x80070005"),
          "diag: raw technical detail from the current scene is preserved for troubleshooting");

    ui_log_toggle_pause();
    ui_log_add("live event while reading is paused", 3);
    n = ui_diag_format(&sc, buf, sizeof(buf) / sizeof(buf[0]));
    check(n == UI_DIAG_RECENT_MAX && has(buf, L"live event while reading is paused"),
          "diag: current scene uses live events even while the reading view is paused");
    ui_log_toggle_pause();
    check(ui_log_count() == UI_DIAG_RECENT_MAX + 6,
          "diag: building diagnostics does not change the recorded event list");

    ui_log_clear();
    n = ui_diag_format(&sc, buf, sizeof(buf) / sizeof(buf[0]));
    check(n == 0 && has(buf, L"还没有事件") && !has(buf, L"最近事件（最新在前，共 0 条）"),
          "diag: an empty event list still produces a readable scene summary");

    /* 复制反馈：成功与失败都有明确、不同的文字。 */
    ui_diag_copy_log_feedback(1, 3, msg, 256);
    check(has(msg, L"已复制") && has(msg, L"3"), "copy feedback: log success names the copied count");
    ui_diag_copy_log_feedback(0, 3, msg, 256);
    check(has(msg, L"失败") && has(msg, L"剪贴板"), "copy feedback: log failure explains why");
    ui_diag_copy_diag_feedback(1, 7, msg, 256);
    check(has(msg, L"已复制") && has(msg, L"诊断摘要") && has(msg, L"7"),
          "copy feedback: diagnostics success says scene and recent event count were copied");
    ui_diag_copy_diag_feedback(0, 7, msg, 256);
    check(has(msg, L"失败") && has(msg, L"剪贴板"),
          "copy feedback: diagnostics failure explains why");
    ui_log_clear();
}

/* ---------------------------------------------------------------- 通道 / 主表 */

int main(void)
{
    printf("== ui_model: main state / relay ==\n");
    test_main_states();
    test_media_freshness();
    test_driver_loss_mid_session();
    printf("\n== ui_model: primary action / guards ==\n");
    test_primary();
    printf("\n== ui_model: direct join validation ==\n");
    test_direct_validation();
    printf("\n== ui_model: direct join adapters / band ==\n");
    test_direct_adapters();
    printf("\n== ui_model: direct join summary / errors ==\n");
    test_direct_summary_and_errors();
    printf("\n== ui_model: direct join states / primary ==\n");
    test_direct_states_and_primary();
    printf("\n== ui_model: driver states / connection gate ==\n");
    test_driver_states();
    printf("\n== ui_model: Bluetooth address validation ==\n");
    test_bt_address();
    printf("\n== ui_model: Bluetooth / USB views ==\n");
    test_bluetooth_view();
    test_usb_view();
    printf("\n== ui_model: read-only lock summary rows ==\n");
    test_lock_summary();
    printf("\n== ui_model: Bluetooth / USB primary ==\n");
    test_bt_usb_primary();
    printf("\n== ui_model: Bluetooth / USB relay and error copy ==\n");
    test_bt_usb_relay_error();
    printf("\n== ui_model: Wi-Fi validation ==\n");
    test_wifi_validation();
    printf("\n== ui_model: channel / meters ==\n");
    test_channel();
    printf("\n== ui_model: output state ==\n");
    test_output();
    printf("\n== ui_model: local monitor / monitor lab ==\n");
    test_monitor();
    test_prefs();
    test_auto_reconnect();
    test_startup_auto_connect();
    test_reconnect_views();
    test_settings_view();
    printf("\n== ui_diag: event log / snapshot / diagnostics ==\n");
    test_diag_log_append();
    test_diag_log_long_utf8();
    test_diag_log_pause_clear_copy();
    test_diag_log_secrets();
    test_diag_format_feedback();
    printf("\n%d checks, %d failure(s)\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
