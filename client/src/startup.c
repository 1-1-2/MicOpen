/* startup.c — 「启动时自动连接上次设备」的一次性计划（纯函数 + 小状态） */
#include "startup.h"
#include "ui_model.h"
#include <string.h>
#include <wchar.h>

static int has_nonspace(const wchar_t *s)
{
    if (!s) return 0;
    for (; *s; s++) if (*s != L' ' && *s != L'\t' && *s != L'\r' && *s != L'\n') return 1;
    return 0;
}

StartupPlan startup_plan(const Prefs *prefs, int bt_paired_match)
{
    StartupPlan p;
    memset(&p, 0, sizeof(p));
    p.kind = STARTUP_PLAN_OFF;
    p.note = L"启动时自动连接已关闭。";
    if (!prefs) return p;
    if (!prefs->auto_connect_start) return p;

    switch (prefs->last_transport) {
    case TRANSPORT_MODE_WIFI: {
        UiWifiForm f;
        UiWifiValidation v;
        if (!has_nonspace(prefs->wifi_host)) {
            p.kind = STARTUP_PLAN_NO_TARGET;
            p.note = L"还没有记住 Wi-Fi 地址；启动后请手动填写再连接。";
            return p;
        }
        memset(&f, 0, sizeof(f));
        wcsncpy(f.host, prefs->wifi_host, 255);
        wcsncpy(f.port, prefs->wifi_port[0] ? prefs->wifi_port : L"8125", 31);
        f.rate = 48000;
        f.buffer_ms = 120;
        ui_wifi_validate(&f, &v);
        if (!v.ok) {
            p.kind = STARTUP_PLAN_INVALID_WIFI;
            p.note = L"记住的 Wi-Fi 地址或端口不合法；启动后请手动改好再连接。";
            return p;
        }
        p.kind = STARTUP_PLAN_WIFI;
        p.should_attempt = 1;
        p.transport = TRANSPORT_MODE_WIFI;
        p.note = L"按记住的 Wi-Fi 地址尝试一次；失败就交还手动。";
        return p;
    }
    case TRANSPORT_MODE_DIRECT:
        p.kind = STARTUP_PLAN_MANUAL_DIRECT;
        p.note = L"无线直连口令不保存；启动后需要手动填写口令再加入。";
        return p;
    case TRANSPORT_MODE_BLUETOOTH:
        if (!prefs->bt_addr[0]) {
            p.kind = STARTUP_PLAN_MANUAL_BLUETOOTH;
            p.note = L"还没有记住蓝牙设备；启动后请手动选择。";
            return p;
        }
        if (!bt_paired_match) {
            p.kind = STARTUP_PLAN_MANUAL_BLUETOOTH;
            p.note = L"记住的蓝牙设备当前不可用；启动后请手动选择。";
            return p;
        }
        p.kind = STARTUP_PLAN_BLUETOOTH;
        p.should_attempt = 1;
        p.transport = TRANSPORT_MODE_BLUETOOTH;
        p.note = L"按记住的蓝牙设备尝试一次；失败就交还手动。";
        return p;
    case TRANSPORT_MODE_USB:
        p.kind = STARTUP_PLAN_MANUAL_USB;
        p.note = prefs->usb_serial[0]
            ? L"已记住上次的 USB 设备提示；启动后请手动连接，不会自动开始。"
            : L"还没有记住 USB 设备；启动后请手动连接。";
        return p;
    default:
        p.kind = STARTUP_PLAN_NO_TARGET;
        p.note = L"没有记住可自动连接的设备；启动后请手动操作。";
        return p;
    }
}

void startup_once_init(StartupOnce *s, const StartupPlan *plan)
{
    if (!s) return;
    memset(s, 0, sizeof(*s));
    s->eligible = (plan && plan->should_attempt) ? 1 : 0;
}

int startup_once_should_attempt(StartupOnce *s)
{
    if (!s || !s->eligible || s->attempts > 0) return 0;
    s->attempts = 1;
    return 1;
}

void startup_once_result(StartupOnce *s, int ok)
{
    if (!s) return;
    s->done = 1;
    if (ok) s->succeeded = 1;
    else s->failed = 1;
}
