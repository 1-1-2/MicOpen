/* MIT. 监听实验室（04）：只作用于本机监听副本的输出设备、音量、处理模块、
 * 播放到返回延迟和算法学习重置。监听本身与虚拟麦克风输出是两条独立状态。 */
#define WIN32_LEAN_AND_MEAN
#include "app.h"
#include "monitor.h"
#include "ui_draw.h"
#include "ui_layout.h"
#include "ui_model.h"
#include <commctrl.h>
#include <stdio.h>
#include <wchar.h>

static HWND panel, device, mode_off, mode_ring, mode_aec, volume, vol_label, delay;
static HWND resetbtn, refreshbtn, enabled, status;
static MonitorDevice devices[128];
static int device_count;
static HBRUSH panel_brush;
static DWORD reset_notice_until;

enum {
    C_ENABLE = 701,
    C_DEVICE = 702,
    C_MODE_OFF = 703,
    C_MODE_RING = 704,
    C_MODE_AEC = 705,
    C_DELAY = 706,
    C_RESET = 707,
    C_REFRESH = 708,
    C_VOLUME = 709,
    C_VOL_LABEL = 710,
    C_STATUS = 711
};

static HWND control(HWND w, const wchar_t *cls, const wchar_t *text, DWORD style, int x, int y,
                    int width, int height, int id, int px, int weight)
{
    HWND h = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, sd(x), sd(y), sd(width),
                             sd(height), w, (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
    SendMessageW(h, WM_SETFONT, (WPARAM)ui_font(px, weight, 0), TRUE);
    return h;
}

/* 下拉框窗口高度里包含了收起时不可见的列表区域。把可见/可点击区域裁到收起后的
 * 高度，列表仍能按完整窗口高度展开，也不会挡住下面的按钮。展开时移除裁剪。 */
static void combo_clip_closed(HWND combo, int closed_h)
{
    RECT rc;
    HRGN rgn;
    if (!combo || SendMessageW(combo, CB_GETDROPPEDSTATE, 0, 0)) return;
    GetClientRect(combo, &rc);
    rgn = CreateRectRgn(0, 0, rc.right, sd(closed_h));
    if (rgn) SetWindowRgn(combo, rgn, TRUE);
}

/* 输出设备下拉：第一项永远跟随系统默认；已选设备不在列表时保留选择并明确标出不可用。 */
static void refresh_devices(void)
{
    MonitorStatus s;
    int i, selected = 0, found = 0;
    if (!device) return;
    device_count = monitor_devices(devices, 128);
    if (device_count < 0) device_count = 0;
    monitor_snapshot(&s);
    SendMessageW(device, CB_RESETCONTENT, 0, 0);
    SendMessageW(device, CB_ADDSTRING, 0, (LPARAM)L"跟随系统默认");
    for (i = 0; i < device_count; i++) {
        SendMessageW(device, CB_ADDSTRING, 0, (LPARAM)devices[i].name);
        if (s.selected_id[0] && !wcscmp(s.selected_id, devices[i].id)) {
            selected = i + 1;
            found = 1;
        }
    }
    if (s.selected_id[0] && !found) {
        SendMessageW(device, CB_ADDSTRING, 0,
                     (LPARAM)L"已选设备当前不可用（保留选择）");
        selected = device_count + 1;
    }
    SendMessageW(device, CB_SETCURSEL, selected, 0);
}

static void sync(void)
{
    MonitorStatus s;
    UiStateInput in;
    UiMonitorView v;
    wchar_t text[1536], detail[300], avail[200];
    int i, mode, selected, found = 0, pos;
    if (!panel) return;

    monitor_snapshot(&s);
    ui_state_input(&in);
    ui_monitor_view(&in, &s, &v);

    SendMessageW(enabled, BM_SETCHECK, s.wanted ? BST_CHECKED : BST_UNCHECKED, 0);

    mode = !s.suppression ? 0 : (s.module == 1 ? 2 : 1);
    CheckRadioButton(panel, C_MODE_OFF, C_MODE_AEC,
                     mode == 0 ? C_MODE_OFF : (mode == 1 ? C_MODE_RING : C_MODE_AEC));
    EnableWindow(mode_ring, s.ring_available ? TRUE : FALSE);
    EnableWindow(mode_aec, s.aec_available ? TRUE : FALSE);
    EnableWindow(delay, (mode == 2 && s.aec_available) ? TRUE : FALSE);
    EnableWindow(resetbtn,
                 (mode != 0 && (mode == 1 ? s.ring_available : s.aec_available)) ? TRUE : FALSE);
    {
        int idx = s.delay_ms / 10 - 1;
        if (idx < 0) idx = 0;
        if (idx > 39) idx = 39;
        if (SendMessageW(delay, CB_GETCURSEL, 0, 0) != idx)
            SendMessageW(delay, CB_SETCURSEL, idx, 0);
    }

    SetWindowTextW(vol_label, v.volume);
    pos = s.volume;
    if (pos < 0) pos = 0;
    if (pos > 100) pos = 100;
    if (SendMessageW(volume, TBM_GETPOS, 0, 0) != pos)
        SendMessageW(volume, TBM_SETPOS, TRUE, pos);

    /* 与主栏/其他窗口保持同一选择；设备列表变化时由 WM_DEVICECHANGE/刷新重建。 */
    selected = 0;
    if (s.selected_id[0]) {
        for (i = 0; i < device_count; i++)
            if (!wcscmp(s.selected_id, devices[i].id)) {
                selected = i + 1;
                found = 1;
                break;
            }
        if (!found) {
            if (!SendMessageW(device, CB_GETDROPPEDSTATE, 0, 0) &&
                SendMessageW(device, CB_GETCOUNT, 0, 0) == device_count + 1)
                refresh_devices();
            selected = device_count + 1;
        }
    }
    if ((int)SendMessageW(device, CB_GETCURSEL, 0, 0) != selected)
        SendMessageW(device, CB_SETCURSEL, selected, 0);

    if (v.state == UI_MON_UNAVAILABLE) {
        swprintf(text, 1536, L"监听：%ls\r\n%ls\r\n处理效果：%ls", v.badge, v.note, v.effect);
    } else {
        if (v.state == UI_MON_OFF)
            wcscpy(detail, L"关闭（默认关闭，不会自动开启）");
        else if (v.state == UI_MON_PLAYING)
            swprintf(detail, 300, L"正在播放：%ls", s.device[0] ? s.device : L"系统默认输出");
        else if (v.state == UI_MON_MUTED)
            wcscpy(detail, L"正在播放，但本地静音拦住了监听；取消本地静音后恢复");
        else if (v.state == UI_MON_OPENING)
            wcscpy(detail, L"正在打开输出设备…");
        else
            wcscpy(detail, L"—");
        swprintf(text, 1536, L"监听：%ls · %ls\r\n%ls\r\n处理效果：%ls", v.badge, detail, v.note,
                 v.effect);
    }
    swprintf(avail, 200, L"模块可用性：Ring Out %ls；SpeexDSP AEC %ls",
             s.ring_available ? L"可用" : L"不可用（模块未加载）",
             s.aec_available ? L"可用" : L"不可用（模块未加载）");
    wcscat(text, L"\r\n");
    wcscat(text, avail);
    if (v.mute_note[0]) {
        wcscat(text, L"\r\n");
        wcscat(text, v.mute_note);
    }
    if ((int)(reset_notice_until - GetTickCount()) > 0) {
        wcscat(text, L"\r\n已请求重置当前算法：");
        if (mode == 0)
            wcscat(text, L"当前未选择处理模块。");
        else if (mode == 1)
            wcscat(text, L"清空 Ring Out 学到的陷波；延迟不变，也不重启播放设备。");
        else
            wcscat(text, L"让 SpeexDSP AEC 重新收敛；延迟不变，也不重启播放设备。");
    }
    SetWindowTextW(status, text);
}

static LRESULT CALLBACK proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE: {
        monitor_init();
        panel_brush = CreateSolidBrush(g_th.paper_hi);
        control(w, L"STATIC", L"监听实验室", 0, 24, 14, 560, 30, 0, 20, FW_SEMIBOLD);
        control(w, L"STATIC", L"只处理你耳朵听到的那一份；虚拟麦克风收到的声音不变。",
                0, 24, 44, 592, 24, 0, 14, FW_NORMAL);
        enabled = control(w, L"BUTTON", L"启用本机监听", BS_AUTOCHECKBOX | WS_TABSTOP, 24, 74,
                          160, 26, C_ENABLE, 14, FW_NORMAL);
        control(w, L"STATIC", L"输出设备", 0, 24, 106, 200, 24, 0, 14, FW_SEMIBOLD);
        control(w, L"STATIC", L"跟随默认时，默认输出变化会跟过去", SS_RIGHT, 220, 108, 396, 22,
                0, 12, FW_NORMAL);
        device = control(w, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 24,
                         132, 466, 240, C_DEVICE, 14, FW_NORMAL);
        combo_clip_closed(device, 28);
        refreshbtn = control(w, L"BUTTON", L"刷新设备", BS_PUSHBUTTON | WS_TABSTOP, 502, 132,
                             114, 28, C_REFRESH, 14, FW_NORMAL);
        control(w, L"STATIC", L"指定设备不可用时，监听会暂停并给出提示，不会偷偷换到其他扬声器。",
                0, 24, 164, 592, 22, 0, 12, FW_NORMAL);
        control(w, L"STATIC", L"监听音量", 0, 24, 196, 140, 24, 0, 14, FW_SEMIBOLD);
        control(w, L"STATIC", L"独立于本地增益", 0, 150, 198, 200, 22, 0, 12, FW_NORMAL);
        vol_label = control(w, L"STATIC", L"70%", SS_RIGHT, 450, 196, 166, 24, C_VOL_LABEL, 14,
                            FW_NORMAL);
        volume = control(w, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS | WS_TABSTOP, 24, 222,
                         592, 32, C_VOLUME, 14, FW_NORMAL);
        SendMessageW(volume, TBM_SETRANGE, TRUE, MAKELONG(0, 100));
        SendMessageW(volume, TBM_SETLINESIZE, 0, 5);
        SendMessageW(volume, TBM_SETPAGESIZE, 0, 10);
        control(w, L"STATIC", L"处理模块", 0, 24, 266, 140, 24, 0, 14, FW_SEMIBOLD);
        control(w, L"STATIC", L"默认关闭，只作用于本机监听副本", SS_RIGHT, 220, 268, 396, 22,
                0, 12, FW_NORMAL);
        mode_off = control(w, L"BUTTON", L"原声（未加处理）",
                           BS_AUTORADIOBUTTON | WS_GROUP | WS_TABSTOP, 24, 294, 592, 24,
                           C_MODE_OFF, 14, FW_NORMAL);
        mode_ring = control(w, L"BUTTON", L"Ring Out — 自动检测并抑制啸叫", BS_AUTORADIOBUTTON,
                            24, 320, 592, 24, C_MODE_RING, 14, FW_NORMAL);
        mode_aec = control(w, L"BUTTON", L"SpeexDSP AEC（实验）— 回声消除", BS_AUTORADIOBUTTON,
                           24, 346, 592, 24, C_MODE_AEC, 14, FW_NORMAL);
        control(w, L"STATIC", L"播放到返回延迟", 0, 24, 382, 150, 24, 0, 14, FW_NORMAL);
        delay = control(w, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 180,
                        380, 100, 220, C_DELAY, 14, FW_NORMAL);
        combo_clip_closed(delay, 28);
        for (int ms = 10; ms <= 400; ms += 10) {
            wchar_t b[32];
            swprintf(b, 32, L"%d", ms);
            SendMessageW(delay, CB_ADDSTRING, 0, (LPARAM)b);
        }
        control(w, L"STATIC", L"选中 SpeexDSP AEC 后可调；改后重新收敛", 0, 290, 382, 326, 22,
                0, 12, FW_NORMAL);
        control(w, L"STATIC",
                L"包含播放排队、声音传播、手机采集、网络和接收解码；没有适合所有设备的固定值。",
                0, 24, 410, 592, 22, 0, 12, FW_NORMAL);
        resetbtn = control(w, L"BUTTON", L"重置当前算法", BS_PUSHBUTTON | WS_TABSTOP, 24, 444,
                           160, 32, C_RESET, 14, FW_NORMAL);
        control(w, L"STATIC",
                L"只清空当前算法的学习状态：Ring Out 清空陷波，AEC 重新收敛。延迟不变，也不会重启播放设备。",
                0, 196, 444, 420, 40, 0, 12, FW_NORMAL);
        control(w, L"STATIC",
                L"边界说清楚：处理只作用于本机监听的副本，不会写回虚拟麦克风。本地增益和本地静音在分岔之前，对两边都有效。优先用耳机试听，再考虑扬声器。",
                0, 24, 490, 592, 46, 0, 12, FW_NORMAL);
        status = control(w, L"STATIC", L"", SS_LEFT, 24, 548, 592, 140, C_STATUS, 14, FW_NORMAL);
        refresh_devices();
        sync();
        SetTimer(w, 1, 250, NULL);
        return 0;
    }
    case WM_APP + 20:
        if (panel_brush) DeleteObject(panel_brush);
        panel_brush = CreateSolidBrush(g_th.paper_hi);
        RedrawWindow(w, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
        return 0;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
        SetTextColor((HDC)wp, g_th.ink);
        SetBkColor((HDC)wp, g_th.paper_hi);
        return (LRESULT)panel_brush;
    case WM_ERASEBKGND: {
        RECT r;
        GetClientRect(w, &r);
        FillRect((HDC)wp, &r, panel_brush);
        return 1;
    }
    case WM_TIMER:
        sync();
        return 0;
    case WM_DEVICECHANGE:
        refresh_devices();
        sync();
        return TRUE;
    case WM_HSCROLL:
        if ((HWND)lp == volume) monitor_volume((int)SendMessageW(volume, TBM_GETPOS, 0, 0));
        sync();
        return 0;
    case WM_COMMAND: {
        int id = LOWORD(wp), event = HIWORD(wp);
        if (id == IDCANCEL && event == BN_CLICKED) {
            ShowWindow(w, SW_HIDE);
            return 0;
        }
        if (id == C_ENABLE && event == BN_CLICKED)
            monitor_enable(SendMessageW(enabled, BM_GETCHECK, 0, 0) == BST_CHECKED);
        if ((id == C_DEVICE || id == C_DELAY) && event == CBN_DROPDOWN)
            SetWindowRgn(id == C_DEVICE ? device : delay, NULL, TRUE);
        if ((id == C_DEVICE || id == C_DELAY) && event == CBN_CLOSEUP)
            combo_clip_closed(id == C_DEVICE ? device : delay, 28);
        if (id == C_DEVICE && event == CBN_SELCHANGE) {
            int i = (int)SendMessageW(device, CB_GETCURSEL, 0, 0);
            if (i == 0) {
                monitor_device_select(L"", L"");
            } else if (i >= 1 && i <= device_count) {
                monitor_device_select(devices[i - 1].id, devices[i - 1].name);
            }
        }
        if ((id == C_MODE_OFF || id == C_MODE_RING || id == C_MODE_AEC) && event == BN_CLICKED) {
            if (id == C_MODE_OFF) monitor_effect(0, 0);
            else if (id == C_MODE_RING) monitor_effect(1, 0);
            else monitor_effect(1, 1);
        }
        if (id == C_DELAY && event == CBN_SELCHANGE)
            monitor_delay(((int)SendMessageW(delay, CB_GETCURSEL, 0, 0) + 1) * 10);
        if (id == C_RESET && event == BN_CLICKED) {
            monitor_reset();
            reset_notice_until = GetTickCount() + 4000;
        }
        if (id == C_REFRESH && event == BN_CLICKED) refresh_devices();
        sync();
        return 0;
    }
    case WM_CLOSE:
        ShowWindow(w, SW_HIDE);
        return 0;
    case WM_DESTROY:
        KillTimer(w, 1);
        if (panel_brush) {
            DeleteObject(panel_brush);
            panel_brush = NULL;
        }
        panel = NULL;
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

void monitor_show(HWND owner)
{
    if (!panel) {
        WNDCLASSW wc = {0};
        INITCOMMONCONTROLSEX ic = {sizeof(ic), ICC_BAR_CLASSES};
        RECT r = {0, 0, sd(640), sd(700)};
        InitCommonControlsEx(&ic);
        wc.lpfnWndProc = proc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = L"MicLinkMonitorTest";
        wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        RegisterClassW(&wc);
        AdjustWindowRectEx(&r, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, 0, WS_EX_TOOLWINDOW);
        panel = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"MicLink · 监听实验室",
                                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, CW_USEDEFAULT,
                                CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, owner, NULL,
                                wc.hInstance, NULL);
    }
    ShowWindow(panel, SW_SHOW);
    SetForegroundWindow(panel);
}

void monitor_theme_changed(void)
{
    if (panel) SendMessageW(panel, WM_APP + 20, 0, 0);
}

int monitor_handle_message(MSG *msg)
{
    return panel && IsWindowVisible(panel) && (msg->hwnd == panel || IsChild(panel, msg->hwnd)) &&
           IsDialogMessageW(panel, msg);
}
