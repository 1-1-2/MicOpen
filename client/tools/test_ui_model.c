/* test_ui_model.c — 04 Windows 主框架的显示派生与 Wi-Fi 校验测试。
 *
 * 只测试纯投影接缝（ui_model.c），不创建窗口、不访问设备/网络/驱动。
 * 期望文案来自 04 规格、交互基线与 windows 原型，而不是从实现反推。
 */
#include "../src/ui_model.h"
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

static void validate(UiWifiForm f, UiWifiValidation *v)
{
    ui_wifi_validate(&f, v);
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

    in.frames = 12;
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

/* ---------------------------------------------------------------- 主操作与门控 */
static void test_primary(void)
{
    UiStateInput in = base_input();
    UiWifiForm f = valid_form();
    UiWifiValidation v;
    UiPrimaryView p;
    validate(f, &v);

    ui_primary_view(&in, &v, &p);
    check(p.action == UI_ACT_CONNECT && wcscmp(p.label, L"连接手机") == 0,
          "idle valid: primary is 连接手机");
    check(p.enabled && !p.blocked && p.guard[0] == 0 && p.focus_field == UI_FIELD_NONE,
          "idle valid + driver ready: enabled, no guard");

    in.driver_state = DRV_NOT_INSTALLED;
    ui_primary_view(&in, &v, &p);
    check(!p.enabled && p.blocked && has(p.guard, L"安装") && has(p.guard, L"驱动"),
          "driver missing: connect blocked with reason beside button");
    check(p.action == UI_ACT_CONNECT && wcscmp(p.label, L"连接手机") == 0,
          "driver missing: idle action remains 连接手机 (disabled)");

    in.driver_state = DRV_NEED_REBOOT;
    ui_primary_view(&in, &v, &p);
    check(!p.enabled && p.blocked && has(p.guard, L"重启") && !has(p.guard, L"安装"),
          "driver reboot: guard asks restart/re-check, not install");

    in = base_input();
    in.running = 1;
    in.engine_state = ST_CONNECTING;
    ui_primary_view(&in, &v, &p);
    check(p.action == UI_ACT_CANCEL && wcscmp(p.label, L"取消连接") == 0 && p.enabled,
          "connecting: primary is 取消连接 and clickable");
    check(has(p.helper, L"正在连接"), "connecting: helper explains locked inputs");

    in.engine_state = ST_STREAMING;
    in.frames = 4;
    ui_primary_view(&in, &v, &p);
    check(p.action == UI_ACT_DISCONNECT && wcscmp(p.label, L"断开连接") == 0 && p.enabled,
          "receiving: primary is 断开连接");
    check(has(p.helper, L"断开"), "receiving: helper explains inputs lock until disconnect");

    in.mute = 1;
    ui_primary_view(&in, &v, &p);
    check(p.action == UI_ACT_DISCONNECT && wcscmp(p.label, L"断开连接") == 0,
          "muted: primary is still 断开连接");

    in = base_input();
    in.engine_state = ST_ERROR;
    in.has_error = 1;
    ui_primary_view(&in, &v, &p);
    check(p.action == UI_ACT_RETRY && wcscmp(p.label, L"重新连接") == 0 && p.enabled && !p.blocked,
          "error + valid + ready: primary is enabled 重新连接");

    in.driver_state = DRV_NOT_INSTALLED;
    ui_primary_view(&in, &v, &p);
    check(!p.enabled && p.blocked && has(p.guard, L"驱动"),
          "error + driver missing: retry is blocked by driver guard");

    /* 未接入的方式不能伪造可连接。 */
    in = base_input();
    in.transport = TRANSPORT_MODE_DIRECT;
    ui_primary_view(&in, &v, &p);
    check(wcscmp(p.label, L"加入手机直连组") == 0 && !p.enabled && p.blocked,
          "direct placeholder: 加入手机直连组 shown but blocked");
    check(has(p.guard, L"后续"), "direct placeholder: guard says it arrives in a later ticket");

    in = base_input();
    in.transport = TRANSPORT_MODE_BLUETOOTH;
    ui_primary_view(&in, &v, &p);
    check(!p.enabled && p.blocked && has(p.guard, L"后续"),
          "bluetooth placeholder: blocked with honest reason");
    in = base_input();
    in.transport = TRANSPORT_MODE_USB;
    ui_primary_view(&in, &v, &p);
    check(!p.enabled && p.blocked && has(p.guard, L"后续"),
          "usb placeholder: blocked with honest reason");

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
        ui_primary_view(&in, &v, &p);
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
    ui_primary_view(&in, &v, &p);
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
    ui_primary_view(&in, &v, &p);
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
    ui_primary_view(&in, &v, &p);
    check(p.focus_field == UI_FIELD_PORT && has(p.guard, L"控制端口"), "guard names the first bad field");
}

/* ---------------------------------------------------------------- 通道 / 主表 */
static void test_channel(void)
{
    UiStateInput in = base_input();
    UiChannelView c;

    in.running = 1;
    in.engine_state = ST_STREAMING;
    in.frames = 10;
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

    in.frames = 10;
    ui_channel_view(&in, -80.0f, -80.0f, -80.0f, &c);
    check(c.live && !c.from_known && !c.signal_known && c.flag_on
          && has(c.signal_flag, L"无信号") && wcscmp(c.signal_text, L"—") == 0,
          "receiving with silent phone: — / 无信号, not a numeric 0");
    check(has(c.note, L"发送静音") && has(c.note, L"推流音量"),
          "silent phone note points at phone-side send mute / push volume");

    in = base_input();
    in.running = 1;
    in.engine_state = ST_STREAMING;
    in.frames = 10;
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
    in.frames = 10;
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

    in.frames = 10;
    in.injected = 9600;
    in.device_ready = 1;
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
    in.frames = 10;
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

int main(void)
{
    printf("== ui_model: main state / relay ==\n");
    test_main_states();
    printf("\n== ui_model: primary action / guards ==\n");
    test_primary();
    printf("\n== ui_model: driver states / connection gate ==\n");
    test_driver_states();
    printf("\n== ui_model: Wi-Fi validation ==\n");
    test_wifi_validation();
    printf("\n== ui_model: channel / meters ==\n");
    test_channel();
    printf("\n== ui_model: output state ==\n");
    test_output();
    printf("\n%d checks, %d failure(s)\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
