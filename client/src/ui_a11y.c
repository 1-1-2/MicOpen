/* ui_a11y.c — 04 Windows 主窗口的键盘焦点清单与 MSAA 读屏提供者
 *
 * 清单从现有布局矩形（UiLayout）和显示投影（UiModel）只读派生；键盘焦点、
 * IAccessible 子项、名称/角色/状态/值以及默认动作都来自这一份清单。
 * 没有额外的连接/会话事实。
 */
#include "ui_a11y.h"
#include "ui_layout.h"
#include "ui_draw.h"
#include "ui_model.h"
#include "ui_diag.h"
#include "ui_voicemeter.h"
#include <oleacc.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

typedef struct {
    UiA11yItem *v;
    int n;
    int cap;
} A11yList;

static void copy_w(wchar_t *dst, int cap, const wchar_t *src)
{
    if (!dst || cap <= 0) return;
    if (!src) src = L"";
    wcsncpy(dst, src, (size_t)cap - 1);
    dst[cap - 1] = 0;
}

static void add(A11yList *l, int id, DWORD role, DWORD state, int focusable,
                const wchar_t *action, const wchar_t *name, const wchar_t *value,
                const wchar_t *desc)
{
    UiA11yItem *it;
    if (!l || !l->v || l->n >= l->cap) return;
    it = &l->v[l->n++];
    memset(it, 0, sizeof(*it));
    it->id = id;
    it->role = role;
    if (focusable && !(state & STATE_SYSTEM_UNAVAILABLE))
        state |= STATE_SYSTEM_FOCUSABLE;
    if (id && id == g_ui.focus_id) state |= STATE_SYSTEM_FOCUSED;
    it->state = state;
    it->focusable = (focusable && !(state & STATE_SYSTEM_UNAVAILABLE)) ? 1 : 0;
    copy_w(it->name, (int)(sizeof(it->name) / sizeof(it->name[0])), name);
    copy_w(it->value, (int)(sizeof(it->value) / sizeof(it->value[0])), value);
    copy_w(it->desc, (int)(sizeof(it->desc) / sizeof(it->desc[0])), desc);
    copy_w(it->action, (int)(sizeof(it->action) / sizeof(it->action[0])), action);
}

static void add_button(A11yList *l, int id, const wchar_t *name, int enabled,
                       DWORD extra, const wchar_t *desc)
{
    add(l, id, ROLE_SYSTEM_PUSHBUTTON,
        (enabled ? 0 : STATE_SYSTEM_UNAVAILABLE) | extra, enabled, L"按下",
        name, NULL, desc);
}

static void add_radio(A11yList *l, int id, const wchar_t *name, int enabled,
                      int checked, const wchar_t *desc)
{
    add(l, id, ROLE_SYSTEM_RADIOBUTTON,
        (enabled ? 0 : STATE_SYSTEM_UNAVAILABLE) | (checked ? STATE_SYSTEM_CHECKED : 0),
        enabled, L"选择", name, NULL, desc);
}

static void add_check(A11yList *l, int id, const wchar_t *name, int enabled,
                      int checked, const wchar_t *value, const wchar_t *desc)
{
    add(l, id, ROLE_SYSTEM_CHECKBUTTON,
        (enabled ? 0 : STATE_SYSTEM_UNAVAILABLE) | (checked ? STATE_SYSTEM_CHECKED : 0),
        enabled, L"切换", name, value, desc);
}

static void widen_ascii_local(const char *src, wchar_t *dst, int cap)
{
    int i = 0;
    if (!dst || cap <= 0) return;
    if (src) {
        for (; src[i] && i < cap - 1; i++) dst[i] = (wchar_t)(unsigned char)src[i];
    }
    dst[i] = 0;
}

static int w_eq_ci(const wchar_t *a, const wchar_t *b)
{
    if (!a || !b) return 0;
    while (*a && *b) {
        wchar_t x = *a, y = *b;
        if (x >= L'a' && x <= L'z') x -= 32;
        if (y >= L'a' && y <= L'z') y -= 32;
        if (x != y) return 0;
        a++; b++;
    }
    return *a == *b;
}

static void combo_text(wchar_t *out, int cap)
{
    HWND cb = g_ui.cb_mon_device;
    int sel = cb ? (int)SendMessageW(cb, CB_GETCURSEL, 0, 0) : -1;
    if (out && cap > 0) out[0] = 0;
    if (cb && sel >= 0) {
        if (SendMessageW(cb, CB_GETLBTEXT, (WPARAM)sel, (LPARAM)out) == CB_ERR)
            out[0] = 0;
    }
    if (out && cap > 0 && !out[0]) copy_w(out, cap, L"跟随系统默认");
}

static void edit_text(HWND h, const wchar_t *fallback, wchar_t *out, int cap)
{
    if (!out || cap <= 0) return;
    out[0] = 0;
    if (h) {
        LRESULT n = SendMessageW(h, WM_GETTEXT, (WPARAM)cap, (LPARAM)out);
        if (n <= 0) out[0] = 0;
    }
    if (!h && fallback) copy_w(out, cap, fallback);
}

static void relay_text(const UiRelayView *rv, wchar_t *out, int cap)
{
    swprintf(out, (size_t)cap, L"当前状态：%ls。%ls 轮到%ls：%ls",
             rv->tag, rv->title, rv->turn, rv->next);
}

static void channel_text(const UiChannelView *cv, const wchar_t *phone_vol,
                         wchar_t *out, int cap)
{
    wchar_t sig[96];
    if (cv->signal_known || !cv->flag_on)
        swprintf(sig, 96, L"信号电平 %ls dBFS", cv->signal_text);
    else
        swprintf(sig, 96, L"信号电平 %ls · %ls", cv->signal_text, cv->signal_flag);
    swprintf(out, (size_t)cap,
             L"%ls；来自手机 %ls；%ls；%ls；手机推流 %ls。",
             sig, cv->from_text, cv->peak_text, cv->note, phone_vol);
}

static void drawer_open_state(A11yList *l)
{
    if (g_ui.settings_open) {
        UiSettingsView sv;
        wchar_t buf[512];
        ui_settings_view(&g_ui.prefs, ui_session_locked(), &sv);
        add_button(l, ID_SETTINGS_CLOSE, L"关闭", 1, 0, L"关闭设置抽屉并回到原处");
        swprintf(buf, 512, L"记住的配置：上次的连接方式 %ls；地址或设备 %ls；本地增益 %ls；监听音量 %ls。%ls %ls",
                 sv.remembered_method, sv.remembered_target, sv.remembered_gain,
                 sv.remembered_volume, sv.memory_note, sv.pass_note);
        add(l, 0, ROLE_SYSTEM_STATICTEXT, 0, 0, NULL, buf, NULL, L"设置 · 记住的配置");
        add_button(l, ID_SET_CLEAR, sv.clear_label, sv.clear_enabled, 0,
                   sv.clear_guard[0] ? sv.clear_guard : L"清空已记住的连接方式、地址、设备提示、增益和监听音量");
        add_check(l, ID_SET_AUTORECONNECT, sv.choice1_title, 1, sv.auto_reconnect,
                  sv.auto_reconnect ? L"开" : L"关", sv.choice1_desc);
        add_check(l, ID_SET_AUTOCONNECT, sv.choice2_title, 1, sv.auto_connect_start,
                  sv.auto_connect_start ? L"开" : L"关", sv.choice2_desc);
        add(l, 0, ROLE_SYSTEM_STATICTEXT, 0, 0, NULL, sv.startup_note, NULL,
            sv.startup_title);
        return;
    }
    if (g_ui.diag_open) {
        add_button(l, ID_DIAG_CLOSE, L"关闭", 1, 0, L"关闭排查抽屉并回到原处");
        add_button(l, ID_CLEARLOG, L"清空", 1, 0, L"清空本次记录");
        add_button(l, ID_PAUSELOG, ui_log_paused() ? L"继续更新" : L"暂停更新", 1, 0,
                   ui_log_paused() ? L"继续更新显示；后台一直在记录"
                                   : L"暂停界面刷新；后台继续记录");
        add_button(l, ID_COPYLOG, L"复制当前记录", ui_log_count() > 0, 0,
                   L"复制当前可见快照（暂停时复制冻结的那一份）");
        add_button(l, ID_COPYDIAG, L"复制诊断", 1, 0,
                   L"复制当前现场和最近事件，不包含口令");
        {
            wchar_t buf[160];
            swprintf(buf, 160, L"排查 · 事件记录：%d 条，最新在上%ls。",
                     ui_log_count(), ui_log_paused() ? L"，已暂停（后台仍记录）" : L"");
            add(l, 0, ROLE_SYSTEM_STATICTEXT, 0, 0, NULL, buf, NULL,
                L"排查 · 事件记录；只保留最近 200 条，不含口令");
        }
    }
}

int ui_a11y_build(UiA11yItem *out, int cap)
{
    A11yList l;
    UiStateInput st;
    UiRelayView rv;
    UiChannelView cv;
    UiOutputView ov;
    UiMonitorView mv;
    UiWifiValidation wifi;
    UiDirectValidation dv;
    UiBluetoothView bt;
    UiUsbView usv;
    UiPrimaryView pv;
    UiErrorView ev;
    wchar_t buf[600];
    wchar_t name[512];
    wchar_t desc[340];
    wchar_t gv[64];
    int i;

    if (!out || cap <= 0) return 0;
    l.v = out; l.n = 0; l.cap = cap;

    ui_state_input(&st);
    ui_relay_view(&st, &rv);
    relay_text(&rv, buf, 600);
    add(&l, 0, ROLE_SYSTEM_STATICTEXT, 0, 0, NULL, buf, NULL, L"顶部接力提示（读屏播报）");

    if (g_ui.settings_open || g_ui.diag_open) {
        drawer_open_state(&l);
        return l.n;
    }

    ui_channel_view(&st, ui_meter_phone_db(), ui_meter_signal_db(), ui_meter_peak_db(), &cv);
    ui_output_view(&st, &ov);
    ui_monitor_view(&st, &g_ui.mon, &mv);
    ui_current_wifi_validation(&wifi);
    ui_current_direct_validation(&dv);
    ui_current_bt_view(&bt);
    ui_current_usb_view(&usv);
    ui_primary_view_full(&st, &wifi, &dv, &bt, &usv, &pv);

    /* ---------------- 标题条 ---------------- */
    add_button(&l, ID_SETTINGS, L"设置", 1, 0, L"打开设置抽屉：记住的配置与两个自动开关");
    add_button(&l, ID_THEME, g_ui.dark ? L"外观 · 夜间" : L"外观 · 日间", 1, 0,
               L"切换日间 / 夜间外观");
    add_button(&l, ID_MIN, L"最小化", 1, 0, NULL);
    add_button(&l, ID_MAX, IsZoomed(g_ui.hwnd) ? L"还原" : L"最大化", 1, 0, NULL);
    add_button(&l, ID_CLOSE, L"关闭", 1, 0, L"退出 MicLink");

    /* ---------------- 接入 ---------------- */
    for (i = 0; i < 4; i++) {
        add_radio(&l, ID_TRANS0 + i, ui_method_label(i), !ui_session_locked(),
                  g_ui.transport == i, L"连接方式；当前方式只显示它需要的字段");
    }
    if (ui_session_locked()) {
        UiSummaryRow rows[8];
        int nr = ui_current_lock_summary(rows, 8);
        buf[0] = 0;
        for (i = 0; i < nr; i++) {
            size_t at = wcslen(buf);
            if (at + wcslen(rows[i].label) + wcslen(rows[i].value) + 8
                >= sizeof(buf) / sizeof(buf[0])) break;
            swprintf(buf + at, sizeof(buf) / sizeof(buf[0]) - at, L"%ls：%ls；",
                     rows[i].label, rows[i].value);
        }
        if (buf[0])
            add(&l, 0, ROLE_SYSTEM_STATICTEXT, 0, 0, NULL, buf, NULL,
                L"连接期间的只读摘要；断开或取消后可以修改");
    } else if (g_ui.transport == TRANSPORT_MODE_WIFI) {
        edit_text(g_ui.edit_host, g_ui.form_host, name, 512);
        add(&l, ID_EDIT_HOST, ROLE_SYSTEM_TEXT, 0, 1, NULL, L"手机地址",
            name, L"手机 Wi-Fi 页面显示的地址");
        if (wifi.host_error[0])
            add(&l, 0, ROLE_SYSTEM_ALERT, 0, 0, NULL, wifi.host_error, NULL,
                L"手机地址的就地错误");
        add_button(&l, ID_ADV, L"更多连接设置", 1,
                   g_ui.advanced_open ? STATE_SYSTEM_EXPANDED : STATE_SYSTEM_COLLAPSED,
                   L"控制端口、媒体端口、采样率与缓冲；启动条件改动在下一次连接时生效");
        if (g_ui.advanced_open) {
            edit_text(g_ui.edit_port, g_ui.form_port, name, 512);
            add(&l, ID_EDIT_PORT, ROLE_SYSTEM_TEXT, 0, 1, NULL, L"控制端口",
                name, L"1 到 65535；下一次连接时生效");
            edit_text(g_ui.edit_media, g_ui.form_media, name, 512);
            add(&l, ID_EDIT_MEDIA, ROLE_SYSTEM_TEXT, 0, 1, NULL, L"媒体端口",
                name, L"留空随机；下一次连接时生效");
            if (wifi.port_error[0])
                add(&l, 0, ROLE_SYSTEM_ALERT, 0, 0, NULL, wifi.port_error, NULL,
                    L"控制端口的就地错误");
            if (wifi.media_error[0])
                add(&l, 0, ROLE_SYSTEM_ALERT, 0, 0, NULL, wifi.media_error, NULL,
                    L"媒体端口的就地错误");
            {
                static const wchar_t *rl[3] = { L"48 kHz", L"16 kHz", L"8 kHz" };
                static const wchar_t *bl[3] = { L"26 ms", L"60 ms", L"120 ms" };
                for (i = 0; i < 3; i++)
                    add_radio(&l, ID_RATE0 + i, rl[i], 1, g_ui.seg_rate == i,
                              L"采样率；启动条件，下一次连接时生效");
                for (i = 0; i < 3; i++)
                    add_radio(&l, ID_BUF0 + i, bl[i], 1, g_ui.buf_idx == i,
                              L"缓冲；启动条件，下一次连接时生效");
            }
        }
    } else if (g_ui.transport == TRANSPORT_MODE_DIRECT) {
        add_button(&l, ID_WPS, L"WPS 配对（免口令）", 1, 0,
                   L"打开手机选择窗口并通过 WPS PBC 配对；需要在手机上确认连接邀请");
        add_button(&l, ID_WPS_MANUAL,
                   g_ui.direct_manual_open ? L"收起口令加入" : L"使用组名与口令加入（备用）",
                   1, g_ui.direct_manual_open ? STATE_SYSTEM_EXPANDED : STATE_SYSTEM_COLLAPSED,
                   L"备用口令加入方式；展开后填写组名、口令和无线网卡");
        if (g_ui.direct_manual_open) {
        edit_text(g_ui.edit_ssid, g_ui.form_ssid, name, 512);
        add(&l, ID_EDIT_SSID, ROLE_SYSTEM_TEXT, 0, 1, NULL, L"组名",
            name, L"手机无线直连页面显示的组名");
        if (dv.ssid_error[0])
            add(&l, 0, ROLE_SYSTEM_ALERT, 0, 0, NULL, dv.ssid_error, NULL,
                L"组名的就地错误");
        edit_text(g_ui.edit_pass, g_ui.form_pass, name, 512);
        add(&l, ID_EDIT_PASS, ROLE_SYSTEM_TEXT,
            g_ui.direct_show_pass ? 0 : STATE_SYSTEM_PROTECTED, 1, NULL, L"口令",
            g_ui.direct_show_pass ? name : L"",
            g_ui.direct_show_pass ? L"口令当前明文显示" : L"口令已隐藏；按「显示」后才会朗读");
        if (dv.pass_error[0])
            add(&l, 0, ROLE_SYSTEM_ALERT, 0, 0, NULL, dv.pass_error, NULL,
                L"口令的就地错误");
        add_button(&l, ID_PASS_TOGGLE, g_ui.direct_show_pass ? L"隐藏" : L"显示", 1, 0,
                   g_ui.direct_show_pass ? L"隐藏口令" : L"显示口令");
        for (i = 0; i < g_lo.adapter_row_count && i < 8; i++) {
            UiDirectAdapter a;
            wchar_t status[220], note[320];
            int sel_ok;
            ui_direct_adapter_get(i, &a);
            ui_direct_adapter_status(&a, status, 220);
            note[0] = 0;
            ui_direct_adapter_note(&a, note, 320);
            swprintf(desc, 340, L"%ls%ls%ls", status, note[0] ? L" " : L"", note);
            sel_ok = ui_direct_adapter_selectable(&a);
            add_radio(&l, ID_ADAPTER0 + i, a.name, sel_ok,
                      sel_ok && i == g_ui.direct_sel, desc);
        }
        if (dv.adapter_error[0])
            add(&l, 0, ROLE_SYSTEM_ALERT, 0, 0, NULL, dv.adapter_error, NULL,
                L"无线网卡选择的就地错误");
        add(&l, 0, ROLE_SYSTEM_STATICTEXT, 0, 0, NULL, ui_direct_hint_text(), NULL,
            L"无线直连加入说明：只使用所选网卡，产品不切换默认路由或上网网卡");
        }
    } else if (g_ui.transport == TRANSPORT_MODE_BLUETOOTH) {
        for (i = 0; i < g_lo.bt_dev_count && i < UI_BT_MAX_PAIRED; i++) {
            wchar_t addr[16];
            widen_ascii_local(g_ui.bt_devices[i].address, addr, 16);
            if (g_ui.bt_devices[i].name[0]) copy_w(name, 512, g_ui.bt_devices[i].name);
            else copy_w(name, 512, addr);
            add_radio(&l, ID_BT_DEV0 + i, name, 1,
                      !g_ui.bt_manual && w_eq_ci(g_ui.form_bt_addr, addr),
                      L"已配对的蓝牙手机");
        }
        if (!IsRectEmpty(&g_lo.btn_bt_settings))
            add_button(&l, ID_BT_OPEN_SETTINGS, L"打开蓝牙设置", 1, 0,
                       L"在系统设置里配对手机；MicLink 不替你配对");
        if (!IsRectEmpty(&g_lo.btn_bt_recheck))
            add_button(&l, ID_BT_RECHECK, L"重新检查", 1, 0, L"重新读取已配对的蓝牙设备");
        if (!IsRectEmpty(&g_lo.btn_adv)) {
            add_button(&l, ID_ADV, L"更多连接设置", 1,
                       g_ui.advanced_open ? STATE_SYSTEM_EXPANDED : STATE_SYSTEM_COLLAPSED,
                       L"手动 12 位蓝牙地址只在高级里");
        }
        if (g_ui.advanced_open) {
            add_check(&l, ID_BT_MANUAL, L"改用手动输入 12 位蓝牙地址", 1,
                      g_ui.bt_manual, NULL,
                      L"平时从已配对设备里选；只有列表里找不到时才需要手动地址");
            if (g_ui.bt_manual) {
                edit_text(g_ui.edit_bt, g_ui.form_bt_manual, name, 512);
                add(&l, ID_EDIT_BT, ROLE_SYSTEM_TEXT, 0, 1, NULL, L"蓝牙地址",
                    name, L"12 位十六进制，可带冒号、连字符或空格");
                if (bt.manual_error[0])
                    add(&l, 0, ROLE_SYSTEM_ALERT, 0, 0, NULL, bt.manual_error, NULL,
                        L"手动蓝牙地址的就地错误");
            }
        } else if (bt.guard[0]) {
            add(&l, 0, ROLE_SYSTEM_STATICTEXT, 0, 0, NULL, bt.guard, NULL,
                L"连接手机前需要处理");
        }
    } else if (g_ui.transport == TRANSPORT_MODE_USB) {
        if (usv.state == UI_USB_MULTI) {
            for (i = 0; i < g_lo.usb_dev_count && i < UI_USB_MAX_DEVICES; i++) {
                wchar_t ser[UI_USB_SERIAL_MAX];
                widen_ascii_local(g_ui.usb_probe.serials[i], ser, UI_USB_SERIAL_MAX);
                add_radio(&l, ID_USB_DEV0 + i, ser, 1,
                          w_eq_ci(g_ui.form_usb_serial, ser), L"选择要连接的 USB 手机序列号");
            }
        }
        if (!IsRectEmpty(&g_lo.btn_usb_recheck))
            add_button(&l, ID_USB_RECHECK, L"重新检查", 1, 0, L"重新检查 ADB 与 USB 调试授权");
        if (!IsRectEmpty(&g_lo.btn_usb_help))
            add_button(&l, ID_USB_HELP, L"怎么准备 ADB", 1, 0,
                       L"显示准备 ADB 的步骤；MicLink 不会自动下载");
        swprintf(buf, 600, L"%ls：%ls", usv.title, usv.detail);
        add(&l, 0, ROLE_SYSTEM_STATICTEXT, 0, 0, NULL, buf, NULL, L"USB 准备检查");
    }

    if (st.has_error && !g_ui.running) {
        ui_current_error_view(&ev);
        swprintf(buf, 600, L"这里没有成功：%ls %ls %ls", ev.fact, ev.cause, ev.next);
        add(&l, 0, ROLE_SYSTEM_ALERT, 0, 0, NULL, buf, NULL, L"就地错误：事实、可能原因与下一步");
        if (!IsRectEmpty(&g_lo.btn_error_diag))
            add_button(&l, ID_ERROR_DIAG, L"查看排查", 1, 0, L"打开排查抽屉查看原始错误");
    }
    if (!IsRectEmpty(&g_lo.btn_conn))
        add_button(&l, ID_CONN, pv.label, pv.enabled, 0,
                   pv.guard[0] ? pv.guard : (pv.helper[0] ? pv.helper : NULL));

    /* ---------------- 通道 ---------------- */
    {
        wchar_t pvol[32];
        int pvnum = (g_ui.running && g_ui.st.state == ST_STREAMING && g_ui.st.vol >= 0)
                    ? g_ui.st.vol : -1;
        ui_phone_vol_text(pvnum, pvol, 32);
        channel_text(&cv, pvol, buf, 600);
        add(&l, 0, ROLE_SYSTEM_STATICTEXT, 0, 0, NULL, buf, NULL,
            L"信号电平（本地增益之后、本地静音之前）；来自手机是本地增益前；未知显示横线");
    }
    ui_gain_value_text(gv, 64, g_ui.gain_db10);
    add(&l, ID_SLIDER, ROLE_SYSTEM_SLIDER, 0, 1, NULL, L"本地增益", gv,
        L"实时生效。方向键微调，PageUp / PageDown 每次 10%，Home 最小、End 最大");
    add_check(&l, ID_GAINEXT, L"扩展增益", 1, g_ui.gain_ext,
              g_ui.gain_ext ? L"上限 +14.0 dB（501%）" : L"上限 +6.0 dB（200%）",
              L"扩展后上限 +14.0 dB / 501%；输入大时会提示削波");
    add_check(&l, ID_MUTE, L"本地静音", cv.can_mute, g_ui.mute,
              !cv.can_mute ? L"连上后可用" : (g_ui.mute ? L"已开启 · 只拦输出" : L"未开启"),
              L"只截断送到虚拟麦克风和本机监听的输出；不清空主表，也不改变手机发送");

    /* ---------------- 输出与监听 ---------------- */
    swprintf(buf, 600, L"虚拟麦克风：%ls。%ls", ui_driver_badge(st.driver_state),
             ui_driver_description(st.driver_state));
    add(&l, 0, ROLE_SYSTEM_STATICTEXT, 0, 0, NULL, buf, NULL, L"虚拟麦克风驱动状态");
    {
        int en = ui_driver_action_enabled(g_ui.drv.state);
        add_button(&l, ID_DRVACT, ui_driver_action_label(g_ui.drv.state), en, 0,
                   en ? NULL : ui_driver_guard(g_ui.drv.state));
    }
    if (!IsRectEmpty(&g_lo.out_driver_alt)) {
        const wchar_t *alt = ui_driver_alt_label(g_ui.drv.state);
        add(&l, ID_DRVRECHECK, ROLE_SYSTEM_LINK, 0, 1, L"按下", alt, NULL,
            L"重新检查驱动状态");
    }
    add(&l, ID_HELP, ROLE_SYSTEM_LINK, 0, 1, L"按下", L"命令行说明书", NULL,
        L"打开命令行用法说明");
    if (!IsRectEmpty(&g_lo.btn_uninstall)) {
        add(&l, ID_UNINSTALL, ROLE_SYSTEM_LINK, 0, 1, L"按下", L"卸载驱动", NULL,
            L"卸载虚拟麦克风驱动");
    }
    swprintf(buf, 600, L"输出状态：%ls。%ls", ov.label, ov.note);
    add(&l, 0, ROLE_SYSTEM_STATICTEXT, 0, 0, NULL, buf, NULL,
        L"输出状态只读真实写入与驱动事实，不代表手机在发送");
    swprintf(buf, 600, L"本机监听：%ls。%ls%ls", mv.badge, mv.note,
             mv.mute_note[0] ? mv.mute_note : L"");
    add(&l, 0, ROLE_SYSTEM_STATICTEXT, 0, 0, NULL, buf, NULL,
        L"本机监听是独立旁路，不等于虚拟麦克风输出成功");
    add_check(&l, ID_MON_SW, L"本机监听", 1, mv.on, mv.badge, mv.note);
    add(&l, ID_MON_VOL, ROLE_SYSTEM_SLIDER, 0, 1, NULL, L"监听音量", mv.volume,
        L"独立于本地增益的监听旁路音量。方向键微调 5%，PageUp / PageDown 每次 10%，Home 0、End 100");
    combo_text(name, 512);
    add(&l, ID_MON_DEVICE, ROLE_SYSTEM_COMBOBOX, 0, 1, L"打开", L"输出设备", name,
        L"本机监听使用的输出设备；用上下键选择");
    add_button(&l, ID_MONITOR, L"打开监听实验室", 1, 0,
               L"Ring Out、AEC、延迟与重置只影响监听副本，不会自动开启");

    /* ---------------- 底部 ---------------- */
    add_button(&l, ID_DIAG, L"排查", 1, 0, L"打开排查抽屉：事件记录、暂停、复制与清空");
    add_button(&l, ID_COPYDIAG, L"复制诊断", 1, 0,
               L"复制当前现场和最近事件，不包含口令等敏感值");
    if (g_ui.toast[0] && g_ui.toast_until
        && (long)(GetTickCount() - g_ui.toast_until) < 0) {
        add(&l, 0, ROLE_SYSTEM_STATICTEXT, 0, 0, NULL, g_ui.toast, NULL, L"操作反馈");
    }
    return l.n;
}

/* ---------------------------------------------------------------- 控件矩形 */
int ui_a11y_rect(int id, RECT *out)
{
    RECT r;
    SetRectEmpty(&r);
    if (!out) return 0;
    switch (id) {
    case ID_SETTINGS: r = g_lo.btn_settings; break;
    case ID_THEME: r = g_lo.btn_theme; break;
    case ID_MIN: r = g_lo.btn_min; break;
    case ID_MAX: r = g_lo.btn_max; break;
    case ID_CLOSE: r = g_lo.btn_close; break;
    case ID_TRANS0: case ID_TRANS1: case ID_TRANS2: case ID_TRANS3:
        r = g_lo.seg_trans[id - ID_TRANS0]; break;
    case ID_EDIT_HOST: r = g_lo.ed_host; break;
    case ID_EDIT_PORT: r = g_lo.ed_port; break;
    case ID_EDIT_MEDIA: r = g_lo.ed_media; break;
    case ID_EDIT_SSID: r = g_lo.ed_ssid; break;
    case ID_EDIT_PASS: r = g_lo.ed_pass; break;
    case ID_EDIT_BT: r = g_lo.ed_bt; break;
    case ID_PASS_TOGGLE: r = g_lo.btn_pass; break;
    case ID_WPS: r = g_lo.btn_wps; break;
    case ID_WPS_MANUAL: r = g_lo.btn_wps_manual; break;
    case ID_ADV: r = g_lo.btn_adv; break;
    case ID_RATE0: case ID_RATE1: case ID_RATE2:
        r = g_lo.seg_rate[id - ID_RATE0]; break;
    case ID_BUF0: case ID_BUF1: case ID_BUF2:
        r = g_lo.seg_buf[id - ID_BUF0]; break;
    case ID_BT_MANUAL: r = g_lo.btn_bt_manual; break;
    case ID_BT_RECHECK: r = g_lo.btn_bt_recheck; break;
    case ID_BT_OPEN_SETTINGS: r = g_lo.btn_bt_settings; break;
    case ID_USB_RECHECK: r = g_lo.btn_usb_recheck; break;
    case ID_USB_HELP: r = g_lo.btn_usb_help; break;
    case ID_CONN: r = g_lo.btn_conn; break;
    case ID_ERROR_DIAG: r = g_lo.btn_error_diag; break;
    case ID_SLIDER: r = g_lo.slider; break;
    case ID_GAINEXT: r = g_lo.sw_gainext; break;
    case ID_MUTE: r = g_lo.sw_mute; break;
    case ID_DRVACT: r = g_lo.out_driver_act; break;
    case ID_DRVRECHECK: r = g_lo.out_driver_alt; break;
    case ID_HELP: r = g_lo.btn_help; break;
    case ID_UNINSTALL: r = g_lo.btn_uninstall; break;
    case ID_MON_SW: r = g_lo.sw_monitor; break;
    case ID_MON_VOL: r = g_lo.slider_mon; break;
    case ID_MON_DEVICE: r = g_lo.cb_mon_device; break;
    case ID_MONITOR: r = g_lo.btn_monitor; break;
    case ID_DIAG: r = g_lo.btn_diag; break;
    case ID_COPYDIAG: r = g_lo.btn_copy_diag; break;
    case ID_DIAG_CLOSE: r = g_lo.diag_close; break;
    case ID_CLEARLOG: r = g_lo.diag_clear; break;
    case ID_PAUSELOG: r = g_lo.diag_pause; break;
    case ID_COPYLOG: r = g_lo.diag_copy; break;
    case ID_SETTINGS_CLOSE: r = g_lo.set_close; break;
    case ID_SET_CLEAR: r = g_lo.set_clear; break;
    case ID_SET_AUTORECONNECT: r = g_lo.set_choice1; break;
    case ID_SET_AUTOCONNECT: r = g_lo.set_choice2; break;
    default:
        if (id >= ID_ADAPTER0 && id < ID_ADAPTER0 + 8)
            r = g_lo.adapter_rows[id - ID_ADAPTER0];
        else if (id >= ID_BT_DEV0 && id < ID_BT_DEV0 + UI_BT_MAX_PAIRED)
            r = g_lo.bt_dev[id - ID_BT_DEV0];
        else if (id >= ID_USB_DEV0 && id < ID_USB_DEV0 + UI_USB_MAX_DEVICES)
            r = g_lo.usb_dev[id - ID_USB_DEV0];
        break;
    }
    if (IsRectEmpty(&r)) return 0;
    *out = r;
    return 1;
}

int ui_a11y_focus_step(int current_id, int dir)
{
    UiA11yItem items[96];
    int n = ui_a11y_build(items, 96);
    int idx = -1, k;
    if (n <= 0) return 0;
    if (dir == 0) dir = 1;
    for (k = 0; k < n; k++)
        if (items[k].id && items[k].id == current_id) { idx = k; break; }
    if (idx < 0) idx = dir > 0 ? -1 : 0;
    for (k = 0; k < n; k++) {
        int j = (idx + dir * (k + 1)) % n;
        if (j < 0) j += n;
        if (items[j].id && items[j].focusable
            && !(items[j].state & STATE_SYSTEM_UNAVAILABLE))
            return items[j].id;
    }
    return 0;
}

/* ---------------------------------------------------------------- MSAA 提供者 */
typedef struct {
    IAccessible iface;
    LONG refs;
    HWND hwnd;
} A11yObj;

static A11yObj g_acc;
static int g_acc_ready;

static int child_item(LONG cid, UiA11yItem *out)
{
    UiA11yItem items[96];
    int n = ui_a11y_build(items, 96);
    if (!out || cid < 1 || cid > n) return 0;
    *out = items[cid - 1];
    return 1;
}

static int child_id_for(int control_id)
{
    UiA11yItem items[96];
    int n = ui_a11y_build(items, 96), i;
    for (i = 0; i < n; i++)
        if (items[i].id && items[i].id == control_id) return i + 1;
    return 0;
}

static HRESULT STDMETHODCALLTYPE acc_QueryInterface(IAccessible *This, REFIID riid, void **ppv)
{
    if (!ppv) return E_POINTER;
    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDispatch)
        || IsEqualIID(riid, &IID_IAccessible)) {
        *ppv = This;
        This->lpVtbl->AddRef(This);
        return S_OK;
    }
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE acc_AddRef(IAccessible *This)
{
    A11yObj *o = (A11yObj *)This;
    return (ULONG)InterlockedIncrement(&o->refs);
}

static ULONG STDMETHODCALLTYPE acc_Release(IAccessible *This)
{
    A11yObj *o = (A11yObj *)This;
    return (ULONG)InterlockedDecrement(&o->refs);
}

static HRESULT STDMETHODCALLTYPE acc_GetTypeInfoCount(IAccessible *This, UINT *pctinfo)
{
    (void)This;
    if (!pctinfo) return E_POINTER;
    *pctinfo = 0;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE acc_GetTypeInfo(IAccessible *This, UINT i, LCID lcid,
                                                 ITypeInfo **p)
{ (void)This; (void)i; (void)lcid; if (p) *p = NULL; return E_NOTIMPL; }

static HRESULT STDMETHODCALLTYPE acc_GetIDsOfNames(IAccessible *This, REFIID riid,
                                                   LPOLESTR *names, UINT n, LCID lcid,
                                                   DISPID *ids)
{ (void)This; (void)riid; (void)names; (void)n; (void)lcid; (void)ids; return E_NOTIMPL; }

static HRESULT STDMETHODCALLTYPE acc_Invoke(IAccessible *This, DISPID id, REFIID riid,
                                            LCID lcid, WORD flags, DISPPARAMS *params,
                                            VARIANT *res, EXCEPINFO *ei, UINT *argerr)
{ (void)This; (void)id; (void)riid; (void)lcid; (void)flags; (void)params; (void)res;
  (void)ei; (void)argerr; return E_NOTIMPL; }

static HRESULT STDMETHODCALLTYPE acc_get_accParent(IAccessible *This, IDispatch **pp)
{
    (void)This;
    if (!pp) return E_POINTER;
    *pp = NULL;
    return S_FALSE;
}

static LONG count_children(void)
{
    UiA11yItem items[96];
    return (LONG)ui_a11y_build(items, 96);
}

static HRESULT STDMETHODCALLTYPE acc_get_accChildCount(IAccessible *This, LONG *count)
{
    (void)This;
    if (!count) return E_POINTER;
    *count = count_children();
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE acc_get_accChild(IAccessible *This, VARIANT var,
                                                  IDispatch **pp)
{
    LONG cid;
    (void)This;
    if (!pp) return E_POINTER;
    *pp = NULL;
    if (var.vt != VT_I4) return E_INVALIDARG;
    cid = var.lVal;
    if (cid < 1 || cid > count_children()) return E_INVALIDARG;
    return S_FALSE;                 /* 简单子元素，由本对象直接提供名称/角色/状态 */
}

static HRESULT STDMETHODCALLTYPE acc_get_accName(IAccessible *This, VARIANT var, BSTR *name)
{
    A11yObj *o = (A11yObj *)This;
    UiA11yItem it;
    (void)o;
    if (!name) return E_POINTER;
    *name = NULL;
    if (var.vt != VT_I4) return E_INVALIDARG;
    if (var.lVal == CHILDID_SELF) {
        *name = SysAllocString(L"MicLink");
        return *name ? S_OK : E_OUTOFMEMORY;
    }
    if (!child_item(var.lVal, &it)) return E_INVALIDARG;
    if (!it.name[0]) return S_FALSE;
    *name = SysAllocString(it.name);
    return *name ? S_OK : E_OUTOFMEMORY;
}

static HRESULT STDMETHODCALLTYPE acc_get_accValue(IAccessible *This, VARIANT var, BSTR *val)
{
    UiA11yItem it;
    (void)This;
    if (!val) return E_POINTER;
    *val = NULL;
    if (var.vt != VT_I4) return E_INVALIDARG;
    if (!child_item(var.lVal, &it)) return E_INVALIDARG;
    if (!it.value[0]) return S_FALSE;
    *val = SysAllocString(it.value);
    return *val ? S_OK : E_OUTOFMEMORY;
}

static HRESULT STDMETHODCALLTYPE acc_get_accDescription(IAccessible *This, VARIANT var,
                                                        BSTR *desc)
{
    UiA11yItem it;
    (void)This;
    if (!desc) return E_POINTER;
    *desc = NULL;
    if (var.vt != VT_I4) return E_INVALIDARG;
    if (var.lVal == CHILDID_SELF) {
        *desc = SysAllocString(L"MicLink 接收与输出控制台：接入、通道、输出与监听");
        return *desc ? S_OK : E_OUTOFMEMORY;
    }
    if (!child_item(var.lVal, &it)) return E_INVALIDARG;
    if (!it.desc[0]) return S_FALSE;
    *desc = SysAllocString(it.desc);
    return *desc ? S_OK : E_OUTOFMEMORY;
}

static HRESULT STDMETHODCALLTYPE acc_get_accRole(IAccessible *This, VARIANT var, VARIANT *role)
{
    UiA11yItem it;
    (void)This;
    if (!role) return E_POINTER;
    VariantInit(role);
    if (var.vt != VT_I4) return E_INVALIDARG;
    if (var.lVal == CHILDID_SELF) {
        role->vt = VT_I4;
        role->lVal = ROLE_SYSTEM_WINDOW;
        return S_OK;
    }
    if (!child_item(var.lVal, &it)) return E_INVALIDARG;
    role->vt = VT_I4;
    role->lVal = (LONG)it.role;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE acc_get_accState(IAccessible *This, VARIANT var, VARIANT *state)
{
    UiA11yItem it;
    (void)This;
    if (!state) return E_POINTER;
    VariantInit(state);
    if (var.vt != VT_I4) return E_INVALIDARG;
    if (var.lVal == CHILDID_SELF) {
        state->vt = VT_I4;
        state->lVal = STATE_SYSTEM_FOCUSABLE;
        return S_OK;
    }
    if (!child_item(var.lVal, &it)) return E_INVALIDARG;
    state->vt = VT_I4;
    state->lVal = (LONG)it.state;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE acc_get_accHelp(IAccessible *This, VARIANT var, BSTR *help)
{
    (void)This; (void)var;
    if (help) *help = NULL;
    return S_FALSE;
}

static HRESULT STDMETHODCALLTYPE acc_get_accHelpTopic(IAccessible *This, BSTR *file,
                                                       VARIANT var, LONG *topic)
{
    (void)This; (void)var;
    if (file) *file = NULL;
    if (topic) *topic = 0;
    return S_FALSE;
}

static HRESULT STDMETHODCALLTYPE acc_get_accKeyboardShortcut(IAccessible *This, VARIANT var,
                                                             BSTR *sc)
{
    (void)This; (void)var;
    if (sc) *sc = NULL;
    return S_FALSE;
}

static HRESULT STDMETHODCALLTYPE acc_get_accFocus(IAccessible *This, VARIANT *var)
{
    int cid;
    (void)This;
    if (!var) return E_POINTER;
    VariantInit(var);
    cid = g_ui.focus_id ? child_id_for(g_ui.focus_id) : 0;
    if (cid <= 0) {
        HWND f = GetFocus();
        HWND root = f ? GetAncestor(f, GA_ROOT) : NULL;
        if (!root || root != g_ui.hwnd) return S_FALSE;
        var->vt = VT_I4;
        var->lVal = CHILDID_SELF;
        return S_OK;
    }
    var->vt = VT_I4;
    var->lVal = cid;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE acc_get_accSelection(IAccessible *This, VARIANT *var)
{
    (void)This;
    if (!var) return E_POINTER;
    VariantInit(var);
    return S_FALSE;
}

static HRESULT STDMETHODCALLTYPE acc_get_accDefaultAction(IAccessible *This, VARIANT var,
                                                          BSTR *action)
{
    UiA11yItem it;
    (void)This;
    if (!action) return E_POINTER;
    *action = NULL;
    if (var.vt != VT_I4) return E_INVALIDARG;
    if (!child_item(var.lVal, &it)) return E_INVALIDARG;
    if (!it.action[0]) return S_FALSE;
    *action = SysAllocString(it.action);
    return *action ? S_OK : E_OUTOFMEMORY;
}

static HRESULT STDMETHODCALLTYPE acc_accSelect(IAccessible *This, LONG flags, VARIANT var)
{
    UiA11yItem it;
    (void)This;
    if (var.vt != VT_I4) return E_INVALIDARG;
    if (!child_item(var.lVal, &it)) return E_INVALIDARG;
    if (it.id && (flags & SELFLAG_TAKEFOCUS)) {
        ui_focus_control(it.id, 1);
        return S_OK;
    }
    return S_FALSE;
}

static HRESULT STDMETHODCALLTYPE acc_accLocation(IAccessible *This, LONG *px, LONG *py,
                                                 LONG *pw, LONG *ph, VARIANT var)
{
    UiA11yItem it;
    RECT r;
    POINT tl, br;
    (void)This;
    if (!px || !py || !pw || !ph) return E_POINTER;
    *px = *py = *pw = *ph = 0;
    if (var.vt != VT_I4) return E_INVALIDARG;
    if (var.lVal == CHILDID_SELF) {
        RECT cr, wr;
        GetClientRect(g_ui.hwnd, &cr);
        GetWindowRect(g_ui.hwnd, &wr);
        *px = wr.left; *py = wr.top;
        *pw = cr.right - cr.left; *ph = cr.bottom - cr.top;
        return S_OK;
    }
    if (!child_item(var.lVal, &it)) return E_INVALIDARG;
    if (!it.id || !ui_a11y_rect(it.id, &r)) return E_INVALIDARG;
    tl.x = r.left; tl.y = r.top;
    br.x = r.right; br.y = r.bottom;
    ClientToScreen(g_ui.hwnd, &tl);
    ClientToScreen(g_ui.hwnd, &br);
    *px = tl.x; *py = tl.y;
    *pw = br.x - tl.x; *ph = br.y - tl.y;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE acc_accNavigate(IAccessible *This, LONG dir, VARIANT start,
                                                 VARIANT *end)
{
    (void)This; (void)dir; (void)start;
    if (end) VariantInit(end);
    return S_FALSE;
}

static HRESULT STDMETHODCALLTYPE acc_accHitTest(IAccessible *This, LONG x, LONG y,
                                                VARIANT *var)
{
    POINT p;
    UiA11yItem items[96];
    int n, i;
    (void)This;
    if (!var) return E_POINTER;
    VariantInit(var);
    p.x = x; p.y = y;
    ScreenToClient(g_ui.hwnd, &p);
    n = ui_a11y_build(items, 96);
    for (i = n - 1; i >= 0; i--) {
        RECT r;
        if (!items[i].id || !ui_a11y_rect(items[i].id, &r)) continue;
        if (PtInRect(&r, p)) {
            var->vt = VT_I4;
            var->lVal = i + 1;
            return S_OK;
        }
    }
    var->vt = VT_I4;
    var->lVal = CHILDID_SELF;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE acc_accDoDefaultAction(IAccessible *This, VARIANT var)
{
    UiA11yItem it;
    (void)This;
    if (var.vt != VT_I4) return E_INVALIDARG;
    if (!child_item(var.lVal, &it)) return E_INVALIDARG;
    if (!it.action[0] || !it.id) return DISP_E_MEMBERNOTFOUND;
    if (it.state & STATE_SYSTEM_UNAVAILABLE) return E_ACCESSDENIED;
    ui_activate_control(it.id);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE acc_put_accName(IAccessible *This, VARIANT var, BSTR name)
{ (void)This; (void)var; (void)name; return E_NOTIMPL; }

static HRESULT STDMETHODCALLTYPE acc_put_accValue(IAccessible *This, VARIANT var, BSTR value)
{ (void)This; (void)var; (void)value; return E_NOTIMPL; }

static IAccessibleVtbl g_acc_vtbl = {
    acc_QueryInterface,
    acc_AddRef,
    acc_Release,
    acc_GetTypeInfoCount,
    acc_GetTypeInfo,
    acc_GetIDsOfNames,
    acc_Invoke,
    acc_get_accParent,
    acc_get_accChildCount,
    acc_get_accChild,
    acc_get_accName,
    acc_get_accValue,
    acc_get_accDescription,
    acc_get_accRole,
    acc_get_accState,
    acc_get_accHelp,
    acc_get_accHelpTopic,
    acc_get_accKeyboardShortcut,
    acc_get_accFocus,
    acc_get_accSelection,
    acc_get_accDefaultAction,
    acc_accSelect,
    acc_accLocation,
    acc_accNavigate,
    acc_accHitTest,
    acc_accDoDefaultAction,
    acc_put_accName,
    acc_put_accValue
};

LRESULT ui_a11y_wm_getobject(HWND hwnd, WPARAM wparam, LPARAM lparam)
{
    if (!hwnd || (LONG)lparam != OBJID_CLIENT) return 0;
    if (!g_acc_ready) {
        memset(&g_acc, 0, sizeof(g_acc));
        g_acc.iface.lpVtbl = &g_acc_vtbl;
        g_acc.refs = 1;
        g_acc.hwnd = hwnd;
        g_acc_ready = 1;
    }
    InterlockedIncrement(&g_acc.refs);
    {
        LRESULT lr = LresultFromObject(&IID_IAccessible, wparam, (LPUNKNOWN)(void *)&g_acc.iface);
        if (!lr) InterlockedDecrement(&g_acc.refs);
        return lr;
    }
}

/* ---------------------------------------------------------------- 读屏事件 */
void ui_a11y_notify_focus(int control_id)
{
    int cid;
    if (!g_ui.hwnd) return;
    cid = control_id ? child_id_for(control_id) : 0;
    if (cid > 0)
        NotifyWinEvent(EVENT_OBJECT_FOCUS, g_ui.hwnd, OBJID_CLIENT, cid);
}

void ui_a11y_notify_state(void)
{
    int cid;
    if (!g_ui.hwnd) return;
    cid = g_ui.focus_id ? child_id_for(g_ui.focus_id) : 0;
    if (cid > 0)
        NotifyWinEvent(EVENT_OBJECT_STATECHANGE, g_ui.hwnd, OBJID_CLIENT, cid);
    NotifyWinEvent(EVENT_OBJECT_LIVEREGIONCHANGED, g_ui.hwnd, OBJID_CLIENT, 1);
}

void ui_a11y_notify_value(void)
{
    int cid;
    if (!g_ui.hwnd) return;
    cid = g_ui.focus_id ? child_id_for(g_ui.focus_id) : 0;
    if (cid > 0)
        NotifyWinEvent(EVENT_OBJECT_VALUECHANGE, g_ui.hwnd, OBJID_CLIENT, cid);
}

void ui_a11y_notify_live(void)
{
    if (!g_ui.hwnd) return;
    /* child 1 固定是顶部的「当前状态」静态文本；名称变化时读屏可以播报。 */
    NotifyWinEvent(EVENT_OBJECT_NAMECHANGE, g_ui.hwnd, OBJID_CLIENT, 1);
    NotifyWinEvent(EVENT_OBJECT_LIVEREGIONCHANGED, g_ui.hwnd, OBJID_CLIENT, 1);
}
