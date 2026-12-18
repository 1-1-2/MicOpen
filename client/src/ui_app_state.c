/* ui_app_state.c — 应用状态适配：g_ui 快照 → 纯显示模型输入
 *
 * 本模块只读窗口壳的当前状态与表单快照，以及最近一次只读探测/候选缓存；
 * 不启动/停止会话，不连接网络，也不保存第二套业务事实。
 */
#define WIN32_LEAN_AND_MEAN
#include "ui_app_state.h"
#include "ui_layout.h"
#include "ui_model.h"
#include "join_session.h"
#include <stdio.h>
#include <string.h>
#include <wchar.h>

static UiDirectAdapter g_direct_adapters[16];
static int g_direct_count;

static uint64_t app_now_ms(void) { return (uint64_t)GetTickCount64(); }

static void widen_ascii(const char *src, wchar_t *dst, int cap)
{
    int i = 0;
    if (!dst || cap <= 0) return;
    if (src) {
        for (; src[i] && i < cap - 1; i++) dst[i] = (wchar_t)(unsigned char)src[i];
    }
    dst[i] = 0;
}

int ui_rate_from_seg(int seg) { return seg == 0 ? 48000 : seg == 1 ? 16000 : 8000; }
int ui_buf_ms_from_idx(int idx) { return idx == 0 ? 26 : idx == 1 ? 60 : 120; }

void ui_state_input(UiStateInput *out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->transport = g_ui.transport;
    out->running = g_ui.running;
    out->engine_state = (int)g_ui.st.state;
    out->frames = g_ui.st.frames;
    out->now_ms = app_now_ms();
    out->last_frame_ms = g_ui.st.last_frame_ms;
    out->last_inject_ms = g_ui.st.last_inject_ms;
    out->mute = g_ui.mute;
    out->gain_db10 = g_ui.gain_db10;
    out->driver_state = (int)g_ui.drv.state;
    out->has_error = g_ui.error ? 1 : 0;
    out->error_kind = g_ui.error_kind;
    out->injected = g_ui.st.injected;
    out->device_ready = (g_ui.st.device_ok || g_ui.st.dev_handshake_ok) ? 1 : 0;
    out->monitor_wanted = g_ui.monitor;
    out->monitor_active = g_ui.mon.active;
    if (g_ui.transport == TRANSPORT_MODE_DIRECT) {
        MicJoinSessionStatus js;
        mic_join_session_status(&js);
        out->direct_phase = js.phase;
        out->direct_canceled = js.canceled;
        snprintf(out->direct_local_ipv4, sizeof(out->direct_local_ipv4), "%s", js.local_ipv4);
    }
    if (ar_is_active(&g_ui.rc)) {
        out->reconnect_active = 1;
        out->reconnect_trying = ar_is_trying(&g_ui.rc) ? 1 : 0;
        out->reconnect_attempt = g_ui.rc.attempt;
        out->reconnect_total = AR_MAX_ATTEMPTS;
        out->reconnect_remaining_ms = ar_remaining_ms(&g_ui.rc, app_now_ms());
    }
}

int ui_session_locked(void)
{
    return (g_ui.running || ar_is_active(&g_ui.rc)) ? 1 : 0;
}

void ui_current_wifi_validation(UiWifiValidation *out)
{
    UiWifiForm f;
    memset(&f, 0, sizeof(f));
    wcsncpy(f.host, g_ui.form_host, 255); f.host[255] = 0;
    wcsncpy(f.port, g_ui.form_port, 31); f.port[31] = 0;
    wcsncpy(f.media, g_ui.form_media, 31); f.media[31] = 0;
    f.rate = ui_rate_from_seg(g_ui.seg_rate);
    f.buffer_ms = ui_buf_ms_from_idx(g_ui.buf_idx);
    ui_wifi_validate(&f, out);
}

/* ------------------------------------------------------- 无线直连表单/候选缓存 */

int ui_direct_adapter_count(void) { return g_direct_count; }
int ui_direct_selected_index(void) { return g_ui.direct_sel; }

void ui_direct_adapter_get(int index, UiDirectAdapter *out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (index >= 0 && index < g_direct_count) *out = g_direct_adapters[index];
}

static void build_direct_form(UiDirectForm *f)
{
    memset(f, 0, sizeof(*f));
    wcsncpy(f->ssid, g_ui.form_ssid, 95); f->ssid[95] = 0;
    wcsncpy(f->passphrase, g_ui.form_pass, 95); f->passphrase[95] = 0;
    f->show_passphrase = g_ui.direct_show_pass;
}

void ui_current_direct_validation(UiDirectValidation *out)
{
    UiDirectForm f;
    build_direct_form(&f);
    ui_direct_validate(&f, g_direct_adapters, g_direct_count, g_ui.direct_sel, out);
}

void ui_current_direct_summary(UiDirectSummary *out, const char *local_ipv4)
{
    UiDirectForm f;
    build_direct_form(&f);
    if (g_ui.direct_sel >= 0 && g_ui.direct_sel < g_direct_count)
        ui_direct_summary(&f, &g_direct_adapters[g_ui.direct_sel], local_ipv4, out);
    else
        ui_direct_summary(&f, NULL, local_ipv4, out);
}

/* 应用级适配：把 g_ui 里的表单快照与最近一次只读探测结果投影成纯显示输入。 */
void ui_current_bt_view(UiBluetoothView *out)
{
    UiBtDevice devs[UI_BT_MAX_PAIRED];
    UiBluetoothForm f;
    int i, n = g_ui.bt_count;
    if (!out) return;
    if (n < 0) n = 0;
    if (n > UI_BT_MAX_PAIRED) n = UI_BT_MAX_PAIRED;
    memset(devs, 0, sizeof(devs));
    for (i = 0; i < n; i++) {
        wcsncpy(devs[i].name, g_ui.bt_devices[i].name, 127);
        devs[i].name[127] = 0;
        widen_ascii(g_ui.bt_devices[i].address, devs[i].address, 16);
    }
    memset(&f, 0, sizeof(f));
    f.devices = devs;
    f.count = n;
    wcsncpy(f.selected, g_ui.form_bt_addr, 15);
    f.selected[15] = 0;
    f.manual = g_ui.bt_manual;
    wcsncpy(f.manual_text, g_ui.form_bt_manual, 63);
    f.manual_text[63] = 0;
    ui_bluetooth_view(&f, out);
}

void ui_current_usb_view(UiUsbView *out)
{
    UiUsbProbe p;
    UiUsbForm f;
    int i, n;
    if (!out) return;
    memset(&p, 0, sizeof(p));
    p.adb_available = g_ui.usb_probe.adb_available;
    p.saw_unauthorized = g_ui.usb_probe.saw_unauthorized;
    n = g_ui.usb_probe.count;
    if (n < 0) n = 0;
    if (n > UI_USB_MAX_DEVICES) n = UI_USB_MAX_DEVICES;
    p.count = n;
    for (i = 0; i < n; i++)
        widen_ascii(g_ui.usb_probe.serials[i], p.serials[i], UI_USB_SERIAL_MAX);
    p.checking = g_ui.usb_probe_busy;
    memset(&f, 0, sizeof(f));
    f.probe = (g_ui.usb_probed || g_ui.usb_probe_busy) ? &p : NULL;
    wcsncpy(f.selected, g_ui.form_usb_serial, UI_USB_SERIAL_MAX - 1);
    f.selected[UI_USB_SERIAL_MAX - 1] = 0;
    ui_usb_view(&f, out);
}

void ui_current_error_view(UiErrorView *out)
{
    UiStateInput st;
    ui_state_input(&st);
    ui_error_view(&st, out);
}

int ui_current_lock_summary(UiSummaryRow *rows, int capacity)
{
    UiStateInput st;
    UiWifiValidation v;
    UiBluetoothView bt;
    UiUsbView uv;
    ui_state_input(&st);
    ui_current_wifi_validation(&v);
    ui_current_bt_view(&bt);
    ui_current_usb_view(&uv);
    return ui_lock_summary_rows(&st, &v, &bt, &uv, rows, capacity);
}

/* 列出无线 + 有线物理网卡及频段提示；不打开 WLAN 连接、不修改任何网络配置。
 * 只有无线且不承载默认路由/上网的网卡可选；选择保持按网卡名，失效则自动选第一块可用无线网卡。 */
void ui_app_refresh_direct_adapters(void)
{
    MicJoinIface list[16];
    wchar_t keep_name[256];
    int n, i, outn = 0, keep = g_ui.direct_sel;
    keep_name[0] = 0;
    if (keep >= 0 && keep < g_direct_count)
        wcsncpy(keep_name, g_direct_adapters[keep].name, 255), keep_name[255] = 0;
    n = mic_join_enum_all(list, 16);
    if (n < 0) n = 0;
    memset(g_direct_adapters, 0, sizeof(g_direct_adapters));
    for (i = 0; i < n && outn < 16; i++) {
        UiDirectAdapter *a = &g_direct_adapters[outn];
        if (MultiByteToWideChar(CP_UTF8, 0, list[i].name, -1, a->name, 256) <= 0) continue;
        a->name[255] = 0;
        a->wireless = list[i].wireless ? 1 : 0;
        a->carries_default_route = list[i].carries_default_route ? 1 : 0;
        a->internet = list[i].internet ? 1 : 0;
        a->band = UI_DIRECT_BAND_UNKNOWN;
        if (a->wireless && mic_join_band_hint(list[i].guid) == MIC_JOIN_BAND_24_ONLY)
            a->band = UI_DIRECT_BAND_24_ONLY;
        outn++;
    }
    g_direct_count = outn;
    g_ui.direct_sel = -1;
    if (keep_name[0]) {
        for (i = 0; i < g_direct_count; i++)
            if (wcscmp(g_direct_adapters[i].name, keep_name) == 0 &&
                ui_direct_adapter_selectable(&g_direct_adapters[i])) {
                g_ui.direct_sel = i;
                break;
            }
    }
    if (g_ui.direct_sel < 0) {
        for (i = 0; i < g_direct_count; i++)
            if (ui_direct_adapter_selectable(&g_direct_adapters[i])) {
                g_ui.direct_sel = i;
                break;
            }
    }
}
