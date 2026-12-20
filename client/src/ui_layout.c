/* ui_layout.c — 04 Windows 控制台布局与命中测试
 *
 * 三栏常驻；控制台在虚拟画布上排布：宽 = max(窗口宽, 1024 逻辑像素)，
 * 高 = 最长一栏。滚动只作用于控制台可视区（接力条与底部会话条固定）。
 */
#include "ui_layout.h"
#include "ui_draw.h"
#include "ui_voicemeter.h"
#include <string.h>
#include <wchar.h>

UiLayout g_lo;

int ui_title_h(void)  { return sd(42); }
int ui_relay_h(void)  { return sd(UI_RELAY_H); }
int ui_footer_h(void) { return sd(UI_FOOTER_H); }

/* 文档坐标 → 客户区坐标（只减纵向滚动；横向由调用方先减 scroll_x）。 */
static RECT R4(int l, int t_doc, int r, int b_doc)
{
    RECT x;
    x.left = l;
    x.top = t_doc - g_ui.scroll_y;
    x.right = r;
    x.bottom = b_doc - g_ui.scroll_y;
    return x;
}

static void empty_rects(void)
{
    int i;
    memset(&g_lo, 0, sizeof(g_lo));
    for (i = 0; i < 4; i++) SetRectEmpty(&g_lo.seg_trans[i]);
    for (i = 0; i < 3; i++) { SetRectEmpty(&g_lo.seg_rate[i]); SetRectEmpty(&g_lo.seg_buf[i]); }
    SetRectEmpty(&g_lo.ed_host); SetRectEmpty(&g_lo.ed_port); SetRectEmpty(&g_lo.ed_media);
    SetRectEmpty(&g_lo.ed_ssid); SetRectEmpty(&g_lo.ed_pass); SetRectEmpty(&g_lo.btn_pass);
    SetRectEmpty(&g_lo.btn_wps);
    SetRectEmpty(&g_lo.btn_wps_manual);
    g_lo.adapter_row_count = 0;
    SetRectEmpty(&g_lo.btn_adv); SetRectEmpty(&g_lo.btn_conn);
    SetRectEmpty(&g_lo.btn_error_diag);
    SetRectEmpty(&g_lo.slider); SetRectEmpty(&g_lo.sw_mute); SetRectEmpty(&g_lo.sw_gainext);
    SetRectEmpty(&g_lo.out_driver_act); SetRectEmpty(&g_lo.out_driver_alt);
    SetRectEmpty(&g_lo.btn_uninstall); SetRectEmpty(&g_lo.btn_help);
    SetRectEmpty(&g_lo.btn_monitor);
    SetRectEmpty(&g_lo.sw_monitor); SetRectEmpty(&g_lo.slider_mon); SetRectEmpty(&g_lo.cb_mon_device);
    SetRectEmpty(&g_lo.scroll_h_track); SetRectEmpty(&g_lo.scroll_v_track);
    SetRectEmpty(&g_lo.diag_panel); SetRectEmpty(&g_lo.diag_close);
    SetRectEmpty(&g_lo.diag_pause); SetRectEmpty(&g_lo.diag_copy); SetRectEmpty(&g_lo.diag_clear);
    SetRectEmpty(&g_lo.log_body); SetRectEmpty(&g_lo.log_track);
    SetRectEmpty(&g_lo.btn_copy_diag);
}

static void layout_once(void)
{
    int title_h = ui_title_h(), relay_h = ui_relay_h(), footer_h = ui_footer_h();
    int pad_x = sd(UI_PAD_X), gap = sd(16), cpad = sd(UI_COL_PAD);
    int console_top = title_h + relay_h;
    int console_bottom = g_ui.h - footer_h;
    int content_w, avail, left_w, mid_w, right_w;
    int sx;
    int doc_bottom = console_top;
    UiStateInput st;
    UiWifiValidation wifi;
    UiDirectValidation dv;
    UiChannelView cv;
    UiOutputView ov;
    UiPrimaryView pv;
    UiMonitorView mv;
    UiBluetoothView bt;
    UiUsbView usb;
    UiErrorView errv;
    UiSummaryRow srows[8];

    empty_rects();
    if (console_bottom < console_top) console_bottom = console_top;

    content_w = g_ui.w > sd(UI_MIN_CONTENT_W) ? g_ui.w : sd(UI_MIN_CONTENT_W);
    g_ui.content_w = content_w;
    g_lo.max_scroll_x = content_w - g_ui.w;
    if (g_lo.max_scroll_x < 0) g_lo.max_scroll_x = 0;
    if (g_ui.scroll_x > g_lo.max_scroll_x) g_ui.scroll_x = g_lo.max_scroll_x;
    if (g_ui.scroll_x < 0) g_ui.scroll_x = 0;
    sx = g_ui.scroll_x;

    avail = content_w - 2 * pad_x - 2 * gap;
    if (avail < sd(300)) avail = sd(300);
    left_w = avail * 104 / 313;
    mid_w = avail * 112 / 313;
    right_w = avail - left_w - mid_w;

    /* ---------------- 标题条（固定） ---------------- */
    g_lo.title = (RECT){ 0, 0, g_ui.w, title_h };
    {
        int bw = sd(44);
        g_lo.btn_close = (RECT){ g_ui.w - bw, 0, g_ui.w, title_h };
        g_lo.btn_max = (RECT){ g_ui.w - 2 * bw, 0, g_ui.w - bw, title_h };
        g_lo.btn_min = (RECT){ g_ui.w - 3 * bw, 0, g_ui.w - 2 * bw, title_h };
        {
            int tw1 = ui_measure_text(L"外观 · 日间", ui_font(14, FW_NORMAL, 0));
            int tw2 = ui_measure_text(L"外观 · 夜间", ui_font(14, FW_NORMAL, 0));
            int tw = (tw1 > tw2 ? tw1 : tw2) + sd(28);
            g_lo.btn_theme = (RECT){ g_lo.btn_min.left - sd(12) - tw, (title_h - sd(28)) / 2,
                                     g_lo.btn_min.left - sd(12), (title_h + sd(28)) / 2 };
            {
                int sw = ui_measure_text(L"设置", ui_font(14, FW_NORMAL, 0)) + sd(28);
                g_lo.btn_settings = (RECT){ g_lo.btn_theme.left - sd(8) - sw,
                                            (title_h - sd(28)) / 2,
                                            g_lo.btn_theme.left - sd(8),
                                            (title_h + sd(28)) / 2 };
            }
        }
    }
    g_lo.relay = (RECT){ 0, title_h, g_ui.w, title_h + relay_h };
    g_lo.console_clip = (RECT){ 0, console_top, g_ui.w, console_bottom };
    g_lo.footer = (RECT){ 0, g_ui.h - footer_h, g_ui.w, g_ui.h };
    {
        /* 底部右侧：排查 + 复制诊断（始终可用，即使事件为空也能带走当前现场） */
        int right = g_ui.w - pad_x;
        int cdw = sd(92), dw = sd(56), gap = sd(14);
        g_lo.btn_copy_diag = (RECT){ right - cdw, g_ui.h - footer_h, right, g_ui.h };
        g_lo.btn_diag = (RECT){ right - cdw - gap - dw, g_ui.h - footer_h,
                                right - cdw - gap, g_ui.h };
    }

    ui_state_input(&st);
    ui_current_wifi_validation(&wifi);
    ui_current_direct_validation(&dv);
    ui_current_bt_view(&bt);
    ui_current_usb_view(&usb);
    ui_channel_view(&st, ui_meter_phone_db(), ui_meter_signal_db(), ui_meter_peak_db(), &cv);
    ui_output_view(&st, &ov);
    ui_primary_view_full(&st, &wifi, &dv, &bt, &usb, &pv);
    ui_monitor_view(&st, &g_ui.mon, &mv);

    /* ---------------- 01 接入 ---------------- */
    {
        int ax0 = pad_x - sx, ax1 = pad_x + left_w - sx;
        int in_l = ax0 + cpad, in_r = ax1 - cpad, inner = in_r - in_l;
        int dy = console_top + sd(12);
        g_lo.col_access = R4(ax0, console_top, ax1, console_bottom);

        /* p-head（编号 + 标题 + 栏注 + 下划线） */
        dy += sd(38);

        /* 连接方式分段条：始终可见；连接中不可切换 */
        {
            int cw = inner / 4;
            int i;
            for (i = 0; i < 4; i++)
                g_lo.seg_trans[i] = R4(in_l + i * cw, dy, in_l + (i + 1) * cw, dy + sd(36));
        }
        dy += sd(36) + sd(12);

        if (g_ui.transport == TRANSPORT_MODE_DIRECT) {
            if (!ui_session_locked()) {
                const wchar_t *wps_hint =
                    L"点此选择手机并发起 WPS 配对；需在手机上点“连接”确认。";
                g_lo.btn_wps = R4(in_l, dy, in_r, dy + sd(40));
                dy += sd(40) + sd(6);
                dy += ui_text_wrap_h(wps_hint, inner, 14, FW_NORMAL, 0) + sd(8);
                g_lo.btn_wps_manual = R4(in_l, dy, in_r, dy + sd(30));
                dy += sd(30) + sd(4);
                if (g_ui.direct_manual_open) {
                /* 组名 */
                dy += sd(22);
                g_lo.ed_ssid = R4(in_l, dy, in_r, dy + sd(38));
                dy += sd(38) + sd(4);
                dy += dv.ssid_error[0] ? sd(20) : sd(2);

                /* 口令 + 显示/隐藏 */
                dy += sd(22);
                {
                    int bw = sd(54);
                    g_lo.ed_pass = R4(in_l, dy, in_r - bw - sd(6), dy + sd(38));
                    g_lo.btn_pass = R4(in_r - bw, dy, in_r, dy + sd(38));
                }
                dy += sd(38) + sd(4);
                dy += dv.pass_error[0] ? sd(20) : sd(2);

                /* 本机无线网卡候选：非无线/承载默认路由的行也列出，但不可选。 */
                dy += sd(22);
                {
                    int cnt = ui_direct_adapter_count();
                    int i;
                    if (cnt > 8) cnt = 8;
                    if (cnt < 0) cnt = 0;
                    g_lo.adapter_row_count = cnt;
                    if (cnt == 0) dy += sd(44) + sd(4);
                    for (i = 0; i < cnt; i++) {
                        g_lo.adapter_rows[i] = R4(in_l, dy, in_r, dy + sd(46));
                        dy += sd(46) + sd(4);
                    }
                }
                /* 频段/上网说明（与绘制共用同一组文案） */
                {
                    wchar_t note[320];
                    int sel = ui_direct_selected_index();
                    note[0] = 0;
                    if (sel >= 0) {
                        UiDirectAdapter a;
                        ui_direct_adapter_get(sel, &a);
                        ui_direct_adapter_note(&a, note, 320);
                    }
                    if (note[0]) dy += ui_text_wrap_h(note, inner, 14, FW_NORMAL, 0) + sd(4);
                    dy += ui_text_wrap_h(ui_direct_hint_text(), inner, 14, FW_NORMAL, 0) + sd(6);
                }
                }
            } else {
                /* 连接期间只读摘要（4 行，与 Wi-Fi 摘要同高） */
                dy += sd(150) + sd(6) + sd(22) + sd(4);
            }
        } else if (ui_session_locked()) {
            if (g_ui.transport == TRANSPORT_MODE_WIFI) {
                dy += sd(150) + sd(6) + sd(22) + sd(4);
            } else {
                /* 蓝牙 / USB 连接期间只读摘要：只列当前方式真正用到的字段 */
                int rows_n = ui_current_lock_summary(srows, 8);
                int box_h;
                if (rows_n < 1) rows_n = 1;
                if (rows_n > 8) rows_n = 8;
                box_h = sd(38) + rows_n * sd(28);
                g_lo.lock_box = R4(in_l, dy, in_r, dy + box_h);
                dy += box_h + sd(6) + sd(22) + sd(4);
            }
        } else if (g_ui.transport == TRANSPORT_MODE_WIFI) {
            /* 手机地址（主输入） */
            dy += sd(22);
            g_lo.ed_host = R4(in_l, dy, in_r, dy + sd(38));
            dy += sd(38) + sd(4);
            if (wifi.host_error[0]) dy += sd(20);
            else dy += sd(2);
            dy += sd(22) + sd(2);              /* hint */

            /* 更多连接设置 */
            g_lo.btn_adv = R4(in_l, dy, in_r, dy + sd(28));
            dy += sd(28) + sd(4);
            if (g_ui.advanced_open) {
                int half = (inner - sd(8)) / 2;
                dy += sd(22);
                g_lo.ed_port = R4(in_l, dy, in_l + half, dy + sd(36));
                g_lo.ed_media = R4(in_l + half + sd(8), dy, in_r, dy + sd(36));
                dy += sd(36) + sd(3);
                if (wifi.port_error[0]) dy += sd(20);
                if (wifi.media_error[0]) dy += sd(20);
                if (wifi.port_error[0] || wifi.media_error[0]) dy += sd(3);

                {
                    int seg_w = sd(186);
                    int cw;
                    int sx0;
                    int i;
                    if (seg_w > inner - sd(48)) seg_w = inner - sd(48);
                    cw = seg_w / 3;
                    sx0 = in_r - seg_w;
                    for (i = 0; i < 3; i++)
                        g_lo.seg_rate[i] = R4(sx0 + i * cw, dy, sx0 + (i + 1) * cw, dy + sd(30));
                    dy += sd(30) + sd(6);
                    for (i = 0; i < 3; i++)
                        g_lo.seg_buf[i] = R4(sx0 + i * cw, dy, sx0 + (i + 1) * cw, dy + sd(30));
                    dy += sd(30) + sd(6);
                }
                dy += sd(20) + sd(4);          /* 启动条件说明 */
            }
        } else if (g_ui.transport == TRANSPORT_MODE_BLUETOOTH) {
            if (g_ui.bt_count <= 0) {
                const wchar_t *body =
                    L"可能原因：手机还没在这台电脑的 Windows 蓝牙设置里配对。先到 设置 › 蓝牙和其他设备 配对手机，再回来点「重新检查」。MicLink 不会替你配对。";
                int body_h = ui_text_wrap_h(body, inner - sd(24), 14, FW_NORMAL, 0);
                int h = sd(10) + sd(22) + body_h + sd(8) + sd(30) + sd(10);
                int bx = in_l + sd(12);
                int by = dy + sd(10) + sd(22) + body_h + sd(8);
                int bw;
                g_lo.bt_notice = R4(in_l, dy, in_r, dy + h);
                bw = ui_measure_text(L"打开蓝牙设置", ui_font(14, FW_SEMIBOLD, 0)) + sd(24);
                g_lo.btn_bt_settings = R4(bx, by, bx + bw, by + sd(30));
                bx += bw + sd(8);
                bw = ui_measure_text(L"重新检查", ui_font(14, FW_SEMIBOLD, 0)) + sd(24);
                g_lo.btn_bt_recheck = R4(bx, by, bx + bw, by + sd(30));
                dy += h + sd(8);
            } else {
                int n = g_ui.bt_count, i;
                if (n > UI_BT_MAX_PAIRED) n = UI_BT_MAX_PAIRED;
                dy += sd(22);                     /* 标签行 */
                for (i = 0; i < n; i++)
                    g_lo.bt_dev[i] = R4(in_l, dy + i * sd(30), in_r,
                                        dy + i * sd(30) + sd(28));
                g_lo.bt_dev_count = n;
                dy += n * sd(30) + sd(4);
                {
                    const wchar_t *lh = g_ui.bt_manual
                        ? L"列表里没有手机时，先在系统设置里配对并打开蓝牙。现在会使用下面的手动地址。"
                        : L"列表里没有手机时，先在系统设置里配对并打开蓝牙。";
                    int hh = ui_text_wrap_h(lh, inner, 14, FW_NORMAL, 0);
                    int bw;
                    g_lo.bt_list_hint = R4(in_l, dy, in_r, dy + hh);
                    dy += hh + sd(6);
                    bw = ui_measure_text(L"重新检查", ui_font(14, FW_SEMIBOLD, 0)) + sd(12);
                    g_lo.btn_bt_recheck = R4(in_l, dy, in_l + bw, dy + sd(24));
                    dy += sd(24) + sd(6);
                }
            }

            /* 更多连接设置：手动 12 位地址只在这里，默认仍从已配对设备里选 */
            g_lo.btn_adv = R4(in_l, dy, in_r, dy + sd(28));
            dy += sd(28) + sd(4);
            if (g_ui.advanced_open) {
                g_lo.btn_bt_manual = R4(in_l, dy, in_r, dy + sd(28));
                dy += sd(28) + sd(6);
                if (g_ui.bt_manual) {
                    dy += sd(22);
                    g_lo.ed_bt = R4(in_l, dy, in_r, dy + sd(38));
                    dy += sd(38) + sd(4);
                    if (bt.manual_error[0]) {
                        int eh = ui_text_wrap_h(bt.manual_error, inner, 14, FW_NORMAL, 0);
                        dy += eh + sd(4);
                    } else dy += sd(2);
                }
                {
                    const wchar_t *ah =
                        L"平时从已配对设备里选就好。只有列表里找不到时，才需要手动地址。";
                    int ahh = ui_text_wrap_h(ah, inner, 14, FW_NORMAL, 0);
                    g_lo.bt_adv_hint = R4(in_l, dy, in_r, dy + ahh);
                    dy += ahh + sd(6);
                }
            }
        } else if (g_ui.transport == TRANSPORT_MODE_USB) {
            if (usb.state == UI_USB_MULTI) {
                int n = g_ui.usb_probe.count, i;
                if (n < 0) n = 0;
                if (n > UI_USB_MAX_DEVICES) n = UI_USB_MAX_DEVICES;
                dy += sd(22);                     /* 标签行 */
                for (i = 0; i < n; i++)
                    g_lo.usb_dev[i] = R4(in_l, dy + i * sd(30), in_r,
                                         dy + i * sd(30) + sd(28));
                g_lo.usb_dev_count = n;
                dy += n * sd(30) + sd(4);
                {
                    int hh = ui_text_wrap_h(usb.detail, inner, 14, FW_NORMAL, 0);
                    int bw;
                    g_lo.usb_hint = R4(in_l, dy, in_r, dy + hh);
                    dy += hh + sd(8);
                    bw = ui_measure_text(L"重新检查", ui_font(14, FW_SEMIBOLD, 0)) + sd(24);
                    g_lo.btn_usb_recheck = R4(in_l, dy, in_l + bw, dy + sd(30));
                    dy += sd(30) + sd(8);
                }
            } else {
                int has_actions = usb.state != UI_USB_CHECKING;
                int body_h = ui_text_wrap_h(usb.detail, inner - sd(24), 14, FW_NORMAL, 0);
                int h = sd(10) + sd(22) + body_h + (has_actions ? sd(8) + sd(30) : 0) + sd(10);
                int bx = in_l + sd(12);
                int by = dy + sd(10) + sd(22) + body_h + sd(8);
                g_lo.usb_notice = R4(in_l, dy, in_r, dy + h);
                if (usb.state == UI_USB_NO_ADB) {
                    int bw = ui_measure_text(L"重新检查", ui_font(14, FW_SEMIBOLD, 0)) + sd(24);
                    g_lo.btn_usb_recheck = R4(bx, by, bx + bw, by + sd(30));
                    bx += bw + sd(8);
                    bw = ui_measure_text(L"怎么准备 ADB", ui_font(14, FW_SEMIBOLD, 0)) + sd(24);
                    g_lo.btn_usb_help = R4(bx, by, bx + bw, by + sd(30));
                } else if (has_actions) {
                    int bw = ui_measure_text(L"重新检查", ui_font(14, FW_SEMIBOLD, 0)) + sd(24);
                    g_lo.btn_usb_recheck = R4(bx, by, bx + bw, by + sd(30));
                }
                dy += h + sd(8);
                if (usb.state == UI_USB_NO_ADB && g_ui.usb_help_open) {
                    static const wchar_t *help =
                        L"1. 下载 Google Platform-Tools 的 Windows 版，解压到一个完整目录，不要挪走里面的 DLL。\n"
                        L"2. 把目录加入 PATH；或者把 adb.exe 和配套 DLL 放到 MicLink 同目录。\n"
                        L"3. 回到这里点「重新检查」。";
                    int th = ui_text_wrap_h(help, inner - sd(20), 14, FW_NORMAL, 0);
                    int hh = sd(10) + sd(20) + th + sd(10);
                    g_lo.usb_help_body = R4(in_l, dy, in_r, dy + hh);
                    dy += hh + sd(8);
                }
            }
        } else {
            dy += sd(92);
        }

        if (!g_ui.running && st.has_error) {
            if (g_ui.transport == TRANSPORT_MODE_DIRECT) {
                g_lo.btn_error_diag = R4(in_l + sd(12), dy + sd(150) - sd(30),
                                         in_l + sd(92), dy + sd(150) - sd(8));
                dy += sd(150) + sd(8);
            } else {
                int ew = inner - sd(24);
                int fh, ch, nh, eh;
                ui_current_error_view(&errv);
                fh = ui_text_wrap_h(errv.fact, ew, 14, FW_NORMAL, 0);
                ch = ui_text_wrap_h(errv.cause, ew, 14, FW_NORMAL, 0);
                nh = ui_text_wrap_h(errv.next, ew, 14, FW_NORMAL, 0);
                eh = sd(8) + sd(22) + fh + sd(2) + ch + sd(2) + nh + sd(6) + sd(24) + sd(4);
                g_lo.err_box = R4(in_l, dy, in_r, dy + eh);
                g_lo.btn_error_diag = R4(in_l + sd(12), dy + eh - sd(28),
                                         in_l + sd(92), dy + eh - sd(4));
                dy += eh + sd(8);
            }
        }

        /* 唯一主操作 */
        if (!(g_ui.transport == TRANSPORT_MODE_DIRECT && !g_ui.direct_manual_open && !ui_session_locked())) {
            g_lo.btn_conn = R4(in_l, dy, in_r, dy + sd(42));
            dy += sd(42) + sd(6);
            {
                const wchar_t *line = pv.guard[0] ? pv.guard : pv.helper;
                if (line[0]) dy += ui_text_wrap_h(line, inner, 14, FW_NORMAL, 0);
                dy += sd(6);
            }
        } else {
            SetRectEmpty(&g_lo.btn_conn);
        }
        dy += sd(10);
        if (dy > doc_bottom) doc_bottom = dy;
    }

    /* ---------------- 02 通道 ---------------- */
    {
        int cx0 = pad_x + left_w + gap - sx, cx1 = cx0 + mid_w;
        int in_l = cx0 + cpad, in_r = cx1 - cpad, inner = in_r - in_l;
        int dy = console_top + sd(12);
        g_lo.col_channel = R4(cx0, console_top, cx1, console_bottom);

        dy += sd(38);                          /* p-head */
        dy += sd(34);                          /* 来自手机行 + 虚线 */
        dy += sd(50);                          /* 44px 主读数 */
        dy += sd(14) + sd(2) + sd(18);         /* 刻度尺 + 轴 */
        dy += sd(22);                          /* 信号电平 · 本地静音前 / 峰值 */
        dy += ui_text_wrap_h(cv.note, inner, 14, FW_NORMAL, 0) + sd(8);

        dy += sd(22);                          /* 本地增益读数行 */
        g_lo.slider = R4(in_l, dy, in_r, dy + sd(18));
        dy += sd(18) + sd(6);
        g_lo.sw_gainext = R4(in_l, dy,
                             in_l + sd(18) + sd(6) + ui_measure_text(L"扩展增益", ui_font(14, FW_NORMAL, 0)) + sd(6),
                             dy + sd(24));
        dy += sd(24) + sd(6);
        g_lo.sw_mute = R4(in_l, dy, in_r, dy + sd(36));
        dy += sd(36) + sd(10);
        dy += sd(22) + sd(12);                 /* 手机推流只读 */
        if (dy > doc_bottom) doc_bottom = dy;
    }

    /* ---------------- 03 输出与监听 ---------------- */
    {
        int ox0 = pad_x + left_w + gap + mid_w + gap - sx, ox1 = ox0 + right_w;
        int in_l = ox0 + cpad, in_r = ox1 - cpad, inner = in_r - in_l;
        int dy = console_top + sd(12);
        const wchar_t *alt = ui_driver_alt_label(g_ui.drv.state);
        int link_x = in_l;
        int helpw;
        g_lo.col_output = R4(ox0, console_top, ox1, console_bottom);

        dy += sd(38);                          /* p-head */
        dy += sd(24);                          /* 虚拟麦克风 + 驱动徽标 */
        dy += ui_text_wrap_h(ui_driver_description(g_ui.drv.state), inner, 14, FW_NORMAL, 0) + sd(6);
        g_lo.out_driver_act = R4(in_l, dy, in_r, dy + sd(36));
        dy += sd(36) + sd(6);
        if (alt[0]) {
            int aw = ui_measure_text(alt, ui_font(14, FW_NORMAL, 0)) + sd(12);
            g_lo.out_driver_alt = R4(link_x, dy, link_x + aw, dy + sd(24));
            link_x += aw + sd(8);
        }
        helpw = ui_measure_text(L"命令行说明书", ui_font(14, FW_NORMAL, 0)) + sd(12);
        g_lo.btn_help = R4(link_x, dy, link_x + helpw, dy + sd(24));
        if (ui_driver_can_uninstall(g_ui.drv.state)) {
            int uw = ui_measure_text(L"卸载驱动", ui_font(14, FW_NORMAL, 0)) + sd(12);
            g_lo.btn_uninstall = R4(link_x + helpw + sd(10), dy,
                                    link_x + helpw + sd(10) + uw, dy + sd(24));
        }
        dy += sd(24) + sd(10) + sd(10);     /* 链接行 + 分隔线留白 */

        dy += sd(24);                          /* 输出状态 + 徽标 */
        dy += ui_text_wrap_h(ov.note, inner, 14, FW_NORMAL, 0) + sd(10) + sd(10);

        /* 本机监听：开关、快速音量、输出设备、说明、处理摘要、实验室入口 */
        g_lo.sw_monitor = R4(in_r - sd(44), dy + sd(2), in_r, dy + sd(26));
        dy += sd(28) + sd(2);
        dy += sd(22);                          /* 监听音量 + 百分比 */
        g_lo.slider_mon = R4(in_l, dy, in_r, dy + sd(18));
        dy += sd(18) + sd(6);
        g_lo.cb_mon_device = R4(in_l + sd(68), dy, in_r, dy + sd(24));
        dy += sd(24) + sd(4);
        dy += ui_text_wrap_h(mv.note, inner, 14, FW_NORMAL, 0) + sd(2);
        if (mv.mute_note[0])
            dy += ui_text_wrap_h(mv.mute_note, inner, 14, FW_NORMAL, 0) + sd(2);
        {
            wchar_t fxline[320];
            swprintf(fxline, 320, L"处理：%ls", mv.effect);
            dy += ui_text_wrap_h(fxline, inner, 12, FW_NORMAL, 0) + sd(6);
        }
        g_lo.btn_monitor = R4(in_l, dy, in_r, dy + sd(34));
        dy += sd(34) + sd(12);
        if (dy > doc_bottom) doc_bottom = dy;
    }

    /* ---------------- 滚动范围 / 滚动条 ---------------- */
    g_lo.content_h = doc_bottom - console_top;
    if (g_lo.content_h < 0) g_lo.content_h = 0;
    g_ui.content_h = g_lo.content_h;
    g_lo.max_scroll_y = g_lo.content_h - (console_bottom - console_top);
    if (g_lo.max_scroll_y < 0) g_lo.max_scroll_y = 0;
    if (g_ui.scroll_y > g_lo.max_scroll_y) g_ui.scroll_y = g_lo.max_scroll_y;
    if (g_ui.scroll_y < 0) g_ui.scroll_y = 0;

    if (g_lo.max_scroll_x > 0) {
        g_lo.scroll_h_track = (RECT){ pad_x, console_bottom - sd(8), g_ui.w - pad_x, console_bottom - sd(4) };
    }
    if (g_lo.max_scroll_y > 0) {
        g_lo.scroll_v_track = (RECT){ g_ui.w - sd(8), console_top + sd(6), g_ui.w - sd(4), console_bottom - sd(6) };
    }

    /* ---------------- 排查抽屉几何 ---------------- */
    if (g_ui.diag_open) {
        int dw = sd(640);
        int dx1, dx0, dt, db, by;
        if (dw > g_ui.w - sd(24)) dw = g_ui.w - sd(24);
        if (dw < sd(360)) dw = g_ui.w - sd(16);
        dx1 = g_ui.w - sd(16);
        dx0 = dx1 - dw;
        if (dx0 < sd(8)) dx0 = sd(8);
        dt = console_top + sd(10);
        db = console_bottom - sd(10);
        g_lo.diag_panel = (RECT){ dx0, dt, dx1, db };
        g_lo.diag_close = (RECT){ dx1 - sd(64), dt + sd(8), dx1 - sd(10), dt + sd(32) };
        by = dt + sd(46);
        g_lo.diag_clear = (RECT){ dx0 + sd(14), by, dx0 + sd(14) + sd(76), by + sd(28) };
        g_lo.diag_pause = (RECT){ dx0 + sd(14) + sd(82), by, dx0 + sd(14) + sd(82) + sd(88), by + sd(28) };
        g_lo.diag_copy  = (RECT){ dx0 + sd(14) + sd(176), by, dx0 + sd(14) + sd(176) + sd(104), by + sd(28) };
        g_lo.log_body   = (RECT){ dx0 + sd(14), by + sd(38), dx1 - sd(20), db - sd(34) };
        g_lo.log_track  = (RECT){ dx1 - sd(14), by + sd(42), dx1 - sd(8), db - sd(40) };
    }

    /* ---------------- 设置抽屉几何（可滚动） ---------------- */
    if (g_ui.settings_open) {
        UiSettingsView sv;
        int dw = sd(620), dx0, dx1, dt = title_h, db = g_ui.h - footer_h;
        int sp = sd(22), scroll = g_ui.settings_scroll;
        int l, r, inner, cy, body_top, i;

        ui_settings_view(&g_ui.prefs, ui_session_locked(), &sv);
        if (dw > g_ui.w - sd(24)) dw = g_ui.w - sd(24);
        if (dw < sd(360)) dw = g_ui.w - sd(16);
        dx1 = g_ui.w - sd(16);
        dx0 = dx1 - dw;
        if (dx0 < sd(8)) dx0 = sd(8);
        g_lo.set_panel = (RECT){ dx0, dt, dx1, db };
        g_lo.set_close = (RECT){ dx1 - sd(72), dt + sd(10), dx1 - sd(16), dt + sd(38) };
        l = dx0 + sp;
        r = dx1 - sp;
        inner = r - l;
        body_top = dt + sd(54);
        g_lo.set_body = (RECT){ dx0 + sd(8), body_top, dx1 - sd(8), db - sd(8) };
        cy = body_top - scroll;

        g_lo.set_h_remember = (RECT){ l, cy, r, cy + sd(24) };
        cy += sd(28);
        for (i = 0; i < 4; i++) {
            g_lo.set_rows[i] = (RECT){ l, cy, r, cy + sd(28) };
            cy += sd(28);
        }
        cy += sd(4);
        {
            int h = ui_text_wrap_h(sv.memory_note, inner, 14, FW_NORMAL, 0);
            g_lo.set_memory_note = (RECT){ l, cy, r, cy + h };
            cy += h + sd(2);
            h = ui_text_wrap_h(sv.pass_note, inner, 14, FW_NORMAL, 0);
            g_lo.set_pass_note = (RECT){ l, cy, r, cy + h };
            cy += h + sd(10);
        }
        {
            int bw = ui_measure_text(sv.clear_label, ui_font(14, FW_SEMIBOLD, 0)) + sd(30);
            if (bw > inner) bw = inner;
            g_lo.set_clear = (RECT){ l, cy, l + bw, cy + sd(34) };
            cy += sd(34) + sd(4);
            if (sv.clear_guard[0]) {
                int gh = ui_text_wrap_h(sv.clear_guard, inner, 14, FW_NORMAL, 0);
                g_lo.set_clear_guard = (RECT){ l, cy, r, cy + gh };
                cy += gh + sd(4);
            }
            cy += sd(14);
        }
        g_lo.set_h_choices = (RECT){ l, cy, r, cy + sd(24) };
        cy += sd(30);
        {
            int tx0 = l + sd(56), tw = r - tx0;
            int dh = ui_text_wrap_h(sv.choice1_desc, tw, 14, FW_NORMAL, 0);
            int rh = sd(22) + sd(2) + dh + sd(12);
            g_lo.set_choice1 = (RECT){ l, cy, r, cy + rh };
            g_lo.set_sw1 = (RECT){ l, cy + sd(3), l + sd(44), cy + sd(3) + sd(26) };
            g_lo.set_txt1 = (RECT){ tx0, cy, r, cy + rh };
            cy += rh + sd(4);
        }
        {
            int tx0 = l + sd(56), tw = r - tx0;
            int dh = ui_text_wrap_h(sv.choice2_desc, tw, 14, FW_NORMAL, 0);
            int rh = sd(22) + sd(2) + dh + sd(12);
            g_lo.set_choice2 = (RECT){ l, cy, r, cy + rh };
            g_lo.set_sw2 = (RECT){ l, cy + sd(3), l + sd(44), cy + sd(3) + sd(26) };
            g_lo.set_txt2 = (RECT){ tx0, cy, r, cy + rh };
            cy += rh + sd(6);
        }
        cy += sd(10);
        g_lo.set_h_startup = (RECT){ l, cy, r, cy + sd(24) };
        cy += sd(30);
        {
            int h = ui_text_wrap_h(sv.startup_note, inner, 14, FW_NORMAL, 0);
            g_lo.set_startup_note = (RECT){ l, cy, r, cy + h };
            cy += h + sd(8);
        }
        g_lo.set_content_h = (cy + scroll) - body_top;
        {
            int body_h = g_lo.set_body.bottom - g_lo.set_body.top;
            int max_scroll = g_lo.set_content_h - body_h + sd(6);
            if (max_scroll < 0) max_scroll = 0;
            g_lo.set_max_scroll = max_scroll;
            if (g_ui.settings_scroll > max_scroll) g_ui.settings_scroll = max_scroll;
            if (g_ui.settings_scroll < 0) g_ui.settings_scroll = 0;
            g_lo.set_scroll_pos = g_ui.settings_scroll;
            if (max_scroll > 0) {
                g_lo.set_scroll_track = (RECT){ dx1 - sd(10), body_top + sd(2),
                                                dx1 - sd(5), db - sd(14) };
            }
        }
    }
}

int ui_hit_test(int x, int y)
{
    POINT p = { x, y };
    int i;

    if (g_ui.settings_open) {
        if (PtInRect(&g_lo.set_close, p)) return ID_SETTINGS_CLOSE;
        if (!PtInRect(&g_lo.set_panel, p)) return ID_SETTINGS_CLOSE;
        if (PtInRect(&g_lo.set_body, p)) {
            if (!IsRectEmpty(&g_lo.set_scroll_track)) {
                RECT s = g_lo.set_scroll_track;
                InflateRect(&s, sd(7), 0);
                if (PtInRect(&s, p)) return ID_SETTINGS_SCROLL;
            }
            if (!ui_session_locked() && PtInRect(&g_lo.set_clear, p))
                return ID_SET_CLEAR;
            if (PtInRect(&g_lo.set_choice1, p) || PtInRect(&g_lo.set_sw1, p))
                return ID_SET_AUTORECONNECT;
            if (PtInRect(&g_lo.set_choice2, p) || PtInRect(&g_lo.set_sw2, p))
                return ID_SET_AUTOCONNECT;
            return ID_NONE;
        }
        return ID_NONE;
    }

    if (g_ui.diag_open) {
        if (PtInRect(&g_lo.diag_close, p)) return ID_DIAG_CLOSE;
        if (PtInRect(&g_lo.diag_clear, p)) return ID_CLEARLOG;
        if (PtInRect(&g_lo.diag_pause, p)) return ID_PAUSELOG;
        if (PtInRect(&g_lo.diag_copy, p)) return ui_log_count() > 0 ? ID_COPYLOG : ID_NONE;
        if (PtInRect(&g_lo.log_track, p)) return ID_LOG_SCROLL;
        if (PtInRect(&g_lo.diag_panel, p)) return ID_NONE;
        if (PtInRect(&g_lo.btn_copy_diag, p)) return ID_COPYDIAG;
        if (PtInRect(&g_lo.footer, p)) return ID_DIAG;
        return ID_DIAG_CLOSE;
    }

    if (PtInRect(&g_lo.btn_close, p)) return ID_CLOSE;
    if (PtInRect(&g_lo.btn_max, p)) return ID_MAX;
    if (PtInRect(&g_lo.btn_min, p)) return ID_MIN;
    if (PtInRect(&g_lo.btn_theme, p)) return ID_THEME;
    if (PtInRect(&g_lo.btn_settings, p)) return ID_SETTINGS;
    if (PtInRect(&g_lo.btn_copy_diag, p)) return ID_COPYDIAG;
    if (PtInRect(&g_lo.btn_diag, p)) return ID_DIAG;

    if (PtInRect(&g_lo.btn_conn, p)) return ID_CONN;
    if (PtInRect(&g_lo.btn_adv, p)) return ID_ADV;
    if (!IsRectEmpty(&g_lo.btn_error_diag) && PtInRect(&g_lo.btn_error_diag, p))
        return ID_ERROR_DIAG;
    if (ui_driver_action_enabled(g_ui.drv.state) && PtInRect(&g_lo.out_driver_act, p))
        return ID_DRVACT;
    if (!IsRectEmpty(&g_lo.out_driver_alt) && PtInRect(&g_lo.out_driver_alt, p))
        return ID_DRVRECHECK;
    if (PtInRect(&g_lo.btn_monitor, p)) return ID_MONITOR;
    if (!IsRectEmpty(&g_lo.sw_monitor) && PtInRect(&g_lo.sw_monitor, p)) return ID_MON_SW;
    if (PtInRect(&g_lo.btn_help, p)) return ID_HELP;
    if (ui_driver_can_uninstall(g_ui.drv.state) && PtInRect(&g_lo.btn_uninstall, p))
        return ID_UNINSTALL;
    if (PtInRect(&g_lo.sw_gainext, p)) return ID_GAINEXT;
    if (g_ui.running && g_ui.st.state == ST_STREAMING && PtInRect(&g_lo.sw_mute, p)) return ID_MUTE;

    if (!ui_session_locked()) {
        if (g_ui.transport == TRANSPORT_MODE_DIRECT) {
            if (!IsRectEmpty(&g_lo.btn_wps) && PtInRect(&g_lo.btn_wps, p))
                return ID_WPS;
            if (!IsRectEmpty(&g_lo.btn_wps_manual) && PtInRect(&g_lo.btn_wps_manual, p))
                return ID_WPS_MANUAL;
            if (!IsRectEmpty(&g_lo.btn_pass) && PtInRect(&g_lo.btn_pass, p))
                return ID_PASS_TOGGLE;
            for (i = 0; i < g_lo.adapter_row_count && i < 8; i++) {
                UiDirectAdapter a;
                ui_direct_adapter_get(i, &a);
                if (ui_direct_adapter_selectable(&a) &&
                    !IsRectEmpty(&g_lo.adapter_rows[i]) &&
                    PtInRect(&g_lo.adapter_rows[i], p))
                    return ID_ADAPTER0 + i;
            }
        }
        for (i = 0; i < 4; i++)
            if (!IsRectEmpty(&g_lo.seg_trans[i]) && PtInRect(&g_lo.seg_trans[i], p))
                return ID_TRANS0 + i;
        if (!IsRectEmpty(&g_lo.btn_adv) && PtInRect(&g_lo.btn_adv, p)) return ID_ADV;
        for (i = 0; i < 3; i++)
            if (!IsRectEmpty(&g_lo.seg_rate[i]) && PtInRect(&g_lo.seg_rate[i], p))
                return ID_RATE0 + i;
        for (i = 0; i < 3; i++)
            if (!IsRectEmpty(&g_lo.seg_buf[i]) && PtInRect(&g_lo.seg_buf[i], p))
                return ID_BUF0 + i;
        if (!IsRectEmpty(&g_lo.btn_bt_manual) && PtInRect(&g_lo.btn_bt_manual, p))
            return ID_BT_MANUAL;
        if (!IsRectEmpty(&g_lo.btn_bt_recheck) && PtInRect(&g_lo.btn_bt_recheck, p))
            return ID_BT_RECHECK;
        if (!IsRectEmpty(&g_lo.btn_bt_settings) && PtInRect(&g_lo.btn_bt_settings, p))
            return ID_BT_OPEN_SETTINGS;
        if (!IsRectEmpty(&g_lo.btn_usb_recheck) && PtInRect(&g_lo.btn_usb_recheck, p))
            return ID_USB_RECHECK;
        if (!IsRectEmpty(&g_lo.btn_usb_help) && PtInRect(&g_lo.btn_usb_help, p))
            return ID_USB_HELP;
        for (i = 0; i < g_lo.bt_dev_count && i < UI_BT_MAX_PAIRED; i++)
            if (!IsRectEmpty(&g_lo.bt_dev[i]) && PtInRect(&g_lo.bt_dev[i], p))
                return ID_BT_DEV0 + i;
        for (i = 0; i < g_lo.usb_dev_count && i < UI_USB_MAX_DEVICES; i++)
            if (!IsRectEmpty(&g_lo.usb_dev[i]) && PtInRect(&g_lo.usb_dev[i], p))
                return ID_USB_DEV0 + i;
    }

    if (!IsRectEmpty(&g_lo.slider)) {
        RECT s = g_lo.slider;
        InflateRect(&s, 0, sd(5));
        if (PtInRect(&s, p)) return ID_SLIDER;
    }
    if (!IsRectEmpty(&g_lo.slider_mon)) {
        RECT s = g_lo.slider_mon;
        InflateRect(&s, 0, sd(5));
        if (PtInRect(&s, p)) return ID_MON_VOL;
    }
    if (!IsRectEmpty(&g_lo.scroll_h_track)) {
        RECT s = g_lo.scroll_h_track;
        InflateRect(&s, 0, sd(7));
        if (PtInRect(&s, p)) return ID_SCROLL_H;
    }
    if (!IsRectEmpty(&g_lo.scroll_v_track)) {
        RECT s = g_lo.scroll_v_track;
        InflateRect(&s, sd(7), 0);
        if (PtInRect(&s, p)) return ID_SCROLL_V;
    }
    return ID_NONE;
}

/* 两遍：第一遍排出 content_h 并把纵向滚动夹紧，第二遍用夹紧后的 scroll 重算矩形。 */
void ui_layout_compute(void)
{
    layout_once();
    layout_once();
}
