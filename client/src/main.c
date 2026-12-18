/* main.c — 04 Windows 主窗口壳：窗口创建 + 事件分发 + 模块装配
 *
 * 绘制在 ui_draw / ui_layout / ui_voicemeter；显示派生在 ui_model；
 * 协议与灌音在 engine / devio / opusdec；驱动检测与安装在 drvinst / drvpkg；
 * 命令行在 cli；单实例在 singleinst。本文件不保存第二套连接事实。
 */
#define WIN32_LEAN_AND_MEAN
#include "app.h"
#include "transport.h"
#include "monitor.h"
#include "ui_draw.h"
#include "ui_layout.h"
#include "ui_model.h"
#include "ui_diag.h"
#include "ui_voicemeter.h"
#include "ui_help.h"
#include "ui_a11y.h"
#include "join_session.h"
#include "startup.h"
#include "cli.h"
#include "drvinst.h"
#include "drvbridge.h"
#include "devio.h"
#include "opusdec.h"
#include "singleinst.h"
#include <windowsx.h>
#include <uxtheme.h>
#include <shellapi.h>
#include <ole2.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <wchar.h>

Ui g_ui;
static int g_dirty;
static CliArgs g_args;
#define MON_MAX_DEVICES 64
static MonitorDevice g_mon_devices[MON_MAX_DEVICES];
static int g_mon_device_count;
static wchar_t g_mon_last_selected[MON_DEVICE_ID];
static UiDirectAdapter g_direct_adapters[16];
static int g_direct_count;
static HANDLE g_usb_thread;
static int g_pending_connect;      /* 第二实例 / CLI --connect 等 USB 探测完成后再连 */
static wchar_t g_pending_usb_serial[UI_USB_SERIAL_MAX];
static wchar_t g_prefs_path[MAX_PATH];
static int g_prefs_dirty;
static int g_prefs_suppress;       /* 程序化改输入框时不把默认示例写进记忆 */
static int g_prefs_save_warned;
static int g_session_established;  /* 本次会话已经到达握手/接通的证据 */
static int g_startup_attempt_active; /* 启动时那次唯一自动连接正在进行 */
static int g_startup_auto_done;
static StartupOnce g_startup_once;
static int g_dpi_override;          /* MICLINK_DPI 固定逻辑布局（截图/验收用） */
static int g_ole_ok;

static void toggle_connection(void);

static uint64_t ui_now_ms(void) { return (uint64_t)GetTickCount64(); }

static void prefs_save_now(void)
{
    if (!g_prefs_path[0]) { g_prefs_dirty = 0; return; }
    if (!prefs_save(g_prefs_path, &g_ui.prefs)) {
        if (!g_prefs_save_warned && g_ui.hwnd) {
            g_prefs_save_warned = 1;
            ui_log_add("无法保存设置记忆（不影响当前会话）", 0);
        }
    } else {
        g_prefs_save_warned = 0;
    }
    g_prefs_dirty = 0;
}

static void prefs_mark_dirty(void) { g_prefs_dirty = 1; }
static void prefs_flush(void) { if (g_prefs_dirty) prefs_save_now(); }

static void widen_ascii(const char *src, wchar_t *dst, int cap)
{
    int i = 0;
    if (!dst || cap <= 0) return;
    if (src) {
        for (; src[i] && i < cap - 1; i++) dst[i] = (wchar_t)(unsigned char)src[i];
    }
    dst[i] = 0;
}

static int wide_eq_ascii(const wchar_t *w, const char *a)
{
    int i;
    if (!w || !a) return 0;
    for (i = 0; w[i] || a[i]; i++)
        if ((unsigned char)w[i] != (unsigned char)a[i]) return 0;
    return 1;
}

/* ---------------------------------------------------------------- 日志回调 */
static void eng_log_cb(const char *line, int kind)
{
    char *copy = (char *)malloc(LOG_LEN);
    if (!copy) return;
    strncpy(copy, line, LOG_LEN - 1);
    copy[LOG_LEN - 1] = 0;
    if (!PostMessageW(g_ui.hwnd, WM_APP + 1, (WPARAM)copy, (LPARAM)kind)) free(copy);
}

/* ---------------------------------------------------------------- 主题 */
static void rebuild_brushes(void)
{
    if (g_ui.br_card) DeleteObject(g_ui.br_card);
    g_ui.br_card = CreateSolidBrush(g_th.paper_hi);
    if (g_ui.br_sunken) DeleteObject(g_ui.br_sunken);
    g_ui.br_sunken = CreateSolidBrush(g_th.paper_low);
}

void ui_toggle_theme(void)
{
    g_ui.dark = !g_ui.dark;
    theme_apply(g_ui.dark);
    rebuild_brushes();
    monitor_theme_changed();
    g_dirty = 1;
    if (g_ui.hwnd) RedrawWindow(g_ui.hwnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

/* ---------------------------------------------------------------- 状态适配 */
static int rate_of(int seg) { return seg == 0 ? 48000 : seg == 1 ? 16000 : 8000; }
static int buf_ms_of(int idx) { return idx == 0 ? 26 : idx == 1 ? 60 : 120; }

void ui_state_input(UiStateInput *out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->transport = g_ui.transport;
    out->running = g_ui.running;
    out->engine_state = (int)g_ui.st.state;
    out->frames = g_ui.st.frames;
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
        out->reconnect_remaining_ms = ar_remaining_ms(&g_ui.rc, ui_now_ms());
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
    f.rate = rate_of(g_ui.seg_rate);
    f.buffer_ms = buf_ms_of(g_ui.buf_idx);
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

/* ---------------------------------------------------------------- 排查 / 复制诊断 */
/* 当前现场只从现有显示派生取值（接力句、驱动、增益、监听与错误），不另存事实。 */
static void build_diag_scene(UiDiagScene *sc)
{
    UiStateInput st;
    UiRelayView rv;
    UiMonitorView mv;
    UiErrorView ev;
    UiErrorCopy ec;
    SYSTEMTIME t;
    if (!sc) return;
    memset(sc, 0, sizeof(*sc));
    ui_state_input(&st);
    ui_relay_view(&st, &rv);
    ui_monitor_view(&st, &g_ui.mon, &mv);
    GetLocalTime(&t);
    swprintf(sc->now, 32, L"%04u-%02u-%02u %02u:%02u:%02u",
             t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    swprintf(sc->version, 48, L"MicLink %hs", APP_VERSION);
    wcsncpy(sc->method, ui_method_label(st.transport), 31);
    wcsncpy(sc->state_tag, rv.tag, 31);
    wcsncpy(sc->title, rv.title, 95);
    wcsncpy(sc->next, rv.next, 255);
    wcsncpy(sc->driver, ui_driver_badge(st.driver_state), 63);
    {
        wchar_t gv[64];
        ui_gain_value_text(gv, 64, st.gain_db10);
        swprintf(sc->gain, 96, L"%ls · 扩展增益：%ls", gv, g_ui.gain_ext ? L"开" : L"关");
    }
    wcscpy(sc->mute, st.mute ? L"开" : L"关");
    swprintf(sc->monitor, 128, L"%ls · %ls", mv.badge, mv.volume);
    if (st.has_error) {
        if (st.transport == TRANSPORT_MODE_DIRECT) {
            ui_direct_error_view(g_ui.direct_error, &ec);
            swprintf(sc->error, 384, L"%ls %ls", ec.fact, ec.cause);
            if (MultiByteToWideChar(CP_UTF8, 0, g_ui.direct_error, -1,
                                    sc->error_raw, 384) <= 0)
                sc->error_raw[0] = 0;
            sc->error_raw[383] = 0;
        } else {
            ui_error_view(&st, &ev);
            swprintf(sc->error, 384, L"%ls %ls", ev.fact, ev.cause);
            if (MultiByteToWideChar(CP_UTF8, 0, g_ui.st.last_error, -1,
                                    sc->error_raw, 384) <= 0)
                sc->error_raw[0] = 0;
            sc->error_raw[383] = 0;
        }
    }
}

/* 复制当前记录（暂停时复制冻结快照）；成功/失败都给短暂可见反馈并留一条事件。 */
static void copy_log_snapshot(void)
{
    int n = ui_log_count();
    wchar_t msg[256];
    int ok;
    ui_log_add_secret_w(g_ui.form_pass);
    if (n <= 0) {
        ui_toast(L"没有可复制的记录");
        g_dirty = 1;
        return;
    }
    ok = ui_log_copy_all();
    ui_diag_copy_log_feedback(ok, n, msg, 256);
    if (ok) {
        char line[256];
        snprintf(line, sizeof(line), "已复制当前 %d 条记录到剪贴板", n);
        ui_log_add(line, 2);
    } else {
        ui_log_add("复制失败：剪贴板被其他程序占用", 1);
    }
    ui_toast(msg);
    g_dirty = 1;
}

/* 复制诊断：当前现场 + 最近事件（实时记录，不含口令）；成功/失败都有明确反馈。 */
static void copy_diagnostic(void)
{
    UiDiagScene sc;
    wchar_t msg[256];
    wchar_t *buf;
    size_t cap = (size_t)(UI_DIAG_RECENT_MAX + 4) * (LOG_LEN + 160) + 4096;
    int n, ok;
    ui_log_add_secret_w(g_ui.form_pass);
    buf = (wchar_t *)malloc(cap * sizeof(wchar_t));
    if (!buf) {
        ui_toast(L"复制诊断失败：内存不足");
        g_dirty = 1;
        return;
    }
    build_diag_scene(&sc);
    n = ui_diag_format(&sc, buf, cap);
    ok = ui_clipboard_put_text(buf);
    free(buf);
    ui_diag_copy_diag_feedback(ok, n, msg, 256);
    if (ok) {
        char line[256];
        snprintf(line, sizeof(line), "已复制诊断摘要和最近 %d 条事件", n);
        ui_log_add(line, 2);
    } else {
        ui_log_add("复制诊断失败：剪贴板被其他程序占用", 1);
    }
    ui_toast(msg);
    g_dirty = 1;
}

/* 列出无线 + 有线物理网卡及频段提示；不打开 WLAN 连接、不修改任何网络配置。
 * 只有无线且不承载默认路由/上网的网卡可选；选择保持按网卡名，失效则自动选第一块可用无线网卡。 */
static void refresh_direct_adapters(void)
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

static void form_sync_from_controls(void)
{
    if (g_ui.edit_host) GetWindowTextW(g_ui.edit_host, g_ui.form_host, 256);
    if (g_ui.edit_port) GetWindowTextW(g_ui.edit_port, g_ui.form_port, 32);
    if (g_ui.edit_media) GetWindowTextW(g_ui.edit_media, g_ui.form_media, 32);
    if (g_ui.edit_ssid) GetWindowTextW(g_ui.edit_ssid, g_ui.form_ssid, 96);
    if (g_ui.edit_pass) {
        GetWindowTextW(g_ui.edit_pass, g_ui.form_pass, 96);
        /* 口令只用于内存里的遮盖：此后任何事件、快照或诊断都不会带出它。 */
        if (wcslen(g_ui.form_pass) >= 8) ui_log_add_secret_w(g_ui.form_pass);
    }
    if (g_ui.edit_bt) GetWindowTextW(g_ui.edit_bt, g_ui.form_bt_manual, 64);
}

/* ---------------------------------------------------------------- 输入框摆放 */
static int rect_onscreen(RECT r)
{
    RECT c = g_lo.console_clip;
    if (r.right <= r.left || r.bottom <= r.top) return 0;
    if (r.top < c.top || r.bottom > c.bottom) return 0;
    if (r.right <= c.left || r.left >= c.right) return 0;
    return 1;
}

static int rect_overlap(RECT a, RECT b)
{
    return a.left < b.right && a.right > b.left && a.top < b.bottom && a.bottom > b.top;
}

static void place_one_edit(HWND h, RECT box)
{
    int w = box.right - box.left - sd(18);
    int th = ui_text_height(16) + sd(2);
    int x, y;
    RECT cur;
    POINT tl;
    if (w < sd(12)) w = sd(12);
    x = box.left + sd(9);
    y = box.top + (box.bottom - box.top - th) / 2;
    if (y < box.top + sd(1)) y = box.top + sd(1);
    if (GetWindowRect(h, &cur)) {
        tl.x = cur.left; tl.y = cur.top;
        MapWindowPoints(NULL, GetParent(h), &tl, 1);
        if (tl.x == x && tl.y == y && cur.right - cur.left == w && cur.bottom - cur.top == th)
            return;                       /* 位置没变就不 MoveWindow，避免打字时光标/选区被打扰 */
    }
    MoveWindow(h, x, y, w, th, TRUE);
}

static void show_edit(HWND h, int show, RECT box)
{
    if (!h) return;
    if (show) {
        place_one_edit(h, box);
        if (!IsWindowVisible(h)) ShowWindow(h, SW_SHOW);
    } else if (IsWindowVisible(h)) {
        ShowWindow(h, SW_HIDE);
    }
}

/* 主栏的监听输出设备是原生下拉框：跟随窗口滚动/被抽屉遮挡时隐藏或移动。 */
static void monitor_combo_clip_closed(void)
{
    HWND h = g_ui.cb_mon_device;
    RECT box = g_lo.cb_mon_device, rc;
    HRGN rgn;
    if (!h || IsRectEmpty(&box) || SendMessageW(h, CB_GETDROPPEDSTATE, 0, 0)) return;
    GetClientRect(h, &rc);
    rgn = CreateRectRgn(0, 0, rc.right, box.bottom - box.top);
    if (rgn) SetWindowRgn(h, rgn, TRUE);
}

static void place_mon_combo(void)
{
    HWND h = g_ui.cb_mon_device;
    RECT box = g_lo.cb_mon_device;
    int show;
    if (!h) return;
    if (SendMessageW(h, CB_GETDROPPEDSTATE, 0, 0)) return;
    show = rect_onscreen(box) &&
           !(g_ui.diag_open && !IsRectEmpty(&g_lo.diag_panel) && rect_overlap(box, g_lo.diag_panel)) &&
           !(g_ui.settings_open && !IsRectEmpty(&g_lo.set_panel) && rect_overlap(box, g_lo.set_panel));
    if (show) {
        POINT origin = { box.left, box.top };
        MONITORINFO mi;
        int dw = sd(320);
        ClientToScreen(g_ui.hwnd, &origin);
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(MonitorFromPoint(origin, MONITOR_DEFAULTTONEAREST), &mi)) {
            int avail = mi.rcWork.right - origin.x - sd(8);
            if (avail < sd(120)) avail = sd(120);
            if (dw > avail) dw = avail;
        }
        if (dw < box.right - box.left) dw = box.right - box.left;
        SendMessageW(h, CB_SETDROPPEDWIDTH, dw, 0);
        MoveWindow(h, box.left, box.top, box.right - box.left, sd(220), TRUE);
        monitor_combo_clip_closed();
        if (!IsWindowVisible(h)) ShowWindow(h, SW_SHOW);
    } else if (IsWindowVisible(h)) {
        ShowWindow(h, SW_HIDE);
    }
}

static void place_edits(void)
{
    int base = !ui_session_locked() && g_ui.transport == TRANSPORT_MODE_WIFI;
    int base_direct = !ui_session_locked() && g_ui.transport == TRANSPORT_MODE_DIRECT;
    int bt_edit = !ui_session_locked() && g_ui.transport == TRANSPORT_MODE_BLUETOOTH && g_ui.bt_manual;
    int dg = g_ui.diag_open && !IsRectEmpty(&g_lo.diag_panel);
    if (g_ui.settings_open) {
        show_edit(g_ui.edit_host, 0, g_lo.ed_host);
        show_edit(g_ui.edit_port, 0, g_lo.ed_port);
        show_edit(g_ui.edit_media, 0, g_lo.ed_media);
        show_edit(g_ui.edit_ssid, 0, g_lo.ed_ssid);
        show_edit(g_ui.edit_pass, 0, g_lo.ed_pass);
        show_edit(g_ui.edit_bt, 0, g_lo.ed_bt);
        place_mon_combo();
        return;
    }
    show_edit(g_ui.edit_host, base && rect_onscreen(g_lo.ed_host) &&
              !(dg && rect_overlap(g_lo.ed_host, g_lo.diag_panel)), g_lo.ed_host);
    show_edit(g_ui.edit_port, base && g_ui.advanced_open && rect_onscreen(g_lo.ed_port) &&
              !(dg && rect_overlap(g_lo.ed_port, g_lo.diag_panel)), g_lo.ed_port);
    show_edit(g_ui.edit_media, base && g_ui.advanced_open && rect_onscreen(g_lo.ed_media) &&
              !(dg && rect_overlap(g_lo.ed_media, g_lo.diag_panel)), g_lo.ed_media);
    show_edit(g_ui.edit_ssid, base_direct && rect_onscreen(g_lo.ed_ssid) &&
              !(dg && rect_overlap(g_lo.ed_ssid, g_lo.diag_panel)), g_lo.ed_ssid);
    show_edit(g_ui.edit_pass, base_direct && rect_onscreen(g_lo.ed_pass) &&
              !(dg && rect_overlap(g_lo.ed_pass, g_lo.diag_panel)), g_lo.ed_pass);
    show_edit(g_ui.edit_bt, bt_edit && rect_onscreen(g_lo.ed_bt) &&
              !(dg && rect_overlap(g_lo.ed_bt, g_lo.diag_panel)), g_lo.ed_bt);
    place_mon_combo();
}

/* ------------------------------------------------------------ 键盘焦点 / 无障碍 */
/* 自绘控件不是原生子窗口，键盘焦点由这份 UI 状态跟踪；Tab 顺序与读屏子项都
 * 来自 ui_a11y_build 的同一份清单。原生 EDIT / COMBOBOX 仍由系统处理编辑键。 */
static HWND focus_child_hwnd(int id)
{
    switch (id) {
    case ID_EDIT_HOST: return g_ui.edit_host;
    case ID_EDIT_PORT: return g_ui.edit_port;
    case ID_EDIT_MEDIA: return g_ui.edit_media;
    case ID_EDIT_SSID: return g_ui.edit_ssid;
    case ID_EDIT_PASS: return g_ui.edit_pass;
    case ID_EDIT_BT: return g_ui.edit_bt;
    case ID_MON_DEVICE: return g_ui.cb_mon_device;
    default: return NULL;
    }
}

static int focus_id_is_titlebar(int id)
{
    return id == ID_SETTINGS || id == ID_THEME || id == ID_MIN || id == ID_MAX || id == ID_CLOSE;
}

static int focus_id_is_footer(int id)
{
    return id == ID_DIAG || id == ID_COPYDIAG;
}

static void ui_reveal_control(int id)
{
    RECT r;
    int changed = 0;
    if (!id || focus_id_is_titlebar(id) || focus_id_is_footer(id)) return;
    if (!ui_a11y_rect(id, &r)) return;
    if (g_ui.settings_open) {
        RECT body = g_lo.set_body;
        if (r.bottom <= body.top || r.top >= body.bottom) return;
        if (r.top < body.top) {
            g_ui.settings_scroll -= (body.top - r.top) + sd(4);
            changed = 1;
        } else if (r.bottom > body.bottom) {
            g_ui.settings_scroll += (r.bottom - body.bottom) + sd(4);
            changed = 1;
        }
        if (changed) {
            if (g_ui.settings_scroll < 0) g_ui.settings_scroll = 0;
            if (g_ui.settings_scroll > g_lo.set_max_scroll) g_ui.settings_scroll = g_lo.set_max_scroll;
            ui_layout_compute();
            place_edits();
            g_dirty = 1;
            InvalidateRect(g_ui.hwnd, NULL, FALSE);
        }
        return;
    }
    if (g_ui.diag_open) return;
    {
        RECT clip = g_lo.console_clip;
        if (r.top >= clip.top && r.bottom <= clip.bottom
            && r.left >= clip.left && r.right <= clip.right)
            return;
        if (r.top < clip.top) g_ui.scroll_y -= (clip.top - r.top);
        else if (r.bottom > clip.bottom) g_ui.scroll_y += (r.bottom - clip.bottom);
        if (r.left < clip.left) g_ui.scroll_x -= (clip.left - r.left);
        else if (r.right > clip.right) g_ui.scroll_x += (r.right - clip.right);
        if (g_ui.scroll_y < 0) g_ui.scroll_y = 0;
        if (g_ui.scroll_x < 0) g_ui.scroll_x = 0;
        ui_layout_compute();
        place_edits();
        g_dirty = 1;
        InvalidateRect(g_ui.hwnd, NULL, FALSE);
    }
}

void ui_focus_control(int id, int by_keyboard)
{
    HWND child;
    if (!id) return;
    g_ui.focus_id = id;
    g_ui.kbd_focus = by_keyboard ? 1 : 0;
    ui_reveal_control(id);
    child = focus_child_hwnd(id);
    if (child) {
        if (IsWindowVisible(child) && IsWindowEnabled(child) && GetFocus() != child)
            SetFocus(child);
    } else if (GetFocus() != g_ui.hwnd) {
        SetFocus(g_ui.hwnd);
    }
    ui_a11y_notify_focus(id);
    g_dirty = 1;
    if (g_ui.hwnd) InvalidateRect(g_ui.hwnd, NULL, FALSE);
}

static void ui_gain_set_db10(int db10)
{
    if (db10 < GAIN_DB10_MIN) db10 = GAIN_DB10_MIN;
    if (db10 > ui_gain_db10_max()) db10 = ui_gain_db10_max();
    if (db10 == g_ui.gain_db10) return;
    g_ui.gain_db10 = db10;
    eng_set_gain_db(g_ui.gain_db10);
    g_ui.prefs.gain_db10 = g_ui.gain_db10;
    prefs_mark_dirty();
    g_dirty = 1;
    ui_a11y_notify_value();
    if (g_ui.hwnd) InvalidateRect(g_ui.hwnd, NULL, FALSE);
}

static void ui_monitor_vol_set(int pct)
{
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    if (pct == g_ui.mon.volume) return;
    monitor_volume(pct);
    g_ui.mon.volume = pct;
    g_ui.prefs.monitor_volume = pct;
    prefs_mark_dirty();
    g_dirty = 1;
    ui_a11y_notify_value();
    if (g_ui.hwnd) InvalidateRect(g_ui.hwnd, NULL, FALSE);
}

static void ui_scroll_by_key(int vk)
{
    RECT c = g_lo.console_clip;
    int page = (c.bottom - c.top) - sd(48);
    int v = g_ui.scroll_y;
    if (page < sd(80)) page = sd(80);
    if (vk == VK_UP) v -= sd(48);
    else if (vk == VK_DOWN) v += sd(48);
    else if (vk == VK_PRIOR) v -= page;
    else if (vk == VK_NEXT) v += page;
    else if (vk == VK_HOME) v = 0;
    else if (vk == VK_END) v = g_lo.max_scroll_y;
    else return;
    if (v < 0) v = 0;
    if (v > g_lo.max_scroll_y) v = g_lo.max_scroll_y;
    if (v == g_ui.scroll_y) return;
    g_ui.scroll_y = v;
    ui_layout_compute();
    place_edits();
    g_dirty = 1;
    InvalidateRect(g_ui.hwnd, NULL, FALSE);
}

static int ui_slider_key(int vk)
{
    if (g_ui.focus_id == ID_SLIDER) {
        int pos = ui_gain_pos(g_ui.gain_db10);
        int delta = 0;
        if (vk == VK_RIGHT || vk == VK_UP) delta = 25;
        else if (vk == VK_LEFT || vk == VK_DOWN) delta = -25;
        else if (vk == VK_PRIOR) delta = 100;
        else if (vk == VK_NEXT) delta = -100;
        else if (vk == VK_HOME) pos = 0;
        else if (vk == VK_END) pos = 1000;
        else return 0;
        if (delta) pos += delta;
        if (pos < 0) pos = 0;
        if (pos > 1000) pos = 1000;
        ui_gain_set_db10(ui_pos_to_db10(pos));
        return 1;
    }
    if (g_ui.focus_id == ID_MON_VOL) {
        int pct = g_ui.mon.volume;
        if (vk == VK_RIGHT || vk == VK_UP) pct += 5;
        else if (vk == VK_LEFT || vk == VK_DOWN) pct -= 5;
        else if (vk == VK_PRIOR) pct += 10;
        else if (vk == VK_NEXT) pct -= 10;
        else if (vk == VK_HOME) pct = 0;
        else if (vk == VK_END) pct = 100;
        else return 0;
        ui_monitor_vol_set(pct);
        return 1;
    }
    return 0;
}

static int ui_radio_key(int vk)
{
    int id = g_ui.focus_id;
    int dir = 0;
    if (vk == VK_LEFT || vk == VK_UP) dir = -1;
    else if (vk == VK_RIGHT || vk == VK_DOWN) dir = 1;
    if (!dir) return 0;
    if (id >= ID_TRANS0 && id <= ID_TRANS3) {
        int n = id - ID_TRANS0 + dir;
        if (ui_session_locked() || n < 0 || n > 3) return 1;
        if (n != id - ID_TRANS0) {
            ui_on_click(ID_TRANS0 + n, 0, 0);
            ui_focus_control(ID_TRANS0 + n, 1);
        }
        return 1;
    }
    if (!ui_session_locked() && g_ui.advanced_open
        && g_ui.transport == TRANSPORT_MODE_WIFI) {
        if (id >= ID_RATE0 && id <= ID_RATE2) {
            int n = id - ID_RATE0 + dir;
            if (n >= 0 && n <= 2 && n != id - ID_RATE0) {
                ui_on_click(ID_RATE0 + n, 0, 0);
                ui_focus_control(ID_RATE0 + n, 1);
            }
            return 1;
        }
        if (id >= ID_BUF0 && id <= ID_BUF2) {
            int n = id - ID_BUF0 + dir;
            if (n >= 0 && n <= 2 && n != id - ID_BUF0) {
                ui_on_click(ID_BUF0 + n, 0, 0);
                ui_focus_control(ID_BUF0 + n, 1);
            }
            return 1;
        }
    }
    if (!ui_session_locked() && g_ui.transport == TRANSPORT_MODE_DIRECT) {
        if (id >= ID_ADAPTER0 && id < ID_ADAPTER0 + 8) {
            int idx = id - ID_ADAPTER0, n = idx + dir;
            while (n >= 0 && n < g_lo.adapter_row_count && n < 8) {
                UiDirectAdapter a;
                ui_direct_adapter_get(n, &a);
                if (ui_direct_adapter_selectable(&a)) {
                    ui_on_click(ID_ADAPTER0 + n, 0, 0);
                    ui_focus_control(ID_ADAPTER0 + n, 1);
                    break;
                }
                n += dir;
            }
            return 1;
        }
    }
    if (!ui_session_locked() && g_ui.transport == TRANSPORT_MODE_BLUETOOTH
        && id >= ID_BT_DEV0 && id < ID_BT_DEV0 + UI_BT_MAX_PAIRED) {
        int n = id - ID_BT_DEV0 + dir;
        if (n >= 0 && n < g_lo.bt_dev_count && n < UI_BT_MAX_PAIRED) {
            ui_on_click(ID_BT_DEV0 + n, 0, 0);
            ui_focus_control(ID_BT_DEV0 + n, 1);
        }
        return 1;
    }
    if (!ui_session_locked() && g_ui.transport == TRANSPORT_MODE_USB
        && id >= ID_USB_DEV0 && id < ID_USB_DEV0 + UI_USB_MAX_DEVICES) {
        int n = id - ID_USB_DEV0 + dir;
        if (n >= 0 && n < g_lo.usb_dev_count && n < UI_USB_MAX_DEVICES) {
            ui_on_click(ID_USB_DEV0 + n, 0, 0);
            ui_focus_control(ID_USB_DEV0 + n, 1);
        }
        return 1;
    }
    return 0;
}

/* 键盘激活：Space/Enter 与 MSAA 默认动作共用。滑杆由方向键调整，不走点击。 */
void ui_activate_control(int id)
{
    if (!id) return;
    if (id == ID_SLIDER || id == ID_MON_VOL) return;
    if (focus_child_hwnd(id)) {
        ui_focus_control(id, g_ui.kbd_focus);
        if (id == ID_MON_DEVICE && g_ui.cb_mon_device)
            SendMessageW(g_ui.cb_mon_device, CB_SHOWDROPDOWN, TRUE, 0);
        return;
    }
    ui_on_click(id, 0, 0);
}

/* 主窗口与其原生子窗口共享的键盘处理；返回 1 表示已消费。 */
static int ui_handle_keydown(WPARAM vk)
{
    int focus = g_ui.focus_id;
    int on_child = focus_child_hwnd(focus) != NULL;
    int shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    int ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;

    if (vk == 'C' && ctrl) {
        copy_log_snapshot();
        g_dirty = 1;
        InvalidateRect(g_ui.hwnd, NULL, FALSE);
        return 1;
    }
    if (vk == VK_TAB) {
        int nxt = ui_a11y_focus_step(focus, shift ? -1 : 1);
        if (nxt) ui_focus_control(nxt, 1);
        return 1;
    }
    if (vk == VK_ESCAPE) {
        if (ui_help_is_open()) { ui_help_close(); return 1; }
        if (g_ui.settings_open) { ui_on_click(ID_SETTINGS_CLOSE, 0, 0); return 1; }
        if (g_ui.diag_open) { ui_on_click(ID_DIAG_CLOSE, 0, 0); return 1; }
        return 0;
    }
    if (vk == VK_RETURN || vk == VK_SPACE) {
        if (on_child) {
            if (focus == ID_MON_DEVICE) return 0;   /* 下拉框自己处理 Enter/Space */
            if (vk == VK_RETURN && !g_ui.settings_open && !g_ui.diag_open) {
                toggle_connection();
                return 1;
            }
            return 0;
        }
        if (focus) {
            ui_activate_control(focus);
            return 1;
        }
        if (vk == VK_RETURN && !g_ui.settings_open && !g_ui.diag_open) {
            toggle_connection();
            return 1;
        }
        return 0;
    }
    if (on_child) return 0;             /* 编辑框与下拉自己处理方向键 */
    if (ui_slider_key((int)vk)) return 1;
    if (ui_radio_key((int)vk)) return 1;
    if (!focus || focus == ID_NONE) {
        if (vk == VK_UP || vk == VK_DOWN || vk == VK_PRIOR || vk == VK_NEXT
            || vk == VK_HOME || vk == VK_END) {
            ui_scroll_by_key((int)vk);
            return 1;
        }
    }
    return 0;
}

/* 消息循环先处理主窗口及其 EDIT/COMBOBOX 子窗口的 Tab/Esc/Enter：
 * 编辑框会吞掉这些键，需在派发前交回键盘焦点模型。 */
static int ui_preprocess_key(MSG *m)
{
    HWND root;
    if (!m || m->message != WM_KEYDOWN || !g_ui.hwnd) return 0;
    if (m->hwnd == g_ui.hwnd) return ui_handle_keydown(m->wParam);
    root = m->hwnd ? GetAncestor(m->hwnd, GA_ROOT) : NULL;
    if (root != g_ui.hwnd) return 0;
    if (m->hwnd == g_ui.cb_mon_device) {
        if (SendMessageW(m->hwnd, CB_GETDROPPEDSTATE, 0, 0)) return 0;
        if (m->wParam == VK_TAB || m->wParam == VK_ESCAPE || m->wParam == VK_RETURN)
            return ui_handle_keydown(m->wParam);
        return 0;
    }
    {
        int cid = GetDlgCtrlID(m->hwnd);
        if (cid >= 100 && cid <= 105) {
            if (m->wParam == VK_TAB || m->wParam == VK_ESCAPE || m->wParam == VK_RETURN)
                return ui_handle_keydown(m->wParam);
        }
    }
    return 0;
}

/* ---------------------------------------------------- 主栏监听输出设备下拉 */
/* 只缓存当前枚举结果用于下拉显示；真正的选择与工作设备由 monitor_snapshot 报告。 */
static void monitor_combo_build(void)
{
    MonitorStatus s;
    HWND cb = g_ui.cb_mon_device;
    int i, selected = 0;
    if (!cb) return;
    monitor_snapshot(&s);
    SendMessageW(cb, CB_RESETCONTENT, 0, 0);
    SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)L"跟随系统默认");
    for (i = 0; i < g_mon_device_count; i++) {
        SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)g_mon_devices[i].name);
        if (s.selected_id[0] && !wcscmp(s.selected_id, g_mon_devices[i].id))
            selected = i + 1;
    }
    if (s.selected_id[0] && !selected) {
        SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)L"已选设备当前不可用（保留选择）");
        selected = g_mon_device_count + 1;
    }
    SendMessageW(cb, CB_SETCURSEL, selected, 0);
}

static void monitor_combo_sync(void)
{
    MonitorStatus s;
    HWND cb = g_ui.cb_mon_device;
    int i, selected = 0, cur;
    if (!cb) return;
    monitor_snapshot(&s);
    if (s.selected_id[0]) {
        int found = 0;
        for (i = 0; i < g_mon_device_count; i++)
            if (!wcscmp(s.selected_id, g_mon_devices[i].id)) {
                selected = i + 1;
                found = 1;
                break;
            }
        if (!found) selected = g_mon_device_count + 1; /* 追加的「不可用（保留选择）」行 */
    }
    cur = (int)SendMessageW(cb, CB_GETCURSEL, 0, 0);
    if (cur != selected) SendMessageW(cb, CB_SETCURSEL, selected, 0);
}

/* 重新枚举系统播放端点；列表不变时不重建下拉，避免打断正在使用的控件。 */
static void monitor_combo_refresh(int force)
{
    MonitorDevice list[MON_MAX_DEVICES];
    MonitorStatus s;
    HWND cb = g_ui.cb_mon_device;
    int n, i, changed;
    if (!cb) return;
    if (!force && SendMessageW(cb, CB_GETDROPPEDSTATE, 0, 0)) return;
    n = monitor_devices(list, MON_MAX_DEVICES);
    if (n < 0) n = 0;
    if (n > MON_MAX_DEVICES) n = MON_MAX_DEVICES;
    changed = (n != g_mon_device_count);
    if (!changed) {
        for (i = 0; i < n; i++) {
            if (wcscmp(list[i].id, g_mon_devices[i].id) ||
                wcscmp(list[i].name, g_mon_devices[i].name)) {
                changed = 1;
                break;
            }
        }
    }
    if (changed) {
        memcpy(g_mon_devices, list, (size_t)n * sizeof(MonitorDevice));
        g_mon_device_count = n;
    }
    monitor_snapshot(&s);
    if (changed || force || wcscmp(g_mon_last_selected, s.selected_id)) {
        lstrcpynW(g_mon_last_selected, s.selected_id, MON_DEVICE_ID);
        monitor_combo_build();
    } else {
        monitor_combo_sync();
    }
}

static void focus_field(UiWifiField field)
{
    HWND target = NULL;
    if (field == UI_FIELD_NONE) return;
    if (field == UI_FIELD_PORT || field == UI_FIELD_MEDIA) g_ui.advanced_open = 1;
    if (field == UI_FIELD_BT_MANUAL) {
        g_ui.bt_manual = 1;
        g_ui.advanced_open = 1;
    }
    ui_layout_compute();
    place_edits();
    if (field == UI_FIELD_HOST) target = g_ui.edit_host;
    else if (field == UI_FIELD_PORT) target = g_ui.edit_port;
    else if (field == UI_FIELD_MEDIA) target = g_ui.edit_media;
    else if (field == UI_FIELD_BT_MANUAL) target = g_ui.edit_bt;
    if (target && IsWindowVisible(target)) {
        SetFocus(target);
        SendMessageW(target, EM_SETSEL, 0, -1);
    }
    g_dirty = 1;
}

static void focus_direct_field(UiDirectField field)
{
    HWND target = NULL;
    if (field == UI_DIRECT_FIELD_NONE) return;
    ui_layout_compute();
    place_edits();
    if (field == UI_DIRECT_FIELD_SSID) target = g_ui.edit_ssid;
    else if (field == UI_DIRECT_FIELD_PASS) target = g_ui.edit_pass;
    if (target && IsWindowVisible(target)) {
        SetFocus(target);
        SendMessageW(target, EM_SETSEL, 0, -1);
    }
    g_dirty = 1;
}

/* ---------------------------------------------------------------- 连接 */
static int connect_session(void)
{
    UiWifiValidation v;
    UiBluetoothView bt;
    UiUsbView us;
    char host[256] = { 0 };
    int port = 8125, media_port = 0;
    if (g_ui.running) return 0;
    if (g_ui.drv.state != DRV_READY) return 0;
    if (g_ui.transport == TRANSPORT_MODE_WIFI) {
        ui_current_wifi_validation(&v);
        if (!v.ok) {
            focus_field(v.first_bad);
            return 0;
        }
        snprintf(host, sizeof(host), "%s", v.host_utf8);
        port = v.port;
        media_port = v.media_port;
    } else if (g_ui.transport == TRANSPORT_MODE_BLUETOOTH) {
        ui_current_bt_view(&bt);
        if (!bt.ready) {
            if (bt.focus_manual) focus_field(UI_FIELD_BT_MANUAL);
            return 0;
        }
        snprintf(host, sizeof(host), "%s", bt.endpoint);
        port = 8125;                     /* 蓝牙 RFCOMM 不需要用户填端口 */
        media_port = 0;
    } else if (g_ui.transport == TRANSPORT_MODE_USB) {
        ui_current_usb_view(&us);
        if (!us.ready) return 0;
        WideCharToMultiByte(CP_UTF8, 0, us.selected_serial, -1, host, (int)sizeof(host), NULL, NULL);
        port = 8125;                     /* ADB forward 由连接层处理，界面不显示端口 */
        media_port = 0;
    } else {
        return 0;
    }
    if (g_ui.transport == TRANSPORT_MODE_WIFI) {
        wcsncpy(g_ui.prefs.wifi_host, g_ui.form_host, 255);
        g_ui.prefs.wifi_host[255] = 0;
        wcsncpy(g_ui.prefs.wifi_port, g_ui.form_port, 31);
        g_ui.prefs.wifi_port[31] = 0;
        prefs_mark_dirty();
    } else if (g_ui.transport == TRANSPORT_MODE_BLUETOOTH) {
        wchar_t endpoint_w[16];
        widen_ascii(bt.endpoint, endpoint_w, 16);
        wcsncpy(g_ui.prefs.bt_addr, endpoint_w, 15);
        g_ui.prefs.bt_addr[15] = 0;
        if (wcscmp(bt.target, endpoint_w) != 0)
            wcsncpy(g_ui.prefs.bt_name, bt.target, 127);
        else
            g_ui.prefs.bt_name[0] = 0;
        g_ui.prefs.bt_name[127] = 0;
        prefs_mark_dirty();
    }
    g_ui.error = 0;
    {
        EngLaunch launch;
        char err[256] = { 0 };
        if (!eng_launch_init(&launch, g_ui.transport, host, port, media_port,
                             rate_of(g_ui.seg_rate), buf_ms_of(g_ui.buf_idx), g_ui.gain_db10,
                             g_args.feed_write ? DEV_FEED_WRITE : DEV_FEED_IOCTL,
                             err, sizeof(err))) {
            ui_log_add(err[0] ? err : "启动单构造失败", 1);
            g_ui.error = 1;
            g_dirty = 1;
            return 0;
        }
        g_ui.running = eng_start(&launch, err, sizeof(err));
        if (!g_ui.running) {
            char line[360];
            snprintf(line, sizeof(line), "启动引擎失败：%s", err[0] ? err : "(无)");
            ui_log_add(line, 1);
            g_ui.error = 1;
            g_dirty = 1;
            return 0;
        }
        ui_meter_reset();
        eng_snapshot(&g_ui.st);          /* 立即拿到真实的新会话快照，避免旧终态闪回 */
        g_ui.st_disp = g_ui.st;
        ui_log_add("正在建立会话…", 0);
    }
    g_dirty = 1;
    return 1;
}

/* 手机建组、电脑加入：只用表单里的组名/口令与所选无线网卡，经 join_session
 * 完成 WPA2-PSK 加入和 P2P 地址绑定；口令只在内存，绝不写日志。 */
static int start_direct_join(void)
{
    UiDirectValidation v;
    MicJoinSessionConfig cfg;
    char err[256] = {0};
    if (g_ui.running || g_ui.transport != TRANSPORT_MODE_DIRECT) return 0;
    if (g_ui.drv.state != DRV_READY) return 0;
    ui_log_add_secret_w(g_ui.form_pass);
    ui_current_direct_validation(&v);
    if (!v.ok) {
        focus_direct_field(v.first_bad);
        g_dirty = 1;
        return 0;
    }
    if (v.selected < 0 || v.selected >= g_direct_count) return 0;
    wcsncpy(g_ui.prefs.direct_group, g_ui.form_ssid, 95);
    g_ui.prefs.direct_group[95] = 0;
    prefs_mark_dirty();              /* 只记组名提示；口令始终只在内存/系统 WLAN 配置 */
    mic_join_session_config_init(&cfg);
    snprintf(cfg.ssid, sizeof(cfg.ssid), "%s", v.ssid_utf8);
    snprintf(cfg.passphrase, sizeof(cfg.passphrase), "%s", v.passphrase_utf8);
    if (!WideCharToMultiByte(CP_UTF8, 0, g_direct_adapters[v.selected].name, -1,
                             cfg.interface_name, (int)sizeof(cfg.interface_name), NULL, NULL)) {
        SecureZeroMemory(cfg.passphrase, sizeof(cfg.passphrase));
        snprintf(g_ui.direct_error, sizeof(g_ui.direct_error), "%s", "所选网卡名称无法转换");
        ui_log_add("所选网卡名称无法转换", 1);
        g_ui.error = 1;
        g_dirty = 1;
        return 0;
    }
    /* 无线直连第一版不暴露端口/采样率表单：沿用已验证的默认值，仅本地增益与灌音方式跟随会话。 */
    cfg.gain_db10 = g_ui.gain_db10;
    cfg.feed = g_args.feed_write ? DEV_FEED_WRITE : DEV_FEED_IOCTL;
    g_ui.error = 0;
    g_ui.direct_error[0] = 0;
    if (!mic_join_session_start(&cfg, err, sizeof(err))) {
        SecureZeroMemory(cfg.passphrase, sizeof(cfg.passphrase));
        snprintf(g_ui.direct_error, sizeof(g_ui.direct_error), "%s",
                 err[0] ? err : "无法开始加入手机组");
        ui_log_add(g_ui.direct_error, 1);
        g_ui.error = 1;
        g_dirty = 1;
        return 0;
    }
    {
        char line[480];
        snprintf(line, sizeof(line), "正在加入手机无线直连组：%s（%s）",
                 cfg.ssid, cfg.interface_name);
        ui_log_add(line, 0);
    }
    SecureZeroMemory(cfg.passphrase, sizeof(cfg.passphrase));
    g_ui.running = 1;
    g_ui.error = 0;
    ui_meter_reset();
    eng_snapshot(&g_ui.st);
    g_ui.st_disp = g_ui.st;
    g_dirty = 1;
    return 1;
}

static int start_attempt_for_current(void)
{
    g_session_established = 0;
    if (g_ui.transport == TRANSPORT_MODE_DIRECT) return start_direct_join();
    return connect_session();
}

/* 取消当前正在尝试的那一次连接（自动重连被取消/关闭时用）；等待中无需调用。 */
static void stop_current_attempt_for_cancel(void)
{
    if (!g_ui.running) return;
    if (g_ui.transport == TRANSPORT_MODE_DIRECT) {
        mic_join_session_stop();
        refresh_direct_adapters();
    } else {
        eng_stop();
    }
    g_ui.running = 0;
    if (g_ui.mute) { g_ui.mute = 0; eng_set_mute(0); }
}

static void cancel_auto_reconnect(ArCancelReason reason)
{
    int was_trying;
    if (!ar_is_active(&g_ui.rc)) return;
    was_trying = ar_is_trying(&g_ui.rc);
    ar_cancel(&g_ui.rc, reason);
    if (was_trying) stop_current_attempt_for_cancel();
    g_session_established = 0;
    g_startup_attempt_active = 0;
    g_ui.error = 1;
    g_ui.error_kind = (reason == AR_CANCEL_SETTING) ? UI_ERR_RECONNECT_DISABLED
                                                    : UI_ERR_RECONNECT_CANCELED;
    ui_log_add(reason == AR_CANCEL_SETTING
                   ? "已关闭「会话中断后自动重连」，停止重试"
                   : "已取消自动重连，连接保持断开", 0);
    g_dirty = 1;
}

static void reconnect_attempt_failed_now(uint64_t now)
{
    int attempt = g_ui.rc.attempt;
    int more = ar_attempt_failed(&g_ui.rc, now);
    if (more) {
        char line[192];
        int secs = (int)((g_ui.rc.wait_ms + 999) / 1000);
        snprintf(line, sizeof(line), "自动重连：第 %d 次没有接上，约 %d 秒后再试",
                 attempt, secs);
        ui_log_add(line, 0);
        g_ui.error = 0;
        g_ui.error_kind = UI_ERR_NONE;
    } else {
        ui_log_add("自动重连 3 次都没有接上，已停止重试", 1);
        g_ui.error = 1;
        g_ui.error_kind = UI_ERR_RECONNECT_EXHAUSTED;
    }
    g_dirty = 1;
}

/* 所有「会话自己结束」的统一入口：区分手动停止、启动一次性尝试、自动重连尝试与
 * 真正的意外断线；只有最后一种且开关开启才交给 AutoReconnect。 */
static void on_session_ended(int is_error, uint64_t now)
{
    int established = g_session_established;
    (void)is_error;
    g_session_established = 0;
    if (ar_is_trying(&g_ui.rc)) {
        reconnect_attempt_failed_now(now);
        return;
    }
    if (g_startup_attempt_active) {
        g_startup_attempt_active = 0;
        startup_once_result(&g_startup_once, 0);
        g_ui.error = 1;
        g_ui.error_kind = UI_ERR_STARTUP_FAILED;
        ui_log_add("启动时的一次自动连接没有成功，已停止自动尝试；请手动重试", 1);
        g_dirty = 1;
        return;
    }
    if (ar_on_session_end(&g_ui.rc, AR_END_UNEXPECTED, established, now)) {
        g_ui.error = 0;
        g_ui.error_kind = UI_ERR_NONE;
        ui_log_add("连接意外中断，开始自动重连：最多 3 次，可以随时取消", 0);
    } else {
        g_ui.error = 1;
        g_ui.error_kind = UI_ERR_NONE;
    }
    g_dirty = 1;
}

static void reconnect_poll_and_start(uint64_t now)
{
    if (g_ui.rc.state != AR_ST_WAITING) return;
    if (!ar_poll(&g_ui.rc, now)) return;
    {
        char line[128];
        snprintf(line, sizeof(line), "自动重连：第 %d/%d 次尝试",
                 g_ui.rc.attempt, AR_MAX_ATTEMPTS);
        ui_log_add(line, 0);
    }
    g_ui.error = 0;
    g_ui.error_kind = UI_ERR_NONE;
    g_session_established = 0;
    g_startup_attempt_active = 0;
    if (!start_attempt_for_current())
        reconnect_attempt_failed_now(now);
    g_dirty = 1;
}

/* 唯一主操作：连接/重试、取消、断开都从现有状态派生后走这里。 */
static void toggle_connection(void)
{
    if (ar_is_active(&g_ui.rc)) {
        cancel_auto_reconnect(AR_CANCEL_USER);
        return;
    }
    if (g_ui.running) {
        if (g_ui.transport == TRANSPORT_MODE_DIRECT) {
            MicJoinSessionStatus before;
            int was_active;
            mic_join_session_status(&before);
            was_active = before.phase == MIC_JOIN_SESSION_ACTIVE
                         || g_ui.st.state == ST_HANDSHAKE
                         || g_ui.st.state == ST_STREAMING;
            mic_join_session_stop(); /* 取消/断开; worker 停止引擎并只回滚本次尝试 */
            g_ui.running = 0;
            g_ui.error = 0;
            g_ui.error_kind = UI_ERR_NONE;
            g_ui.direct_error[0] = 0;
            if (g_ui.mute) { g_ui.mute = 0; eng_set_mute(0); }
            ar_on_session_end(&g_ui.rc, AR_END_MANUAL, 1, ui_now_ms());
            g_session_established = 0;
            g_startup_attempt_active = 0;
            ui_log_add(was_active ? "已断开无线直连" : "已取消加入", 0);
            refresh_direct_adapters();
            g_dirty = 1;
            return;
        }
        int was_streaming = (g_ui.st.state == ST_STREAMING);
        eng_stop();
        g_ui.running = 0;
        g_ui.error = 0;
        g_ui.error_kind = UI_ERR_NONE;
        if (g_ui.mute) {
            g_ui.mute = 0;
            eng_set_mute(0);
        }
        ar_on_session_end(&g_ui.rc, AR_END_MANUAL, 1, ui_now_ms());
        g_session_established = 0;
        g_startup_attempt_active = 0;
        ui_log_add(was_streaming ? "已断开连接" : "已取消连接", 0);
        g_dirty = 1;
        return;
    }
    if (g_ui.drv.state != DRV_READY) return;
    if (g_ui.transport == TRANSPORT_MODE_DIRECT) {
        ar_reset_outcome(&g_ui.rc);
        g_ui.error_kind = UI_ERR_NONE;
        g_startup_attempt_active = 0;
        g_session_established = 0;
        start_direct_join();
        return;
    }
    if (g_ui.transport == TRANSPORT_MODE_BLUETOOTH || g_ui.transport == TRANSPORT_MODE_USB) {
        ar_reset_outcome(&g_ui.rc);
        g_ui.error_kind = UI_ERR_NONE;
        g_startup_attempt_active = 0;
        g_session_established = 0;
        connect_session();
        return;
    }
    if (g_ui.transport != TRANSPORT_MODE_WIFI) return;
    {
        UiWifiValidation v;
        ui_current_wifi_validation(&v);
        if (!v.ok) {
            focus_field(v.first_bad);
            return;
        }
    }
    ar_reset_outcome(&g_ui.rc);
    g_ui.error_kind = UI_ERR_NONE;
    g_startup_attempt_active = 0;
    g_session_established = 0;
    connect_session();
}

/* ------------------------------------------------- 驱动安装/卸载转发 */
static void request_driver_uninstall(void)
{
    if (!drvbridge_launch(DRVOP_UNINSTALL, g_args.driver_pack)) {
        ui_log_add(drvbridge_last_error(), 1);
        ui_log_add("提示：把 womic-drvinst.exe 放在本程序同一目录即可安装驱动", 0);
        g_dirty = 1;
        return;
    }
    ui_log_add("已启动驱动安装器卸载驱动…", 0);
    if (g_ui.drv.state == DRV_ERROR) g_ui.drv.state = DRV_UNKNOWN;
    g_dirty = 1;
}

/* 安装是真的异步任务：drvbridge 用 CreateProcess / ShellExecuteEx("runas") 启动
 * 真正的 womic-drvinst.exe，并在进程退出时把退出码交回来。这里只把任务状态
 * 投影成 DrvState；没有任何「模拟推进」台阶。 */
static void start_driver_install(void)
{
    if (g_ui.drv.state == DRV_INSTALLING || g_ui.drv.state == DRV_WAIT_UAC
        || g_ui.drv.state == DRV_WRITING)
        return;
    if (!drvbridge_job_start(DRVOP_INSTALL, g_args.driver_pack)) {
        g_ui.drv.state = DRV_ERROR;
        ui_log_add(drvbridge_last_error(), 1);
        ui_log_add("提示：把 womic-drvinst.exe 放在本程序同一目录即可安装驱动", 0);
        g_dirty = 1;
        return;
    }
    g_ui.drv.state = DRV_INSTALLING;
    ui_log_add("正在启动驱动安装程序…", 0);
    g_dirty = 1;
}

/* 安装器退出后只信真实检测结果：就绪 / 需要重启 / 错误，绝不把退出码 0
 * 当成「驱动已就绪」。 */
static void finish_driver_job(const DrvJobStatus *js)
{
    DrvStatus d;
    drv_detect(&d, 1);
    if (d.state == DRV_READY) {
        g_ui.drv = d;
        ui_log_add("驱动安装完成：虚拟麦克风已就绪", 2);
    } else if (d.state == DRV_NEED_REBOOT) {
        g_ui.drv = d;
        ui_log_add("驱动已写入；需要重启电脑后再重新检查", 0);
    } else {
        char line[360];
        g_ui.drv = d;
        g_ui.drv.state = DRV_ERROR;
        if (js->exit_code != 0)
            snprintf(line, sizeof(line),
                     "驱动安装失败（安装器退出码 %d）；可重新安装或查看排查",
                     js->exit_code);
        else
            snprintf(line, sizeof(line),
                     "安装器已退出，但检测仍未发现可用驱动；可重新安装或查看排查");
        ui_log_add(line, 1);
    }
    g_dirty = 1;
}

static void poll_driver_job(void)
{
    DrvJobStatus js;
    if (!drvbridge_job_snapshot(&js)) return;
    switch (js.state) {
    case DRVJOB_STARTING:
        if (g_ui.drv.state != DRV_INSTALLING) {
            g_ui.drv.state = DRV_INSTALLING;
            g_dirty = 1;
        }
        break;
    case DRVJOB_WAIT_UAC:
        if (g_ui.drv.state != DRV_WAIT_UAC) {
            g_ui.drv.state = DRV_WAIT_UAC;
            ui_log_add("驱动安装器：正在等待 Windows 权限提示（UAC）…", 0);
            g_dirty = 1;
        }
        break;
    case DRVJOB_RUNNING:
        if (g_ui.drv.state != DRV_WRITING) {
            g_ui.drv.state = DRV_WRITING;
            ui_log_add("驱动安装器正在写入…", 0);
            g_dirty = 1;
        }
        break;
    case DRVJOB_DONE: {
        char line[128];
        if (js.exit_code != 0)
            snprintf(line, sizeof(line), "驱动安装器已退出（退出码 %d）", js.exit_code);
        else
            snprintf(line, sizeof(line), "驱动安装器已退出");
        ui_log_add(line, 0);
        finish_driver_job(&js);
        drvbridge_job_reset();
        break;
    }
    case DRVJOB_FAILED: {
        char line[420];
        snprintf(line, sizeof(line), "驱动安装失败：%s",
                 js.error[0] ? js.error : "未知原因");
        g_ui.drv.state = DRV_ERROR;
        ui_log_add(line, 1);
        drvbridge_job_reset();
        g_dirty = 1;
        break;
    }
    default:
        break;
    }
}

static void open_sound_settings(void)
{
    HINSTANCE r = ShellExecuteW(g_ui.hwnd, L"open", L"ms-settings:sound",
                                NULL, NULL, SW_SHOWNORMAL);
    if ((INT_PTR)r <= 32) {
        ShellExecuteW(g_ui.hwnd, L"open", L"control.exe", L"mmsys.cpl", NULL, SW_SHOWNORMAL);
    }
}

static void recheck_driver(void)
{
    DrvStatus d;
    drv_detect(&d, 1);
    if (d.state != g_ui.drv.state) {
        g_ui.drv = d;
        ui_log_add(d.state == DRV_READY ? "虚拟麦克风已就绪" : "驱动状态变化", 0);
    } else {
        g_ui.drv = d;
        ui_log_add("驱动状态没有变化", 0);
    }
    g_dirty = 1;
    ui_layout_compute();
    place_edits();
}

/* ------------------------------------------------- 蓝牙 / USB 探测 */
static void bt_refresh(void)
{
    TransportDevice devs[UI_BT_MAX_PAIRED];
    int n, i, found = 0;
    char line[128];
    memset(devs, 0, sizeof(devs));
    n = transport_paired_devices(devs, UI_BT_MAX_PAIRED);
    if (n < 0) n = 0;
    if (n > UI_BT_MAX_PAIRED) n = UI_BT_MAX_PAIRED;
    for (i = 0; i < n; i++) g_ui.bt_devices[i] = devs[i];
    g_ui.bt_count = n;
    g_ui.bt_probed = 1;
    for (i = 0; i < n; i++) {
        if (g_ui.form_bt_addr[0] && wide_eq_ascii(g_ui.form_bt_addr, devs[i].address)) found = 1;
    }
    if (!found) {
        if (n > 0) widen_ascii(devs[0].address, g_ui.form_bt_addr, 16);
        else g_ui.form_bt_addr[0] = 0;
    }
    snprintf(line, sizeof(line), "蓝牙：找到 %d 台已配对设备", n);
    ui_log_add(line, 0);
}

static void usb_reconcile_selection(void)
{
    int n = g_ui.usb_probe.count;
    int i, found = 0;
    if (n < 0) n = 0;
    if (n > UI_USB_MAX_DEVICES) n = UI_USB_MAX_DEVICES;
    for (i = 0; i < n; i++)
        if (g_ui.form_usb_serial[0]
            && wide_eq_ascii(g_ui.form_usb_serial, g_ui.usb_probe.serials[i])) found = 1;
    if (!found) {
        if (n == 1) widen_ascii(g_ui.usb_probe.serials[0], g_ui.form_usb_serial, UI_USB_SERIAL_MAX);
        else g_ui.form_usb_serial[0] = 0;
    }
}

static DWORD WINAPI usb_probe_worker(LPVOID unused)
{
    TransportUsbProbe *p = (TransportUsbProbe *)calloc(1, sizeof(*p));
    (void)unused;
    if (p) {
        transport_usb_probe(p);
        if (!PostMessageW(g_ui.hwnd, WM_APP + 5, 0, (LPARAM)p)) free(p);
    } else {
        PostMessageW(g_ui.hwnd, WM_APP + 5, 0, 0);
    }
    return 0;
}

static void usb_probe_start(void)
{
    if (g_ui.usb_probe_busy || !g_ui.hwnd) return;
    if (g_usb_thread) { CloseHandle(g_usb_thread); g_usb_thread = NULL; }
    g_ui.usb_probe_busy = 1;
    g_usb_thread = CreateThread(NULL, 0, usb_probe_worker, NULL, 0, NULL);
    if (!g_usb_thread) g_ui.usb_probe_busy = 0;
    ui_log_add("USB：正在检查 ADB 与设备", 0);
}

static void open_bluetooth_settings(void)
{
    HINSTANCE r = ShellExecuteW(g_ui.hwnd, L"open", L"ms-settings:bluetooth", NULL, NULL, SW_SHOWNORMAL);
    if ((INT_PTR)r <= 32)
        ShellExecuteW(g_ui.hwnd, L"open", L"control.exe", L"bthprops.cpl", NULL, SW_SHOWNORMAL);
}

/* 第二实例 / 启动参数里的 12 位蓝牙地址作为「手动地址」预填，保持旧命令行用法。 */
static void bt_apply_external_host(const wchar_t *host)
{
    wchar_t norm[16], err[128];
    int ok = 0;
    if (!host || !host[0]) return;
    ui_bt_address_validate(host, norm, 16, err, 128, &ok);
    if (!ok) return;
    g_ui.bt_manual = 1;
    g_ui.advanced_open = 1;
    wcsncpy(g_ui.form_bt_manual, host, 63);
    g_ui.form_bt_manual[63] = 0;
    if (g_ui.edit_bt) SetWindowTextW(g_ui.edit_bt, g_ui.form_bt_manual);
}

/* ---------------------------------------------------------------- 滑动控件 */
static void slider_apply(int x)
{
    RECT s = g_lo.slider;
    int w = s.right - s.left;
    int pos;
    if (w <= 0) return;
    pos = (x - s.left) * 1000 / w;
    if (pos < 0) pos = 0;
    if (pos > 1000) pos = 1000;
    ui_gain_set_db10(ui_pos_to_db10(pos));
}

/* 监听音量：独立于本地增益的旁路音量，0..100，直接交给 monitor worker。 */
static void monitor_slider_apply(int x)
{
    RECT s = g_lo.slider_mon;
    int w = s.right - s.left;
    int pct;
    if (w <= 0) return;
    pct = (x - s.left) * 100 / w;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    ui_monitor_vol_set(pct);
}

/* 只在显示/布局相关字段变化时重绘，不把原始 message 或丢弃计数当状态。 */
static int monitor_status_same(const MonitorStatus *a, const MonitorStatus *b)
{
    return a->wanted == b->wanted && a->active == b->active && a->volume == b->volume &&
           a->suppression == b->suppression && a->module == b->module &&
           a->delay_ms == b->delay_ms && a->ring_available == b->ring_available &&
           a->aec_available == b->aec_available && a->filters == b->filters &&
           a->switching == b->switching && a->issue == b->issue &&
           !wcscmp(a->device, b->device) && !wcscmp(a->selected_id, b->selected_id) &&
           !wcscmp(a->selected_name, b->selected_name);
}

static int scroll_h_thumb(void)
{
    RECT t = g_lo.scroll_h_track;
    int tw = t.right - t.left;
    int th = tw * g_ui.w / (g_ui.content_w ? g_ui.content_w : 1);
    if (th < sd(40)) th = sd(40);
    if (th > tw) th = tw;
    return th;
}

static int scroll_v_thumb(void)
{
    RECT t = g_lo.scroll_v_track;
    int th = t.bottom - t.top;
    int view = g_lo.console_clip.bottom - g_lo.console_clip.top;
    int h = th * view / (g_lo.content_h ? g_lo.content_h : 1);
    if (h < sd(30)) h = sd(30);
    if (h > th) h = th;
    return h;
}

static void scroll_h_to(int x)
{
    RECT t = g_lo.scroll_h_track;
    int tw = t.right - t.left, th = scroll_h_thumb(), travel = tw - th;
    int v;
    if (travel <= 0) return;
    v = (x - t.left - th / 2) * g_lo.max_scroll_x / travel;
    if (v < 0) v = 0;
    if (v > g_lo.max_scroll_x) v = g_lo.max_scroll_x;
    g_ui.scroll_x = v;
    ui_layout_compute();
    place_edits();
    g_dirty = 1;
    InvalidateRect(g_ui.hwnd, NULL, FALSE);
}

static void scroll_v_to(int y)
{
    RECT t = g_lo.scroll_v_track;
    int th = t.bottom - t.top, hh = scroll_v_thumb(), travel = th - hh;
    int v;
    if (travel <= 0) return;
    v = (y - t.top - hh / 2) * g_lo.max_scroll_y / travel;
    if (v < 0) v = 0;
    if (v > g_lo.max_scroll_y) v = g_lo.max_scroll_y;
    g_ui.scroll_y = v;
    ui_layout_compute();
    place_edits();
    g_dirty = 1;
    InvalidateRect(g_ui.hwnd, NULL, FALSE);
}

/* ------------------------------------------------- 偏好记忆 / 设置 / 启动自动连接 */
static void set_edit_silent(HWND h, const wchar_t *text)
{
    if (!h) return;
    g_prefs_suppress++;
    SetWindowTextW(h, text ? text : L"");
    g_prefs_suppress--;
}

static void clear_remembered_preferences(void)
{
    if (ui_session_locked()) return;
    prefs_clear_remembered(&g_ui.prefs);
    g_ui.transport = TRANSPORT_MODE_WIFI;
    g_ui.seg_rate = 0;
    g_ui.buf_idx = 1;
    g_ui.gain_db10 = 0;
    g_ui.gain_ext = 0;
    g_ui.advanced_open = 0;
    g_ui.usb_help_open = 0;
    g_ui.direct_show_pass = 0;
    g_ui.bt_manual = 0;
    g_ui.error = 0;
    g_ui.error_kind = UI_ERR_NONE;
    g_ui.direct_error[0] = 0;
    g_ui.form_host[0] = 0;
    wcscpy(g_ui.form_port, L"8125");
    g_ui.form_media[0] = 0;
    g_ui.form_ssid[0] = 0;
    g_ui.form_pass[0] = 0;
    g_ui.form_bt_addr[0] = 0;
    g_ui.form_bt_manual[0] = 0;
    g_ui.form_usb_serial[0] = 0;
    set_edit_silent(g_ui.edit_host, g_ui.form_host);
    set_edit_silent(g_ui.edit_port, g_ui.form_port);
    set_edit_silent(g_ui.edit_media, g_ui.form_media);
    set_edit_silent(g_ui.edit_ssid, g_ui.form_ssid);
    set_edit_silent(g_ui.edit_pass, g_ui.form_pass);
    set_edit_silent(g_ui.edit_bt, g_ui.form_bt_manual);
    if (g_ui.edit_pass) {
        SendMessageW(g_ui.edit_pass, EM_SETPASSWORDCHAR, (WPARAM)0x25CF, 0);
        InvalidateRect(g_ui.edit_pass, NULL, TRUE);
    }
    eng_set_gain_ext(0);
    eng_set_gain_db(0);
    monitor_volume(g_ui.prefs.monitor_volume);
    monitor_snapshot(&g_ui.mon);
    g_ui.monitor = g_ui.mon.wanted;
    g_prefs_dirty = 1;
    prefs_save_now();
    ui_log_add("已清空记住的连接方式、地址、增益和监听音量（未删除系统 WLAN 配置）", 0);
    ui_layout_compute();
    place_edits();
    g_dirty = 1;
}

static int bt_pref_paired_match(void)
{
    int i;
    if (!g_ui.prefs.bt_addr[0]) return 0;
    for (i = 0; i < g_ui.bt_count; i++)
        if (wide_eq_ascii(g_ui.prefs.bt_addr, g_ui.bt_devices[i].address)) return 1;
    return 0;
}

static void log_startup_note(const wchar_t *note)
{
    char u[512];
    char line[600];
    if (!note || !note[0]) return;
    if (WideCharToMultiByte(CP_UTF8, 0, note, -1, u, (int)sizeof(u), NULL, NULL) <= 0) return;
    snprintf(line, sizeof(line), "启动自动连接未执行：%s", u);
    ui_log_add(line, 0);
}

static void startup_auto_connect_now(void)
{
    StartupPlan plan;
    if (g_startup_auto_done) return;
    g_startup_auto_done = 1;
    if (!g_ui.prefs.auto_connect_start) return;
    plan = startup_plan(&g_ui.prefs, bt_pref_paired_match());
    startup_once_init(&g_startup_once, &plan);
    if (!plan.should_attempt) {
        log_startup_note(plan.note);
        return;
    }
    if (g_ui.drv.state != DRV_READY) {
        ui_log_add("启动自动连接未执行：虚拟麦克风驱动未就绪，交还手动", 0);
        return;
    }
    if (!startup_once_should_attempt(&g_startup_once)) return;
    if (plan.transport == TRANSPORT_MODE_BLUETOOTH && g_ui.prefs.bt_addr[0]) {
        wcsncpy(g_ui.form_bt_addr, g_ui.prefs.bt_addr, 15);
        g_ui.form_bt_addr[15] = 0;
        g_ui.bt_manual = 0;
    }
    g_ui.error = 0;
    g_ui.error_kind = UI_ERR_NONE;
    g_session_established = 0;
    g_startup_attempt_active = 1;
    ui_log_add("启动时自动连接上次设备：只尝试一次", 0);
    if (!start_attempt_for_current()) {
        g_startup_attempt_active = 0;
        startup_once_result(&g_startup_once, 0);
        g_ui.error = 1;
        g_ui.error_kind = UI_ERR_STARTUP_FAILED;
        ui_log_add("启动时自动连接没有成功，已停止自动尝试；请手动重试", 1);
    }
    ui_layout_compute();
    place_edits();
    g_dirty = 1;
}

static int settings_scroll_thumb_h(void)
{
    RECT t = g_lo.set_scroll_track;
    int tht = t.bottom - t.top;
    int body_h = g_lo.set_body.bottom - g_lo.set_body.top;
    int h = tht * body_h / (g_lo.set_content_h ? g_lo.set_content_h : 1);
    if (h < sd(30)) h = sd(30);
    if (h > tht) h = tht;
    return h;
}

static void settings_scroll_to(int y)
{
    RECT t = g_lo.set_scroll_track;
    int tht = t.bottom - t.top, hh = settings_scroll_thumb_h(), travel = tht - hh, v;
    if (travel <= 0 || g_lo.set_max_scroll <= 0) return;
    v = (y - t.top - hh / 2) * g_lo.set_max_scroll / travel;
    if (v < 0) v = 0;
    if (v > g_lo.set_max_scroll) v = g_lo.set_max_scroll;
    g_ui.settings_scroll = v;
    ui_layout_compute();
    place_edits();
    g_dirty = 1;
    InvalidateRect(g_ui.hwnd, NULL, FALSE);
}

/* ---------------------------------------------------------------- 交互 */
void ui_on_click(int id, int x, int y)
{
    int was_settings = g_ui.settings_open;
    int was_diag = g_ui.diag_open;
    if (id >= ID_BT_DEV0 && id < ID_BT_DEV0 + UI_BT_MAX_PAIRED) {
        int idx = id - ID_BT_DEV0;
        if (!ui_session_locked() && idx >= 0 && idx < g_ui.bt_count) {
            widen_ascii(g_ui.bt_devices[idx].address, g_ui.form_bt_addr, 16);
            widen_ascii(g_ui.bt_devices[idx].address, g_ui.prefs.bt_addr, 16);
            wcsncpy(g_ui.prefs.bt_name, g_ui.bt_devices[idx].name, 127);
            g_ui.prefs.bt_name[127] = 0;
            prefs_mark_dirty();
            g_ui.bt_manual = 0;
            g_ui.error = 0;
            ui_log_add("已选择已配对的蓝牙手机", 0);
        }
    } else if (id >= ID_USB_DEV0 && id < ID_USB_DEV0 + UI_USB_MAX_DEVICES) {
        int idx = id - ID_USB_DEV0;
        if (!ui_session_locked() && idx >= 0 && idx < g_ui.usb_probe.count
            && idx < UI_USB_MAX_DEVICES
            && g_ui.usb_probe.serials[idx][0]) {
            widen_ascii(g_ui.usb_probe.serials[idx], g_ui.form_usb_serial, UI_USB_SERIAL_MAX);
            g_ui.error = 0;
            ui_log_add("已选择 USB 手机", 0);
        }
    } else switch (id) {
    case ID_MIN: ShowWindow(g_ui.hwnd, SW_MINIMIZE); return;
    case ID_MAX: ShowWindow(g_ui.hwnd, IsZoomed(g_ui.hwnd) ? SW_RESTORE : SW_MAXIMIZE); return;
    case ID_CLOSE: DestroyWindow(g_ui.hwnd); return;
    case ID_THEME: ui_toggle_theme(); return;
    case ID_SETTINGS:
        g_ui.settings_open = !g_ui.settings_open;
        g_ui.settings_scroll = 0;
        if (g_ui.settings_open) g_ui.diag_open = 0;
        break;
    case ID_SETTINGS_CLOSE:
        g_ui.settings_open = 0;
        break;
    case ID_SET_AUTORECONNECT: {
        int on = g_ui.prefs.auto_reconnect ? 0 : 1;
        g_ui.prefs.auto_reconnect = on;
        g_prefs_dirty = 1;
        prefs_save_now();
        ui_log_add(on ? "设置：会话中断后自动重连 · 开"
                      : "设置：会话中断后自动重连 · 关", 0);
        if (!on && ar_is_active(&g_ui.rc)) {
            cancel_auto_reconnect(AR_CANCEL_SETTING);
            ar_set_enabled(&g_ui.rc, 0, ui_now_ms());
        } else {
            ar_set_enabled(&g_ui.rc, on, ui_now_ms());
        }
        break;
    }
    case ID_SET_AUTOCONNECT:
        g_ui.prefs.auto_connect_start = g_ui.prefs.auto_connect_start ? 0 : 1;
        g_prefs_dirty = 1;
        prefs_save_now();
        ui_log_add(g_ui.prefs.auto_connect_start
                       ? "设置：启动时自动连接上次设备 · 开（只尝试一次，成功也不自动开监听）"
                       : "设置：启动时自动连接上次设备 · 关", 0);
        break;
    case ID_SET_CLEAR:
        clear_remembered_preferences();
        break;
    case ID_SETTINGS_SCROLL:
        g_ui.drag_set_scroll = 1;
        SetCapture(g_ui.hwnd);
        settings_scroll_to(y);
        break;
    case ID_CONN: toggle_connection(); break;
    case ID_ADV:
        if (!ui_session_locked()) g_ui.advanced_open = !g_ui.advanced_open;
        break;
    case ID_TRANS0: case ID_TRANS1: case ID_TRANS2: case ID_TRANS3:
        if (!ui_session_locked()) {
            int nt = id - ID_TRANS0;
            if (nt != g_ui.transport) {
                if (g_ui.transport == TRANSPORT_MODE_DIRECT) mic_join_session_stop();
                g_ui.transport = nt;
                g_ui.error = 0;
                g_ui.error_kind = UI_ERR_NONE;
                g_ui.direct_error[0] = 0;
                g_ui.advanced_open = 0;
                g_ui.usb_help_open = 0;
                if (nt == TRANSPORT_MODE_DIRECT) refresh_direct_adapters();
                if (nt == TRANSPORT_MODE_BLUETOOTH) bt_refresh();
                else if (nt == TRANSPORT_MODE_USB) usb_probe_start();
                g_ui.prefs.last_transport = nt;
                prefs_mark_dirty();
                ui_log_add("已切换连接方式", 0);
            }
        }
        break;
    case ID_BT_MANUAL:
        if (!ui_session_locked()) {
            g_ui.bt_manual = !g_ui.bt_manual;
            if (g_ui.edit_bt) SetWindowTextW(g_ui.edit_bt, g_ui.form_bt_manual);
            ui_log_add(g_ui.bt_manual ? "蓝牙：改用手动 12 位地址"
                                      : "蓝牙：从已配对设备中选择", 0);
        }
        break;
    case ID_BT_RECHECK:
        if (!ui_session_locked()) bt_refresh();
        break;
    case ID_BT_OPEN_SETTINGS:
        open_bluetooth_settings();
        break;
    case ID_USB_RECHECK:
        if (!ui_session_locked()) usb_probe_start();
        break;
    case ID_USB_HELP:
        g_ui.usb_help_open = !g_ui.usb_help_open;
        break;
    case ID_PASS_TOGGLE:
        if (!ui_session_locked() && g_ui.transport == TRANSPORT_MODE_DIRECT) {
            g_ui.direct_show_pass = !g_ui.direct_show_pass;
            if (g_ui.edit_pass) {
                SendMessageW(g_ui.edit_pass, EM_SETPASSWORDCHAR,
                             g_ui.direct_show_pass ? 0 : (WPARAM)0x25CF, 0);
                InvalidateRect(g_ui.edit_pass, NULL, TRUE);
            }
        }
        break;
    case ID_ADAPTER0: case ID_ADAPTER1: case ID_ADAPTER2: case ID_ADAPTER3:
    case ID_ADAPTER4: case ID_ADAPTER5: case ID_ADAPTER6: case ID_ADAPTER7:
        if (!ui_session_locked() && g_ui.transport == TRANSPORT_MODE_DIRECT) {
            int idx = id - ID_ADAPTER0;
            if (idx >= 0 && idx < g_direct_count &&
                ui_direct_adapter_selectable(&g_direct_adapters[idx]) &&
                g_ui.direct_sel != idx) {
                char name_utf8[256], line[384];
                g_ui.direct_sel = idx;
                g_ui.error = 0;
                g_ui.direct_error[0] = 0;
                if (WideCharToMultiByte(CP_UTF8, 0, g_direct_adapters[idx].name, -1,
                                        name_utf8, (int)sizeof(name_utf8), NULL, NULL) > 0) {
                    snprintf(line, sizeof(line), "无线直连加入网卡：%s", name_utf8);
                    ui_log_add(line, 0);
                }
            }
        }
        break;
    case ID_RATE0: case ID_RATE1: case ID_RATE2:
        if (!ui_session_locked()) { g_ui.seg_rate = id - ID_RATE0; g_ui.error = 0; }
        break;
    case ID_BUF0: case ID_BUF1: case ID_BUF2:
        if (!ui_session_locked()) { g_ui.buf_idx = id - ID_BUF0; g_ui.error = 0; }
        break;
    case ID_SLIDER:
        g_ui.drag_slider = 1;
        SetCapture(g_ui.hwnd);
        slider_apply(x);
        break;
    case ID_MUTE:
        if (g_ui.running && g_ui.st.state == ST_STREAMING) {
            g_ui.mute = !g_ui.mute;
            eng_set_mute(g_ui.mute);
            ui_log_add(g_ui.mute ? "已开启本地静音（只截断输出，主表照常读数）"
                                 : "已取消本地静音", 0);
        }
        break;
    case ID_GAINEXT: {
        int old_gain = g_ui.gain_db10;
        g_ui.gain_ext = !g_ui.gain_ext;
        g_ui.gain_db10 = eng_set_gain_ext(g_ui.gain_ext);
        g_ui.prefs.gain_ext = g_ui.gain_ext ? 1 : 0;
        g_ui.prefs.gain_db10 = g_ui.gain_db10;
        prefs_mark_dirty();
        ui_log_add(g_ui.gain_ext
                       ? "扩展增益已开启：上限 +14.0 dB（501%）。高输入电平可能削波"
                       : "扩展增益已关闭：上限回到 +6.0 dB（200%）", 0);
        if (!g_ui.gain_ext && g_ui.gain_db10 != old_gain)
            ui_log_add("增益已按新上限钳制", 0);
        break;
    }
    case ID_DRVACT:
        switch (g_ui.drv.state) {
        case DRV_READY: open_sound_settings(); break;
        case DRV_NEED_REBOOT: recheck_driver(); break;
        case DRV_NOT_INSTALLED:
        case DRV_ERROR: start_driver_install(); break;
        case DRV_UNKNOWN: recheck_driver(); break;
        default: break;             /* 安装中 / 等待 UAC / 正在写入：没有可点的动作 */
        }
        break;
    case ID_DRVRECHECK:
        if (g_ui.drv.state == DRV_ERROR) {
            g_ui.diag_open = !g_ui.diag_open;
            if (g_ui.diag_open) ui_log_scroll(0);
            break;
        }
        if (g_ui.drv.state == DRV_READY) recheck_driver();
        break;
    case ID_UNINSTALL:
        if (ui_driver_can_uninstall(g_ui.drv.state)) request_driver_uninstall();
        break;
    case ID_HELP: ui_show_help(GetModuleHandleW(NULL), g_ui.hwnd); return;
    case ID_MONITOR: monitor_show(g_ui.hwnd); return;
    case ID_MON_SW: {
        int next = g_ui.monitor ? 0 : 1;
        if (!monitor_enable(next)) {
            ui_log_add("本机监听无法启动：监听初始化失败", 1);
        } else {
            ui_log_add(next ? "本机监听已开启（独立旁路，不代表虚拟麦克风输出成功）"
                            : "本机监听已关闭", 0);
        }
        monitor_snapshot(&g_ui.mon);
        g_ui.monitor = g_ui.mon.wanted;
        monitor_combo_sync();
        break;
    }
    case ID_MON_VOL:
        g_ui.drag_monvol = 1;
        SetCapture(g_ui.hwnd);
        monitor_slider_apply(x);
        break;
    case ID_DIAG:
        g_ui.diag_open = !g_ui.diag_open;
        if (g_ui.diag_open) { g_ui.settings_open = 0; ui_log_scroll(0); }
        break;
    case ID_ERROR_DIAG:
        g_ui.diag_open = 1;
        g_ui.settings_open = 0;
        ui_log_scroll(0);
        break;
    case ID_DIAG_CLOSE: g_ui.diag_open = 0; break;
    case ID_COPYLOG: copy_log_snapshot(); break;
    case ID_COPYDIAG: copy_diagnostic(); break;
    case ID_CLEARLOG:
        ui_log_clear();
        ui_toast(L"已清空本次记录");
        break;
    case ID_PAUSELOG:
        ui_log_toggle_pause();
        ui_toast(ui_log_paused() ? L"已暂停更新（后台仍记录）" : L"继续更新");
        break;
    case ID_LOG_SCROLL:
        g_ui.drag_log = 1;
        SetCapture(g_ui.hwnd);
        ui_log_scroll_to(y);
        break;
    case ID_SCROLL_H:
        g_ui.drag_scroll_h = 1;
        SetCapture(g_ui.hwnd);
        scroll_h_to(x);
        break;
    case ID_SCROLL_V:
        g_ui.drag_scroll_v = 1;
        SetCapture(g_ui.hwnd);
        scroll_v_to(y);
        break;
    default: break;
    }
    ui_layout_compute();
    place_edits();
    if (!was_settings && g_ui.settings_open) {
        g_ui.focus_return = ID_SETTINGS;
        ui_focus_control(ID_SETTINGS_CLOSE, g_ui.kbd_focus);
    } else if (was_settings && !g_ui.settings_open) {
        int back = g_ui.focus_return ? g_ui.focus_return : ID_SETTINGS;
        g_ui.focus_return = 0;
        ui_focus_control(back, g_ui.kbd_focus);
    } else if (!was_diag && g_ui.diag_open) {
        g_ui.focus_return = ID_DIAG;
        ui_focus_control(ID_DIAG_CLOSE, g_ui.kbd_focus);
    } else if (was_diag && !g_ui.diag_open) {
        int back = g_ui.focus_return ? g_ui.focus_return : ID_DIAG;
        g_ui.focus_return = 0;
        ui_focus_control(back, g_ui.kbd_focus);
    } else if (id) {
        ui_a11y_notify_state();
    }
    g_dirty = 1;
}

void ui_on_release(void)
{
    g_ui.pressed = 0;
    g_ui.drag_slider = 0;
    g_ui.drag_log = 0;
    g_ui.drag_scroll_h = 0;
    g_ui.drag_scroll_v = 0;
    g_ui.drag_monvol = 0;
    g_ui.drag_set_scroll = 0;
    if (GetCapture() == g_ui.hwnd) ReleaseCapture();
    prefs_flush();
    g_dirty = 1;
}

/* ---------------------------------------------------------------- 重绘 */
static void paint(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, g_ui.w, g_ui.h);
    HBITMAP old = (HBITMAP)SelectObject(mem, bmp);
    ui_draw_all(mem);
    BitBlt(dc, 0, 0, g_ui.w, g_ui.h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

static unsigned long long layout_signature(void)
{
    UiStateInput st;
    UiChannelView cv;
    UiOutputView ov;
    unsigned long long s = 0;
    ui_state_input(&st);
    ui_channel_view(&st, ui_meter_phone_db(), ui_meter_signal_db(), ui_meter_peak_db(), &cv);
    ui_output_view(&st, &ov);
    s |= (unsigned long long)(g_ui.running ? 1 : 0);
    s |= (unsigned long long)(g_ui.st.state & 7) << 1;
    s |= (unsigned long long)(g_ui.st.frames > 0 ? 1 : 0) << 4;
    s |= (unsigned long long)(g_ui.mute ? 1 : 0) << 5;
    s |= (unsigned long long)(g_ui.transport & 3) << 6;
    s |= (unsigned long long)(g_ui.drv.state & 7) << 8;
    s |= (unsigned long long)(g_ui.error ? 1 : 0) << 11;
    s |= (unsigned long long)(g_ui.advanced_open ? 1 : 0) << 12;
    s |= (unsigned long long)(g_ui.monitor ? 1 : 0) << 13;
    s |= (unsigned long long)(g_ui.diag_open ? 1 : 0) << 14;
    s |= (unsigned long long)(g_ui.gain_ext ? 1 : 0) << 15;
    s |= (unsigned long long)(g_ui.gain_db10 > 30 ? 1 : 0) << 16;
    s |= (unsigned long long)(g_ui.gain_db10 <= -360 ? 1 : 0) << 17;
    s |= (unsigned long long)(cv.live ? 1 : 0) << 18;
    s |= (unsigned long long)(cv.from_known ? 1 : 0) << 19;
    s |= (unsigned long long)(cv.flag_on ? 1 : 0) << 20;
    s |= (unsigned long long)(cv.note_strong ? 1 : 0) << 21;
    s |= (unsigned long long)(g_ui.st.state == ST_STREAMING && g_ui.mute ? 1 : 0) << 22;
    s |= (unsigned long long)(ov.state & 7) << 23;
    if (g_ui.transport == TRANSPORT_MODE_DIRECT) {
        MicJoinSessionStatus js;
        mic_join_session_status(&js);
        s |= (unsigned long long)(js.phase & 7) << 26;
        s |= (unsigned long long)(js.engine_started ? 1 : 0) << 29;
    }
    s |= (unsigned long long)(g_ui.bt_manual ? 1 : 0) << 30;
    s |= (unsigned long long)(g_ui.usb_help_open ? 1 : 0) << 31;
    s |= (unsigned long long)(g_ui.error_kind & 7) << 32;
    s |= (unsigned long long)(ar_is_active(&g_ui.rc) ? 1 : 0) << 35;
    s |= (unsigned long long)(ar_is_trying(&g_ui.rc) ? 1 : 0) << 36;
    s |= (unsigned long long)(g_ui.rc.attempt & 3) << 37;
    s |= (unsigned long long)(g_ui.settings_open ? 1 : 0) << 39;
    return s;
}

static void apply_control_fonts(void)
{
    HFONT ef = ui_font(16, FW_NORMAL, 1);
    HWND edits[6];
    int i;
    edits[0] = g_ui.edit_host; edits[1] = g_ui.edit_port; edits[2] = g_ui.edit_media;
    edits[3] = g_ui.edit_ssid; edits[4] = g_ui.edit_pass; edits[5] = g_ui.edit_bt;
    for (i = 0; i < 6; i++)
        if (edits[i]) SendMessageW(edits[i], WM_SETFONT, (WPARAM)ef, TRUE);
    if (g_ui.cb_mon_device)
        SendMessageW(g_ui.cb_mon_device, WM_SETFONT,
                     (WPARAM)ui_font(14, FW_NORMAL, 0), TRUE);
}

/* ---------------------------------------------------------------- 窗口过程 */
static LRESULT CALLBACK wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:
        g_ui.hwnd = hwnd;
        g_ui.seg_rate = 0;
        g_ui.buf_idx = 1;
        if (g_ui.prefs.gain_db10 < GAIN_DB10_MIN) g_ui.prefs.gain_db10 = GAIN_DB10_MIN;
        if (g_ui.prefs.gain_ext && g_ui.prefs.gain_db10 > GAIN_DB10_MAX_EXT)
            g_ui.prefs.gain_db10 = GAIN_DB10_MAX_EXT;
        if (!g_ui.prefs.gain_ext && g_ui.prefs.gain_db10 > GAIN_DB10_MAX)
            g_ui.prefs.gain_db10 = GAIN_DB10_MAX;
        g_ui.gain_ext = g_ui.prefs.gain_ext ? 1 : 0;
        g_ui.gain_db10 = g_ui.prefs.gain_db10;
        g_ui.transport = (g_ui.prefs.last_transport >= TRANSPORT_MODE_WIFI
                          && g_ui.prefs.last_transport <= TRANSPORT_MODE_USB)
                             ? g_ui.prefs.last_transport
                             : TRANSPORT_MODE_WIFI;
        wcscpy(g_ui.form_host, g_ui.prefs.wifi_host[0]
                                  ? g_ui.prefs.wifi_host : L"192.168.1.100");
        wcscpy(g_ui.form_port, g_ui.prefs.wifi_port[0]
                                  ? g_ui.prefs.wifi_port : L"8125");
        g_ui.form_media[0] = 0;
        wcsncpy(g_ui.form_ssid, g_ui.prefs.direct_group, 95);
        g_ui.form_ssid[95] = 0;
        wcscpy(g_ui.form_pass, L"");
        wcsncpy(g_ui.form_bt_addr, g_ui.prefs.bt_addr, 15);
        g_ui.form_bt_addr[15] = 0;
        g_ui.bt_manual = 0;
        g_ui.form_bt_manual[0] = 0;
        g_ui.form_usb_serial[0] = 0;
        g_ui.direct_show_pass = 0;
        g_ui.direct_sel = -1;
        g_ui.direct_error[0] = 0;
        g_ui.error_kind = UI_ERR_NONE;
        ar_init(&g_ui.rc, g_ui.prefs.auto_reconnect);
        eng_set_gain_ext(g_ui.gain_ext);
        eng_set_gain_db(g_ui.gain_db10);
        rebuild_brushes();
        if (GetEnvironmentVariableW(L"MICLINK_SHOW_HELP", NULL, 0) > 0)
            PostMessageW(hwnd, WM_APP + 3, 0, 0);
        g_prefs_suppress++;
        g_ui.edit_host = CreateWindowExW(0, L"EDIT", g_ui.form_host,
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_LEFT, 0, 0, 10, 10, hwnd, (HMENU)100, NULL, NULL);
        g_ui.edit_port = CreateWindowExW(0, L"EDIT", g_ui.form_port,
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_LEFT, 0, 0, 10, 10, hwnd, (HMENU)101, NULL, NULL);
        g_ui.edit_media = CreateWindowExW(0, L"EDIT", g_ui.form_media,
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_LEFT, 0, 0, 10, 10, hwnd, (HMENU)102, NULL, NULL);
        g_ui.edit_ssid = CreateWindowExW(0, L"EDIT", g_ui.form_ssid,
            WS_CHILD | ES_AUTOHSCROLL | ES_LEFT, 0, 0, 10, 10, hwnd, (HMENU)103, NULL, NULL);
        g_ui.edit_pass = CreateWindowExW(0, L"EDIT", g_ui.form_pass,
            WS_CHILD | ES_AUTOHSCROLL | ES_LEFT | ES_PASSWORD, 0, 0, 10, 10, hwnd, (HMENU)104, NULL, NULL);
        g_ui.edit_bt = CreateWindowExW(0, L"EDIT", g_ui.form_bt_manual,
            WS_CHILD | ES_AUTOHSCROLL | ES_LEFT, 0, 0, 10, 10, hwnd, (HMENU)105, NULL, NULL);
        SetWindowTheme(g_ui.edit_host, L" ", L" ");
        SetWindowTheme(g_ui.edit_port, L" ", L" ");
        SetWindowTheme(g_ui.edit_media, L" ", L" ");
        SetWindowTheme(g_ui.edit_ssid, L" ", L" ");
        SetWindowTheme(g_ui.edit_pass, L" ", L" ");
        SetWindowTheme(g_ui.edit_bt, L" ", L" ");
        {
            HFONT f = ui_font(16, FW_NORMAL, 1);
            SendMessageW(g_ui.edit_host, WM_SETFONT, (WPARAM)f, TRUE);
            SendMessageW(g_ui.edit_port, WM_SETFONT, (WPARAM)f, TRUE);
            SendMessageW(g_ui.edit_media, WM_SETFONT, (WPARAM)f, TRUE);
            SendMessageW(g_ui.edit_ssid, WM_SETFONT, (WPARAM)f, TRUE);
            SendMessageW(g_ui.edit_pass, WM_SETFONT, (WPARAM)f, TRUE);
            SendMessageW(g_ui.edit_bt, WM_SETFONT, (WPARAM)f, TRUE);
            SendMessageW(g_ui.edit_host, EM_SETLIMITTEXT, 255, 0);
            SendMessageW(g_ui.edit_port, EM_SETLIMITTEXT, 15, 0);
            SendMessageW(g_ui.edit_media, EM_SETLIMITTEXT, 15, 0);
            SendMessageW(g_ui.edit_ssid, EM_SETLIMITTEXT, 64, 0);
            SendMessageW(g_ui.edit_pass, EM_SETLIMITTEXT, 63, 0);
            SendMessageW(g_ui.edit_bt, EM_SETLIMITTEXT, 63, 0);
        }
        g_prefs_suppress--;
        monitor_init();
        monitor_snapshot(&g_ui.mon);
        if (g_ui.mon.volume != g_ui.prefs.monitor_volume) {
            monitor_volume(g_ui.prefs.monitor_volume < 0 ? 0
                           : g_ui.prefs.monitor_volume > 100 ? 100
                                                              : g_ui.prefs.monitor_volume);
            monitor_snapshot(&g_ui.mon);
        }
        g_ui.monitor = g_ui.mon.wanted;
        g_ui.cb_mon_device = CreateWindowExW(0, L"COMBOBOX", L"",
            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
            0, 0, 10, 10, hwnd, (HMENU)110, GetModuleHandleW(NULL), NULL);
        if (g_ui.cb_mon_device) {
            SendMessageW(g_ui.cb_mon_device, WM_SETFONT, (WPARAM)ui_font(14, FW_NORMAL, 0), TRUE);
            monitor_combo_refresh(1);
        }
        if (GetEnvironmentVariableW(L"MICLINK_SHOW_MONITOR", NULL, 0) > 0)
            PostMessageW(hwnd, WM_APP + 4, 0, 0);
        eng_set_logger(eng_log_cb);
        ui_log_add("客户端已启动，等待连接", 0);
        SetTimer(hwnd, 1, 16, NULL);
        return 0;
    case WM_DPICHANGED: {
        /* Per-Monitor V2：移到不同缩放的显示器时更新逻辑缩放与字体缓存。
         * MICLINK_DPI 锁定时保持测试/截图指定的逻辑 DPI 不变。 */
        UINT ndpi = HIWORD(wp);
        RECT *sug = (RECT *)lp;
        if (!g_dpi_override && ndpi >= 72 && ndpi <= 480 && ndpi != g_ui.dpi) {
            g_ui.dpi = ndpi;
            ui_fonts_reset();
            apply_control_fonts();
            if (sug)
                SetWindowPos(hwnd, NULL, sug->left, sug->top,
                             sug->right - sug->left, sug->bottom - sug->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
            ui_layout_compute();
            place_edits();
            InvalidateRect(hwnd, NULL, TRUE);
        }
        return 0;
    }
    case WM_SIZE:
        g_ui.w = LOWORD(lp); g_ui.h = HIWORD(lp);
        ui_layout_compute();
        place_edits();
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: paint(hwnd); return 0;
    case WM_COMMAND: {
        int id = LOWORD(wp), code = HIWORD(wp);
        if (code == EN_SETFOCUS && id >= 100 && id <= 105) {
            static const int map[6] = {
                ID_EDIT_HOST, ID_EDIT_PORT, ID_EDIT_MEDIA,
                ID_EDIT_SSID, ID_EDIT_PASS, ID_EDIT_BT
            };
            g_ui.focus_id = map[id - 100];
            ui_a11y_notify_focus(g_ui.focus_id);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        if (id == 110 && code == CBN_SETFOCUS) {
            g_ui.focus_id = ID_MON_DEVICE;
            ui_a11y_notify_focus(g_ui.focus_id);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        if (id == 110 && code == CBN_DROPDOWN) {
            SetWindowRgn(g_ui.cb_mon_device, NULL, TRUE);
            return 0;
        }
        if (id == 110 && code == CBN_CLOSEUP) {
            monitor_combo_clip_closed();
            return 0;
        }
        if (id == 110 && code == CBN_SELCHANGE) {
            int sel = (int)SendMessageW(g_ui.cb_mon_device, CB_GETCURSEL, 0, 0);
            if (sel == 0) {
                monitor_device_select(L"", L"");
            } else if (sel >= 1 && sel <= g_mon_device_count) {
                monitor_device_select(g_mon_devices[sel - 1].id, g_mon_devices[sel - 1].name);
            } else {
                monitor_combo_sync();          /* 不可用行：保留原选择 */
            }
            monitor_snapshot(&g_ui.mon);
            g_dirty = 1;
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        if (code == EN_CHANGE && (id == 100 || id == 101 || id == 102 ||
                                  id == 103 || id == 104 || id == 105)) {
            form_sync_from_controls();
            if (!g_prefs_suppress) {
                if (id == 100) {
                    wcsncpy(g_ui.prefs.wifi_host, g_ui.form_host, 255);
                    g_ui.prefs.wifi_host[255] = 0;
                    prefs_mark_dirty();
                } else if (id == 101) {
                    wcsncpy(g_ui.prefs.wifi_port, g_ui.form_port, 31);
                    g_ui.prefs.wifi_port[31] = 0;
                    prefs_mark_dirty();
                } else if (id == 103) {
                    wcsncpy(g_ui.prefs.direct_group, g_ui.form_ssid, 95);
                    g_ui.prefs.direct_group[95] = 0;
                    prefs_mark_dirty();
                }
                /* 102 媒体端口 / 104 直连口令 / 105 蓝牙手动地址不在记忆里；
                 * 尤其 104 的 EN_CHANGE 绝不能写入 prefs。 */
            }
            if (g_ui.error) {
                g_ui.error = 0;
                g_ui.error_kind = UI_ERR_NONE;
                g_ui.direct_error[0] = 0;
            }
            ui_layout_compute();
            place_edits();
            g_dirty = 1;
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    }
    case WM_TIMER: {
        EngineStats st;
        MonitorStatus mon;
        int was = g_ui.running;
        int mon_changed;
        unsigned long long sig;
        if (g_ui.toast[0] && g_ui.toast_until
            && (long)(GetTickCount() - g_ui.toast_until) >= 0) {
            g_ui.toast[0] = 0;
            g_ui.toast_until = 0;
            g_dirty = 1;
        }
        eng_snapshot(&st);
        monitor_snapshot(&mon);
        mon_changed = !monitor_status_same(&g_ui.mon, &mon);
        if (mon_changed) {
            int sel_changed = wcscmp(g_ui.mon.selected_id, mon.selected_id) != 0 ||
                              wcscmp(g_mon_last_selected, mon.selected_id) != 0;
            g_ui.mon = mon;
            g_ui.monitor = mon.wanted;
            if (mon.volume >= 0 && mon.volume <= 100
                && mon.volume != g_ui.prefs.monitor_volume) {
                /* 监听实验室里的音量改动与主栏滑杆是同一份状态，也要记住。 */
                g_ui.prefs.monitor_volume = mon.volume;
                prefs_mark_dirty();
            }
            g_dirty = 1;
            if (sel_changed) monitor_combo_refresh(0);
            else monitor_combo_sync();
        }
        g_ui.st = st;
        if (g_ui.running && (st.state == ST_HANDSHAKE || st.state == ST_STREAMING)) {
            if (!g_session_established) {
                g_session_established = 1;
                if (ar_is_trying(&g_ui.rc)) {
                    ar_attempt_succeeded(&g_ui.rc);
                    ui_log_add("自动重连成功，继续当前连接", 2);
                    g_ui.error = 0;
                    g_ui.error_kind = UI_ERR_NONE;
                }
                if (g_startup_attempt_active) {
                    g_startup_attempt_active = 0;
                    startup_once_result(&g_startup_once, 1);
                }
            }
        }
        if (g_ui.transport == TRANSPORT_MODE_DIRECT) {
            if (g_ui.running) {
                MicJoinSessionStatus js;
                mic_join_session_status(&js);
                if (js.phase == MIC_JOIN_SESSION_ERROR) {
                    snprintf(g_ui.direct_error, sizeof(g_ui.direct_error), "%s",
                             js.error[0] ? js.error : "无线直连加入失败");
                    ui_log_add(js.error[0] ? js.error : "无线直连加入失败", 1);
                    mic_join_session_stop(); /* worker 已终态：回收并清空状态；错误另存供界面映射 */
                    g_ui.running = 0;
                    if (g_ui.mute) { g_ui.mute = 0; eng_set_mute(0); }
                    refresh_direct_adapters();
                    on_session_ended(1, ui_now_ms());
                    g_dirty = 1;
                } else if (js.phase == MIC_JOIN_SESSION_IDLE) {
                    /* 对端正常关闭或 worker 自行结束（非用户断开路径）。 */
                    mic_join_session_stop();
                    g_ui.running = 0;
                    if (g_ui.mute) { g_ui.mute = 0; eng_set_mute(0); }
                    ui_log_add("无线直连会话已结束", 0);
                    refresh_direct_adapters();
                    on_session_ended(0, ui_now_ms());
                    g_dirty = 1;
                }
            }
        } else if (g_ui.running && (st.state == ST_IDLE || st.state == ST_ERROR)) {
            g_ui.running = 0;
            if (st.state == ST_ERROR) ui_log_add(st.last_error, 1);
            if (g_ui.mute) { g_ui.mute = 0; eng_set_mute(0); }
            on_session_ended(st.state == ST_ERROR, ui_now_ms());
            g_dirty = 1;
        }
        reconnect_poll_and_start(ui_now_ms());
        ui_meter_update(&st, g_ui.running);
        poll_driver_job();

        sig = layout_signature();
        {
            static unsigned long long last_sig;
            if (sig != last_sig || mon_changed) {
                last_sig = sig;
                ui_layout_compute();
                place_edits();
                g_dirty = 1;
                ui_a11y_notify_live();
            }
        }

        if (++g_ui.stat_half >= 31) {
            g_ui.stat_half = 0;
            g_ui.st_disp = st;
            g_dirty = 1;
        }
        g_ui.tick++;
        if (g_prefs_dirty && (g_ui.tick % 31 == 0)) prefs_save_now();
        if (g_ui.tick % 250 == 0) monitor_combo_refresh(0);
        if (g_ui.tick % 125 == 0) {
            DrvJobStatus js;
            int job_active = drvbridge_job_snapshot(&js)
                && (js.state == DRVJOB_STARTING || js.state == DRVJOB_WAIT_UAC
                    || js.state == DRVJOB_RUNNING);
            int transient = (g_ui.drv.state == DRV_INSTALLING
                             || g_ui.drv.state == DRV_WAIT_UAC
                             || g_ui.drv.state == DRV_WRITING);
            if (!job_active && !transient) {
                DrvStatus d;
                drv_detect(&d, 0);
                if (g_ui.drv.state == DRV_ERROR) {
                    /* 错误保持到用户重试/重装；外部修好后只接受真实的就绪证据。 */
                    if (d.state == DRV_READY || d.state == DRV_NEED_REBOOT) {
                        g_ui.drv = d;
                        ui_log_add(d.state == DRV_READY ? "虚拟麦克风已就绪"
                                                        : "驱动需要重启", 0);
                        g_dirty = 1;
                    }
                } else if (d.state != g_ui.drv.state) {
                    g_ui.drv = d;
                    ui_log_add(d.state == DRV_READY ? "虚拟麦克风已就绪" : "驱动状态变化", 0);
                    g_dirty = 1;
                } else {
                    g_ui.drv = d;
                }
            }
        }
        if (g_ui.running || was || ui_meter_state() != 0 || ar_is_active(&g_ui.rc) ||
            g_ui.drag_slider ||
            g_ui.drag_scroll_h || g_ui.drag_scroll_v || g_ui.drag_monvol) {
            InvalidateRect(hwnd, NULL, FALSE);
        } else if (g_dirty) {
            g_dirty = 0;
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    }
    case WM_APP + 1: {
        char *s = (char *)wp;
        ui_log_add(s, (int)lp);
        free(s);
        g_dirty = 1;
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }
    case WM_APP + 2:
        if (ar_is_active(&g_ui.rc)) cancel_auto_reconnect(AR_CANCEL_USER);
        if (!g_ui.running) toggle_connection();
        return 0;
    case WM_APP + 3:
        ui_show_help(GetModuleHandleW(NULL), g_ui.hwnd);
        return 0;
    case WM_APP + 4:
        monitor_show(hwnd);
        return 0;
    case WM_APP + 5: {
        TransportUsbProbe *p = (TransportUsbProbe *)lp;
        int want_connect = g_pending_connect;
        g_pending_connect = 0;
        g_ui.usb_probe_busy = 0;
        if (p) {
            g_ui.usb_probe = *p;
            free(p);
            g_ui.usb_probed = 1;
            usb_reconcile_selection();
            ui_log_add("USB：设备检查完成", 0);
        } else {
            ui_log_add("USB：设备检查失败", 1);
        }
        if (want_connect) {
            if (g_pending_usb_serial[0]) {
                int i, n = g_ui.usb_probe.count;
                if (n > UI_USB_MAX_DEVICES) n = UI_USB_MAX_DEVICES;
                for (i = 0; i < n; i++) {
                    if (wide_eq_ascii(g_pending_usb_serial, g_ui.usb_probe.serials[i])) {
                        widen_ascii(g_ui.usb_probe.serials[i], g_ui.form_usb_serial, UI_USB_SERIAL_MAX);
                        break;
                    }
                }
            }
            g_pending_usb_serial[0] = 0;
        }
        ui_layout_compute();
        place_edits();
        g_dirty = 1;
        InvalidateRect(hwnd, NULL, FALSE);
        if (want_connect && !g_ui.running && g_ui.transport == TRANSPORT_MODE_USB)
            toggle_connection();
        return 0;
    }
    case WM_APP + 6:
        startup_auto_connect_now();
        return 0;
    case WM_MOUSEWHEEL: {
        int d = GET_WHEEL_DELTA_WPARAM(wp);
        POINT point = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        ScreenToClient(hwnd, &point);
        if (g_ui.settings_open) {
            if (PtInRect(&g_lo.set_panel, point)) {
                int v = g_ui.settings_scroll + (d < 0 ? sd(48) : -sd(48));
                if (v < 0) v = 0;
                if (v > g_lo.set_max_scroll) v = g_lo.set_max_scroll;
                if (v != g_ui.settings_scroll) {
                    g_ui.settings_scroll = v;
                    ui_layout_compute();
                    place_edits();
                    g_dirty = 1;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            }
            return 0;
        }
        if (g_ui.diag_open) {
            if (PtInRect(&g_lo.diag_panel, point)) ui_log_scroll(-(d / WHEEL_DELTA) * 3);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        if ((GetKeyState(VK_SHIFT) & 0x8000) || g_lo.max_scroll_y <= 0) {
            if (g_lo.max_scroll_x > 0) {
                g_ui.scroll_x += (d < 0 ? sd(48) : -sd(48));
                if (g_ui.scroll_x < 0) g_ui.scroll_x = 0;
                if (g_ui.scroll_x > g_lo.max_scroll_x) g_ui.scroll_x = g_lo.max_scroll_x;
            }
        } else {
            g_ui.scroll_y += (d < 0 ? sd(48) : -sd(48));
            if (g_ui.scroll_y < 0) g_ui.scroll_y = 0;
            if (g_ui.scroll_y > g_lo.max_scroll_y) g_ui.scroll_y = g_lo.max_scroll_y;
        }
        ui_layout_compute();
        place_edits();
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }
    case WM_MOUSEHWHEEL: {
        int d = GET_WHEEL_DELTA_WPARAM(wp);
        if (g_lo.max_scroll_x > 0 && !g_ui.diag_open) {
            g_ui.scroll_x += (d > 0 ? sd(48) : -sd(48));
            if (g_ui.scroll_x < 0) g_ui.scroll_x = 0;
            if (g_ui.scroll_x > g_lo.max_scroll_x) g_ui.scroll_x = g_lo.max_scroll_x;
            ui_layout_compute();
            place_edits();
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    }
    case WM_MOUSEMOVE: {
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        int h = ui_hit_test(x, y);
        if (h != g_ui.hover) {
            g_ui.hover = h;
            g_dirty = 1;
            {
                TRACKMOUSEEVENT tme;
                tme.cbSize = sizeof(tme);
                tme.dwFlags = TME_LEAVE;
                tme.hwndTrack = hwnd;
                tme.dwHoverTime = 0;
                TrackMouseEvent(&tme);
            }
            InvalidateRect(hwnd, NULL, FALSE);
        }
        if (g_ui.drag_slider) {
            slider_apply(x);
            InvalidateRect(hwnd, NULL, FALSE);
        }
        if (g_ui.drag_monvol) {
            monitor_slider_apply(x);
            InvalidateRect(hwnd, NULL, FALSE);
        }
        if (g_ui.drag_log) {
            ui_log_scroll_to(y);
            InvalidateRect(hwnd, NULL, FALSE);
        }
        if (g_ui.drag_set_scroll) {
            settings_scroll_to(y);
            InvalidateRect(hwnd, NULL, FALSE);
        }
        if (g_ui.drag_scroll_h) scroll_h_to(x);
        if (g_ui.drag_scroll_v) scroll_v_to(y);
        SetCursor(LoadCursorW(NULL, (LPCWSTR)((h == ID_SLIDER || h == ID_MON_VOL || h == ID_SCROLL_H) ? IDC_SIZEWE :
                              (h == ID_SCROLL_V || h == ID_SETTINGS_SCROLL) ? IDC_SIZENS :
                              (h != ID_NONE) ? IDC_HAND : IDC_ARROW)));
        return 0;
    }
    case WM_MOUSELEAVE:
        g_ui.hover = ID_NONE;
        g_dirty = 1;
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_LBUTTONDOWN: {
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        int h = ui_hit_test(x, y);
        g_ui.pressed = h;
        if (h != ID_NONE) {
            RECT fr;
            if (ui_a11y_rect(h, &fr)) {
                g_ui.focus_id = h;
                g_ui.kbd_focus = 0;      /* 鼠标焦点不画键盘焦点框 */
                ui_a11y_notify_focus(h);
            }
        }
        ui_on_click(h, x, y);
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }
    case WM_LBUTTONUP:
        ui_on_release();
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_CAPTURECHANGED:
        g_ui.drag_log = g_ui.drag_slider = g_ui.drag_scroll_h = g_ui.drag_scroll_v =
            g_ui.drag_monvol = g_ui.drag_set_scroll = 0;
        return 0;
    case WM_DEVICECHANGE:
        monitor_combo_refresh(1);
        return TRUE;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT: {
        HDC dc = (HDC)wp;
        SetTextColor(dc, g_th.ink);
        SetBkColor(dc, g_th.paper_hi);
        return (LRESULT)(g_ui.br_card ? g_ui.br_card : g_ui.br_sunken);
    }
    case WM_GETOBJECT: {
        LRESULT lr = ui_a11y_wm_getobject(hwnd, wp, lp);
        if (lr) return lr;
        break;
    }
    case WM_KEYDOWN:
        if (ui_handle_keydown(wp)) return 0;
        break;
    case WM_NCCALCSIZE:
        if (wp) return 0;
        break;
    case WM_NCHITTEST: {
        POINT p = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        int bw = sd(6);
        ScreenToClient(hwnd, &p);
        if (p.y < bw && p.x < bw) return HTTOPLEFT;
        if (p.y < bw && p.x > g_ui.w - bw) return HTTOPRIGHT;
        if (p.y > g_ui.h - bw && p.x < bw) return HTBOTTOMLEFT;
        if (p.y > g_ui.h - bw && p.x > g_ui.w - bw) return HTBOTTOMRIGHT;
        if (p.y < bw) return HTTOP;
        if (p.y > g_ui.h - bw) return HTBOTTOM;
        if (p.x < bw) return HTLEFT;
        if (p.x > g_ui.w - bw) return HTRIGHT;
        if (p.y < ui_title_h()) {
            if (PtInRect(&g_lo.btn_settings, p) || PtInRect(&g_lo.btn_theme, p) || PtInRect(&g_lo.btn_min, p) ||
                PtInRect(&g_lo.btn_max, p) || PtInRect(&g_lo.btn_close, p))
                return HTCLIENT;
            return HTCAPTION;
        }
        return HTCLIENT;
    }
    case WM_GETMINMAXINFO: {
        MINMAXINFO *mm = (MINMAXINFO *)lp;
        mm->ptMinTrackSize.x = sd(900);
        mm->ptMinTrackSize.y = sd(640);
        return 0;
    }
    case WM_DESTROY:
        KillTimer(hwnd, 1);
        prefs_flush();
        if (g_usb_thread) {
            transport_cancel();            /* 让后台探测尽快结束并回收它自己的 ADB 进程 */
            WaitForSingleObject(g_usb_thread, 1500);
            CloseHandle(g_usb_thread);
            g_usb_thread = NULL;
        }
        mic_join_session_stop();
        eng_stop();
        monitor_shutdown();
        devio_close();
        singleinst_shutdown();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ------------------------------------------------ 第二个实例的命令行转发 */
static void on_forwarded(const wchar_t *cmdline)
{
    CliArgs a;
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(cmdline, &argc);
    if (!argv) return;
    cli_set_defaults(&a);
    if (cli_parse(&a, argc, argv)) {
        if (a.driver_pack) drv_set_external_pack(a.driver_pack);
        if (a.connect) g_startup_auto_done = 1; /* 第二实例的 --connect 优先于启动自动连接 */
        if (a.connect && !g_ui.running) {
            wchar_t port[16];
            if (a.transport >= 0 && a.transport <= 3) {
                g_ui.transport = a.transport;
                g_ui.advanced_open = 0;
                g_ui.usb_help_open = 0;
                g_ui.error = 0;
                g_ui.direct_error[0] = 0;
            }
            _snwprintf(port, 16, L"%d", a.port); port[15] = 0;
            SetWindowTextW(g_ui.edit_port, port);
        }
        if (a.host_pos && a.transport != 1) SetWindowTextW(g_ui.edit_host, a.host_pos);
        if (a.media_port > 0 && g_ui.edit_media) {
            wchar_t buf[16];
            _snwprintf(buf, 16, L"%d", a.media_port);
            buf[15] = 0;
            SetWindowTextW(g_ui.edit_media, buf);
        }
        form_sync_from_controls();
        if (g_ui.transport == TRANSPORT_MODE_BLUETOOTH) {
            bt_refresh();
            if (a.host_pos) bt_apply_external_host(a.host_pos);
        }
        ui_layout_compute();
        place_edits();
        if (a.connect) {
            if (g_ui.transport == TRANSPORT_MODE_USB) {
                g_pending_connect = 1;
                if (a.host_pos) {
                    wcsncpy(g_pending_usb_serial, a.host_pos, UI_USB_SERIAL_MAX - 1);
                    g_pending_usb_serial[UI_USB_SERIAL_MAX - 1] = 0;
                } else g_pending_usb_serial[0] = 0;
                usb_probe_start();
            } else {
                PostMessageW(g_ui.hwnd, WM_APP + 2, 0, 0);
            }
        }
    }
    LocalFree(argv);
}

static void on_activate(void)
{
    if (g_ui.hwnd) {
        if (IsIconic(g_ui.hwnd)) ShowWindow(g_ui.hwnd, SW_RESTORE);
        SetForegroundWindow(g_ui.hwnd);
        FlashWindow(g_ui.hwnd, TRUE);
    }
}

/* ---------------------------------------------------------------- 入口 */
int WINAPI WinMain(HINSTANCE hInst, HINSTANCE prev, LPSTR cmd, int show)
{
    int argc = 0;
    LPWSTR *argv;
    HWND hwnd;
    MSG m;
    (void)prev; (void)cmd;

    {
        HMODULE u32 = GetModuleHandleW(L"user32.dll");
        typedef BOOL (WINAPI *fn_ctx)(void *);
        fn_ctx f = (fn_ctx)(void *)GetProcAddress(u32, "SetProcessDpiAwarenessContext");
        if (f) f((void *)-4); else SetProcessDPIAware();
    }

    ui_gdiplus_init();
    theme_apply(0);                     /* 04 默认暖纸日间；--dark 可切夜间 */
    g_ui.dark = g_th.dark;

    cli_set_defaults(&g_args);
    argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv) {
        if (!cli_parse(&g_args, argc, argv)) {
            char line[256];
            cli_ensure_console(1);
            snprintf(line, sizeof(line), "参数错误：%s\n\n", cli_parse_error());
            fputs(line, stdout);
            fflush(stdout);
            cli_print_help();
            LocalFree(argv);
            return CLI_EXIT_PARAM;
        }
        LocalFree(argv);
    }
    if (g_args.driver_pack) drv_set_external_pack(g_args.driver_pack);
    if (cli_run(&g_args)) {
        int code = cli_exit_code();
        cli_release_console();
        return code;
    }

    if (singleinst_init(on_forwarded, on_activate) == 0) return 0;

    if (g_args.theme_set) {
        theme_apply(g_args.dark ? 1 : 0);
        g_ui.dark = g_th.dark;
    }
    prefs_default_path(g_prefs_path, MAX_PATH);
    prefs_load(g_prefs_path, &g_ui.prefs);

    /* WM_GETOBJECT 的 LresultFromObject 与 MSAA 代理需要本线程初始化 COM。 */
    g_ole_ok = SUCCEEDED(OleInitialize(NULL));

    {
        WNDCLASSEXW wc;
        memset(&wc, 0, sizeof(wc));
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = wndproc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
        wc.hbrBackground = NULL;
        wc.lpszClassName = L"WomicLinkWnd";
        wc.hIcon = LoadIconW(hInst, (LPCWSTR)MAKEINTRESOURCE(1));
        wc.hIconSm = LoadIconW(hInst, (LPCWSTR)MAKEINTRESOURCE(1));
        RegisterClassExW(&wc);
    }

    {
        HDC screen = GetDC(NULL);
        g_ui.dpi = GetDeviceCaps(screen, LOGPIXELSY);
        ReleaseDC(NULL, screen);
        if (!g_ui.dpi) g_ui.dpi = 96;
        /* 开发/截图用：在受限显示器上按指定 DPI 复现 1024×768 / 1440×900 逻辑布局；
         * 不设置时始终使用真实系统 DPI（并声明 Per-Monitor V2）。 */
        {
            wchar_t dbuf[16];
            if (GetEnvironmentVariableW(L"MICLINK_DPI", dbuf, 16) > 0) {
                int dv = _wtoi(dbuf);
                if (dv >= 72 && dv <= 480) { g_ui.dpi = (UINT)dv; g_dpi_override = 1; }
            }
        }
    }
    g_ui.w = sd(1280); g_ui.h = sd(840);
    hwnd = CreateWindowExW(0, L"WomicLinkWnd", L"MicLink",
                           WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                           CW_USEDEFAULT, CW_USEDEFAULT, g_ui.w, g_ui.h,
                           NULL, NULL, hInst, NULL);
    if (!hwnd) return 1;
    g_ui.hwnd = hwnd;

    {
        HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
        if (dwm) {
            typedef HRESULT (WINAPI *fn_attr)(HWND, DWORD, LPCVOID, DWORD);
            fn_attr set = (fn_attr)(void *)GetProcAddress(dwm, "DwmSetWindowAttribute");
            if (set) {
                int pref = 2;
                set(hwnd, 33, &pref, sizeof(pref));
            }
            typedef struct { int cxLeftWidth, cxRightWidth, cyTopHeight, cyBottomHeight; } Margins;
            typedef HRESULT (WINAPI *fn_ext)(HWND, const Margins *);
            fn_ext ext = (fn_ext)(void *)GetProcAddress(dwm, "DwmExtendFrameIntoClientArea");
            if (ext) { Margins mg = { 0, 0, 0, 0 }; ext(hwnd, &mg); }
        }
    }
    SetWindowPos(hwnd, NULL, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);

    g_prefs_suppress++;
    cli_apply_to_ui(&g_args);
    g_prefs_suppress--;
    form_sync_from_controls();
    if (g_ui.transport == TRANSPORT_MODE_DIRECT) refresh_direct_adapters();
    if (g_ui.transport == TRANSPORT_MODE_BLUETOOTH) {
        bt_refresh();
        if (g_args.host_pos) bt_apply_external_host(g_args.host_pos);
    } else if (g_ui.transport == TRANSPORT_MODE_USB && g_args.connect) {
        g_pending_connect = 1;
        if (g_args.host_pos) {
            wcsncpy(g_pending_usb_serial, g_args.host_pos, UI_USB_SERIAL_MAX - 1);
            g_pending_usb_serial[UI_USB_SERIAL_MAX - 1] = 0;
        } else g_pending_usb_serial[0] = 0;
        usb_probe_start();
    }

    drv_detect(&g_ui.drv, 1);
    if (g_ui.drv.state == DRV_READY) {
        ui_log_add("虚拟麦克风驱动已就绪", 2);
    } else if (g_ui.drv.state == DRV_NEED_REBOOT) {
        ui_log_add("虚拟麦克风驱动需要重启：重启电脑后再点「重新检查」", 0);
    } else {
        wchar_t inst[MAX_PATH];
        ui_log_add("未检测到虚拟麦克风驱动：可在右侧点“安装驱动”", 0);
        if (!drvbridge_find(inst, MAX_PATH))
            ui_log_add("也未找到 womic-drvinst.exe：把它与本程序放同一目录才能安装驱动", 0);
    }

    ui_layout_compute();
    place_edits();
    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);

    if (g_args.connect && g_args.host_pos && g_ui.transport != TRANSPORT_MODE_USB)
        PostMessageW(hwnd, WM_APP + 2, 0, 0);
    if (g_args.connect) {
        g_startup_auto_done = 1;
    } else {
        PostMessageW(hwnd, WM_APP + 6, 0, 0);
    }

    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        if (ui_preprocess_key(&m)) continue;
        if (monitor_handle_message(&m)) continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    if (g_ole_ok) OleUninitialize();
    return 0;
}
