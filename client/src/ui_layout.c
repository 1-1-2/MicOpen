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
        }
    }
    g_lo.relay = (RECT){ 0, title_h, g_ui.w, title_h + relay_h };
    g_lo.console_clip = (RECT){ 0, console_top, g_ui.w, console_bottom };
    g_lo.footer = (RECT){ 0, g_ui.h - footer_h, g_ui.w, g_ui.h };
    g_lo.btn_diag = (RECT){ g_ui.w - pad_x - sd(56), g_ui.h - footer_h, g_ui.w - pad_x, g_ui.h };

    ui_state_input(&st);
    ui_current_wifi_validation(&wifi);
    ui_current_direct_validation(&dv);
    ui_channel_view(&st, ui_meter_phone_db(), ui_meter_signal_db(), ui_meter_peak_db(), &cv);
    ui_output_view(&st, &ov);
    ui_primary_view(&st, &wifi, &dv, &pv);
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
            if (!g_ui.running) {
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
            } else {
                /* 连接期间只读摘要（4 行，与 Wi-Fi 摘要同高） */
                dy += sd(150) + sd(6) + sd(22) + sd(4);
            }
        } else if (g_ui.transport != TRANSPORT_MODE_WIFI) {
            /* 其他方式由后续票接入：只留诚实占位，不画假字段。 */
            dy += sd(92);
        } else if (!g_ui.running) {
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
        } else {
            /* 连接期间只读摘要 */
            dy += sd(150) + sd(6) + sd(22) + sd(4);
        }

        if (!g_ui.running && st.has_error) {
            int card_h = g_ui.transport == TRANSPORT_MODE_DIRECT ? sd(150) : sd(118);
            g_lo.btn_error_diag = R4(in_l + sd(12), dy + card_h - sd(30),
                                     in_l + sd(92), dy + card_h - sd(8));
            dy += card_h + sd(8);
        }

        /* 唯一主操作 */
        g_lo.btn_conn = R4(in_l, dy, in_r, dy + sd(42));
        dy += sd(42) + sd(6);
        {
            const wchar_t *line = pv.guard[0] ? pv.guard : pv.helper;
            if (line[0]) dy += ui_text_wrap_h(line, inner, 14, FW_NORMAL, 0);
            dy += sd(6);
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
        g_lo.diag_copy  = (RECT){ dx0 + sd(14) + sd(176), by, dx0 + sd(14) + sd(176) + sd(84), by + sd(28) };
        g_lo.log_body   = (RECT){ dx0 + sd(14), by + sd(38), dx1 - sd(20), db - sd(10) };
        g_lo.log_track  = (RECT){ dx1 - sd(14), by + sd(42), dx1 - sd(8), db - sd(16) };
    }
}

int ui_hit_test(int x, int y)
{
    POINT p = { x, y };
    int i;

    if (g_ui.diag_open) {
        if (PtInRect(&g_lo.diag_close, p)) return ID_DIAG_CLOSE;
        if (PtInRect(&g_lo.diag_clear, p)) return ID_CLEARLOG;
        if (PtInRect(&g_lo.diag_pause, p)) return ID_PAUSELOG;
        if (PtInRect(&g_lo.diag_copy, p)) return ui_log_count() > 0 ? ID_COPYLOG : ID_NONE;
        if (PtInRect(&g_lo.log_track, p)) return ID_LOG_SCROLL;
        if (PtInRect(&g_lo.diag_panel, p)) return ID_NONE;
        if (PtInRect(&g_lo.footer, p)) return ID_DIAG;
        return ID_DIAG_CLOSE;
    }

    if (PtInRect(&g_lo.btn_close, p)) return ID_CLOSE;
    if (PtInRect(&g_lo.btn_max, p)) return ID_MAX;
    if (PtInRect(&g_lo.btn_min, p)) return ID_MIN;
    if (PtInRect(&g_lo.btn_theme, p)) return ID_THEME;
    if (PtInRect(&g_lo.btn_diag, p)) return ID_DIAG;

    if (PtInRect(&g_lo.btn_conn, p)) return ID_CONN;
    if (PtInRect(&g_lo.btn_adv, p)) return ID_ADV;
    if (PtInRect(&g_lo.btn_error_diag, p)) return ID_DIAG;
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

    if (!g_ui.running) {
        if (g_ui.transport == TRANSPORT_MODE_DIRECT) {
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
