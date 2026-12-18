/* ui_model.c — 04 Windows 主框架的显示派生（只读投影，无副作用）。
 *
 * 所有文案/可用性决定都从现有会话、驱动与表单事实派生；这里不保存连接状态，
 * 不触碰窗口、网络、音频设备或驱动。调用方仍以引擎与 UI 输入控件为唯一事实源。
 */
#include "ui_model.h"
#include <wchar.h>
#include <string.h>
#include <stdio.h>

static int is_space_w(wchar_t c) { return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n'; }

static void trim_copy(wchar_t *dst, int cap, const wchar_t *src)
{
    const wchar_t *a = src ? src : L"";
    const wchar_t *b;
    int n;
    if (cap <= 0) return;
    while (is_space_w(*a)) a++;
    b = a + wcslen(a);
    while (b > a && is_space_w(b[-1])) b--;
    n = (int)(b - a);
    if (n >= cap) n = cap - 1;
    if (n > 0) memcpy(dst, a, (size_t)n * sizeof(wchar_t));
    dst[n] = 0;
}

static int is_digit_w(wchar_t c) { return c >= L'0' && c <= L'9'; }
static int is_alpha_w(wchar_t c)
{
    return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z');
}

/* 控制/媒体端口：只接受十进制 1..65535。空串返回 0（由调用方决定是否允许），
 * 非法返回 -1。GUI 这里不沿用 wcstol 的 + 号/前后空白之外的口径：端口就是数字。 */
static int parse_port(const wchar_t *s, int *out)
{
    wchar_t tmp[32];
    int i, value = 0;
    trim_copy(tmp, 32, s);
    if (!tmp[0]) return 0;
    for (i = 0; tmp[i]; i++) {
        if (!is_digit_w(tmp[i])) return -1;
        value = value * 10 + (int)(tmp[i] - L'0');
        if (value > 65535) return -1;
    }
    if (value < 1) return -1;
    if (out) *out = value;
    return 1;
}

/* 与原型/基线一致的手机地址校验：
 *  - 纯数字与点：必须是 4 组 0..255 的完整 IPv4；
 *  - 否则只能是字母、数字、点和连字符（主机名）。 */
static int host_ok(const wchar_t *h, wchar_t *err, int errcap)
{
    int i, dots = 0, numeric_ish = 1;
    if (!h[0]) {
        wcsncpy(err, L"填手机地址。", errcap - 1); err[errcap - 1] = 0;
        return 0;
    }
    for (i = 0; h[i]; i++)
        if (is_space_w(h[i])) {
            wcsncpy(err, L"地址里不能有空格。", errcap - 1); err[errcap - 1] = 0;
            return 0;
        }
    for (i = 0; h[i]; i++)
        if (!is_digit_w(h[i]) && h[i] != L'.') { numeric_ish = 0; break; }
    if (numeric_ish) {
        int parts = 1, digits = 0, value = 0;
        for (i = 0; h[i]; i++) {
            if (h[i] == L'.') {
                if (digits == 0 || value > 255) {
                    wcsncpy(err, L"IPv4 地址要 4 组 0–255 的数字。", errcap - 1); err[errcap - 1] = 0;
                    return 0;
                }
                parts++; digits = 0; value = 0;
            } else {
                digits++;
                value = value * 10 + (int)(h[i] - L'0');
                if (value > 255) {
                    wcsncpy(err, L"IPv4 地址要 4 组 0–255 的数字。", errcap - 1); err[errcap - 1] = 0;
                    return 0;
                }
            }
        }
        if (parts != 4 || digits == 0 || value > 255) {
            wcsncpy(err, L"IPv4 地址要 4 组 0–255 的数字。", errcap - 1); err[errcap - 1] = 0;
            return 0;
        }
        (void)dots;
        return 1;
    }
    for (i = 0; h[i]; i++)
        if (!is_alpha_w(h[i]) && !is_digit_w(h[i]) && h[i] != L'.' && h[i] != L'-') {
            wcsncpy(err, L"地址只能有字母、数字、点和连字符。", errcap - 1); err[errcap - 1] = 0;
            return 0;
        }
    return 1;
}

void ui_wifi_validate(const UiWifiForm *form, UiWifiValidation *out)
{
    wchar_t host[256], port[32], media[32];
    int pv = 0, mv = 0, p, m;
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->first_bad = UI_FIELD_NONE;
    if (!form) {
        out->ok = 0;
        out->first_bad = UI_FIELD_HOST;
        wcscpy(out->host_error, L"填手机地址。");
        return;
    }

    trim_copy(host, 256, form->host);
    trim_copy(port, 32, form->port);
    trim_copy(media, 32, form->media);

    if (!host_ok(host, out->host_error, 128)) out->first_bad = UI_FIELD_HOST;

    p = parse_port(port, &pv);
    if (p <= 0) {
        if (p == 0) wcscpy(out->port_error, L"填 1–65535 的端口。");
        else {
            int digits_only = 1; int i;
            for (i = 0; port[i]; i++) if (!is_digit_w(port[i])) { digits_only = 0; break; }
            wcscpy(out->port_error, digits_only ? L"端口要在 1–65535 之间。" : L"端口要是 1–65535 的数字。");
        }
        if (out->first_bad == UI_FIELD_NONE) out->first_bad = UI_FIELD_PORT;
    }

    m = parse_port(media, &mv);
    if (m < 0) {
        int digits_only = 1; int i;
        for (i = 0; media[i]; i++) if (!is_digit_w(media[i])) { digits_only = 0; break; }
        wcscpy(out->media_error, digits_only ? L"端口要在 1–65535 之间。" : L"端口要是 1–65535 的数字。");
        if (out->first_bad == UI_FIELD_NONE) out->first_bad = UI_FIELD_MEDIA;
    }

    if (out->first_bad != UI_FIELD_NONE) {
        out->ok = 0;
        return;
    }
    out->ok = 1;
    out->port = pv;
    out->media_port = (m == 1) ? mv : 0;
    if (!WideCharToMultiByte(CP_UTF8, 0, host, -1, out->host_utf8, (int)sizeof(out->host_utf8), NULL, NULL)) {
        out->host_utf8[0] = 0;
        out->ok = 0;
        out->first_bad = UI_FIELD_HOST;
        wcscpy(out->host_error, L"地址无法转换，请检查后重试。");
    }
}

UiMainState ui_main_state(const UiStateInput *in)
{
    if (!in) return UI_MAIN_IDLE;
    if (in->running) {
        if (in->engine_state == ST_STREAMING) {
            /* 本地静音是输出侧事实，不依赖是否已经收到媒体帧。 */
            if (in->mute) return UI_MAIN_LOCAL_MUTED;
            if (in->frames == 0) return UI_MAIN_CONNECTED_NO_MEDIA;
            return UI_MAIN_RECEIVING;
        }
        if (in->engine_state == ST_ERROR) return UI_MAIN_ERROR;
        return UI_MAIN_CONNECTING;
    }
    if (in->has_error) return UI_MAIN_ERROR;
    if (in->driver_state != DRV_READY) return UI_MAIN_DRIVER_NOT_READY;
    return UI_MAIN_IDLE;
}

const wchar_t *ui_driver_badge(int driver_state)
{
    switch (driver_state) {
    case DRV_READY: return L"驱动已就绪";
    case DRV_NOT_INSTALLED: return L"驱动未安装";
    case DRV_NEED_REBOOT: return L"驱动需重启";
    case DRV_INSTALLING: return L"安装中";
    case DRV_WAIT_UAC: return L"等待 UAC";
    case DRV_WRITING: return L"正在写入";
    case DRV_ERROR: return L"驱动错误";
    default: return L"状态未知";
    }
}

const wchar_t *ui_driver_guard(int driver_state)
{
    switch (driver_state) {
    case DRV_READY: return L"";
    case DRV_NEED_REBOOT: return L"重启电脑并重新检查驱动后，才能连接。";
    case DRV_INSTALLING: return L"驱动正在安装，装好后才能连接。";
    case DRV_WAIT_UAC: return L"先在 Windows 的权限提示（UAC）里允许安装，再连接。";
    case DRV_WRITING: return L"驱动正在写入，装好并重新检查后才能连接。";
    case DRV_ERROR: return L"驱动没有正常工作；先修好输出，再连接。";
    case DRV_UNKNOWN: return L"无法确认驱动状态；先在右侧重新检查，再连接。";
    default: return L"先安装 WO Mic 虚拟麦克风驱动，再连接手机。";
    }
}

const wchar_t *ui_driver_description(int driver_state)
{
    switch (driver_state) {
    case DRV_READY: return L"已就绪。在会议或录音软件里把麦克风选成「WO Mic」。";
    case DRV_NEED_REBOOT: return L"驱动已经装好，重启电脑后再点「重新检查」；不需要再安装一遍。";
    case DRV_INSTALLING: return L"正在启动驱动安装程序；马上会请 Windows 确认权限。";
    case DRV_WAIT_UAC: return L"正在等待 Windows 的权限提示；请在提示里点「是」。没看到提示时，看看任务栏有没有闪动的盾牌。";
    case DRV_WRITING: return L"正在写入虚拟麦克风驱动，装好后会自动更新状态。";
    case DRV_ERROR: return L"驱动没有正常工作。可以先重新安装一次；仍然失败，就到「排查」里看细节。";
    case DRV_UNKNOWN: return L"无法确认虚拟麦克风驱动是否可用；先重新检查。";
    default: return L"未检测到驱动。先装驱动，才能把手机声音送进 Windows。";
    }
}

const wchar_t *ui_driver_action_label(int driver_state)
{
    switch (driver_state) {
    case DRV_READY: return L"打开声音设置";
    case DRV_NEED_REBOOT: return L"重新检查";
    case DRV_INSTALLING: return L"正在启动安装程序…";
    case DRV_WAIT_UAC: return L"等待 Windows 权限提示…";
    case DRV_WRITING: return L"正在写入驱动…";
    case DRV_ERROR: return L"重新安装驱动";
    case DRV_UNKNOWN: return L"重新检查";
    default: return L"安装驱动";
    }
}

const wchar_t *ui_driver_alt_label(int driver_state)
{
    switch (driver_state) {
    case DRV_ERROR: return L"查看排查";
    case DRV_READY: return L"重新检查";
    default: return L"";
    }
}

int ui_driver_action_enabled(int driver_state)
{
    switch (driver_state) {
    case DRV_READY:
    case DRV_NOT_INSTALLED:
    case DRV_NEED_REBOOT:
    case DRV_ERROR:
    case DRV_UNKNOWN:
        return 1;
    default:
        return 0;
    }
}

int ui_driver_can_connect(int driver_state)
{
    return driver_state == DRV_READY ? 1 : 0;
}

int ui_driver_can_uninstall(int driver_state)
{
    return (driver_state == DRV_READY || driver_state == DRV_NEED_REBOOT
            || driver_state == DRV_ERROR) ? 1 : 0;
}

const wchar_t *ui_method_label(int transport)
{
    switch (transport) {
    case TRANSPORT_MODE_DIRECT: return L"无线直连";
    case TRANSPORT_MODE_BLUETOOTH: return L"蓝牙";
    case TRANSPORT_MODE_USB: return L"USB";
    default: return L"Wi-Fi";
    }
}

const wchar_t *ui_method_action(int transport)
{
    switch (transport) {
    case TRANSPORT_MODE_DIRECT: return L"加入手机直连组";
    case TRANSPORT_MODE_BLUETOOTH: return L"连接蓝牙手机";
    case TRANSPORT_MODE_USB: return L"连接 USB 手机";
    default: return L"连接手机";
    }
}

void ui_relay_view(const UiStateInput *in, UiRelayView *out)
{
    UiMainState st;
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!in) return;
    st = ui_main_state(in);
    out->state = st;
    out->neutral = 1;

    if (st == UI_MAIN_ERROR) {
        wcscpy(out->tag, L"需要处理");
        wcscpy(out->title, L"没有连上手机。");
        wcscpy(out->turn, L"你");
        wcscpy(out->next, L"确认手机还在等待连接，核对左侧手机地址后点「重新连接」。");
        out->neutral = 0;
        return;
    }
    if (st == UI_MAIN_CONNECTING) {
        wcscpy(out->tag, L"正在连接");
        wcscpy(out->title, L"正在找手机…");
        wcscpy(out->turn, L"电脑");
        wcscpy(out->next, L"正在联系手机。手机上应该显示「等待电脑连接」。");
        return;
    }
    if (st == UI_MAIN_CONNECTED_NO_MEDIA) {
        wcscpy(out->tag, L"已连接 · 尚无媒体");
        wcscpy(out->title, L"电脑连上手机了，还没收到声音。");
        wcscpy(out->turn, L"手机");
        wcscpy(out->next, L"确认已经点了「开始采集」，再对着手机说话。等几秒，看「来自手机」有没有读数。");
        out->neutral = 0;
        return;
    }
    if (st == UI_MAIN_LOCAL_MUTED) {
        if (in->frames == 0) {
            wcscpy(out->tag, L"已连接 · 输出已静音");
            wcscpy(out->title, L"电脑的输出已静音，手机还没送来声音。");
            wcscpy(out->turn, L"电脑");
            wcscpy(out->next, L"取消「本地静音」后，手机开始发送时声音才会写入虚拟麦克风。");
        } else {
            wcscpy(out->tag, L"正在接收 · 输出已静音");
            wcscpy(out->title, L"手机还在发送，电脑的输出被静音了。");
            wcscpy(out->turn, L"电脑");
            wcscpy(out->next, L"取消「本地静音」后，会议软件才会重新收到声音。手机那边不用动。");
        }
        return;
    }
    if (st == UI_MAIN_RECEIVING) {
        wcscpy(out->tag, L"正在接收");
        wcscpy(out->title, L"声音正在写入虚拟麦克风。");
        wcscpy(out->turn, L"电脑");
        wcscpy(out->next, L"去会议或录音软件里，把麦克风选成「WO Mic」。听到你的声音，就算成了。");
        return;
    }
    if (st == UI_MAIN_DRIVER_NOT_READY) {
        if (in->driver_state == DRV_NEED_REBOOT) {
            wcscpy(out->tag, L"需要重启");
            wcscpy(out->title, L"驱动装好了，还差一次重启。");
            wcscpy(out->turn, L"电脑");
            wcscpy(out->next, L"重启电脑后回到这里，点「重新检查」。现在不需要再装一遍驱动。");
        } else if (in->driver_state == DRV_INSTALLING) {
            wcscpy(out->tag, L"驱动安装中");
            wcscpy(out->title, L"正在安装虚拟麦克风驱动。");
            wcscpy(out->turn, L"电脑");
            wcscpy(out->next, L"安装程序马上会请 Windows 确认权限。装好前不用连接手机。");
        } else if (in->driver_state == DRV_WAIT_UAC) {
            wcscpy(out->tag, L"等待 UAC");
            wcscpy(out->title, L"正在等你允许安装驱动。");
            wcscpy(out->turn, L"你");
            out->neutral = 0;
            wcscpy(out->next, L"在 Windows 弹出的权限提示里点「是」。没看到提示时，看看任务栏有没有闪动的盾牌。");
        } else if (in->driver_state == DRV_WRITING) {
            wcscpy(out->tag, L"驱动写入中");
            wcscpy(out->title, L"正在写入虚拟麦克风驱动。");
            wcscpy(out->turn, L"电脑");
            wcscpy(out->next, L"不用操作。装好后，这里会变成「手机先开始，电脑再连接」。");
        } else if (in->driver_state == DRV_ERROR) {
            wcscpy(out->tag, L"驱动错误");
            wcscpy(out->title, L"虚拟麦克风驱动没有正常工作。");
            wcscpy(out->turn, L"电脑");
            wcscpy(out->next, L"在右侧重新安装一次；仍然失败，就到「排查」里复制日志。");
        } else if (in->driver_state == DRV_UNKNOWN) {
            wcscpy(out->tag, L"输出未就绪 · 状态未知");
            wcscpy(out->title, L"还无法确认驱动状态。");
            wcscpy(out->turn, L"电脑");
            wcscpy(out->next, L"先在右侧「输出与监听」点「重新检查」；仍然无法确认，就到「排查」里看细节。");
        } else {
            wcscpy(out->tag, L"输出未就绪");
            wcscpy(out->title, L"还差驱动，声音才有地方去。");
            wcscpy(out->turn, L"电脑");
            wcscpy(out->next, L"先在右侧「输出与监听」里安装 WO Mic 驱动。装好后，再连接手机。");
        }
        return;
    }

    /* UI_MAIN_IDLE */
    out->neutral = 0;
    if (in->transport != TRANSPORT_MODE_WIFI) {
        wcscpy(out->tag, L"尚未接入");
        wcscpy(out->title, L"这个连接方式还没接入。");
        wcscpy(out->turn, L"你");
        swprintf(out->next, 256, L"当前版本先完成 Wi-Fi 主链路；「%ls」将在后续步骤提供。", ui_method_label(in->transport));
        return;
    }
    wcscpy(out->tag, L"等手机先开始");
    wcscpy(out->title, L"手机先开始，电脑再连接。");
    wcscpy(out->turn, L"手机");
    wcscpy(out->next, L"点「开始采集」并选 Wi-Fi；把手机显示的地址填到左侧，然后连接。");
}

void ui_primary_view(const UiStateInput *in, const UiWifiValidation *wifi, UiPrimaryView *out)
{
    int err_state;
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->focus_field = UI_FIELD_NONE;
    if (!in) return;

    if (in->running && in->engine_state != ST_ERROR) {
        if (in->engine_state == ST_STREAMING) {
            out->action = UI_ACT_DISCONNECT;
            wcscpy(out->label, L"断开连接");
            wcscpy(out->helper, L"输入已锁定。断开后可以改地址或换方式。");
            out->enabled = 1;
        } else {
            out->action = UI_ACT_CANCEL;
            wcscpy(out->label, L"取消连接");
            wcscpy(out->helper, L"正在连接手机…输入先锁着。");
            out->enabled = 1;
        }
        return;
    }

    err_state = in->has_error || (in->running && in->engine_state == ST_ERROR);
    out->action = err_state ? UI_ACT_RETRY : UI_ACT_CONNECT;
    wcscpy(out->label, err_state ? L"重新连接" : ui_method_action(in->transport));

    if (in->transport != TRANSPORT_MODE_WIFI) {
        swprintf(out->guard, 256, L"「%ls」的接入界面将在后续步骤提供。", ui_method_label(in->transport));
        out->blocked = 1;
        return;
    }
    if (!ui_driver_can_connect(in->driver_state)) {
        wcscpy(out->guard, ui_driver_guard(in->driver_state));
        out->blocked = 1;
        return;
    }
    if (!wifi || !wifi->ok) {
        UiWifiField bad = wifi ? wifi->first_bad : UI_FIELD_HOST;
        const wchar_t *e = L"";
        if (bad == UI_FIELD_HOST && wifi) e = wifi->host_error;
        else if (bad == UI_FIELD_PORT && wifi) e = wifi->port_error;
        else if (bad == UI_FIELD_MEDIA && wifi) e = wifi->media_error;
        if (bad == UI_FIELD_PORT) swprintf(out->guard, 256, L"控制端口要改对：%ls", e);
        else if (bad == UI_FIELD_MEDIA) swprintf(out->guard, 256, L"媒体端口要改对：%ls", e);
        else { bad = UI_FIELD_HOST; swprintf(out->guard, 256, L"先把手机地址填对：%ls", e); }
        out->focus_field = bad;
        out->blocked = 1;
        return;
    }
    out->enabled = 1;
}

static int db_to_pm(float db)
{
    double t;
    if (!(db > -60.0f)) return 0;
    if (db >= 0.0f) return 1000;
    t = ((double)db + 60.0) / 60.0;
    if (t < 0.0) t = 0.0;
    if (t > 1.0) t = 1.0;
    return (int)(t * 1000.0 + 0.5);
}

void ui_phone_vol_text(int vol, wchar_t *out, int cap)
{
    if (!out || cap <= 0) return;
    if (vol < 0 || vol > 9) wcscpy(out, L"—");
    else if (vol == 0) wcscpy(out, L"0 档 · 静音");
    else if (vol == 5) wcscpy(out, L"5 档 · 0 dB");
    else swprintf(out, cap, L"%d 档 · %+d dB", vol, (vol - 5) * 6);
}

void ui_channel_view(const UiStateInput *in, float phone_db, float signal_db,
                     float peak_db, UiChannelView *out)
{
    UiMainState st;
    int silence, clip, sig_ok;
    double raw;
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!in) return;
    st = ui_main_state(in);
    out->live = (st == UI_MAIN_RECEIVING || st == UI_MAIN_LOCAL_MUTED);
    out->can_mute = (st == UI_MAIN_RECEIVING || st == UI_MAIN_LOCAL_MUTED
                     || st == UI_MAIN_CONNECTED_NO_MEDIA);

    silence = !(phone_db > -50.0f) || !out->live;
    out->from_known = out->live && !silence;
    if (out->from_known) swprintf(out->from_text, 32, L"%.1f dBFS", (double)phone_db);
    else wcscpy(out->from_text, L"—");
    out->from_bar_pm = out->from_known ? db_to_pm(phone_db) : 0;

    raw = (double)signal_db;
    if (raw > 0.0) raw = 0.0;
    clip = out->live && !silence
           && ((double)phone_db + (double)in->gain_db10 / 10.0 > 0.05);
    sig_ok = out->live && !silence && (signal_db > -50.0f);
    out->signal_known = sig_ok;
    out->clip = clip;
    if (sig_ok) swprintf(out->signal_text, 32, L"%.1f", raw);
    else wcscpy(out->signal_text, L"—");
    out->signal_bar_pm = sig_ok ? db_to_pm((float)raw) : 0;

    if (!out->live || silence) {
        wcscpy(out->signal_flag, L"无信号");
        out->flag_on = 1;
    } else if (clip) {
        wcscpy(out->signal_flag, L"削波");
        out->flag_on = 1;
    } else {
        out->signal_flag[0] = 0;
        out->flag_on = 0;
    }

    if (out->live && !silence && peak_db > -50.0f) {
        double pk = peak_db > 0.0f ? 0.0 : (double)peak_db;
        swprintf(out->peak_text, 48, L"峰值 %.1f", pk);
        out->peak_bar_pm = db_to_pm((float)pk);
    } else {
        wcscpy(out->peak_text, L"峰值 —");
        out->peak_bar_pm = 0;
    }

    if (!out->live) {
        if (st == UI_MAIN_CONNECTED_NO_MEDIA)
            wcscpy(out->note, L"控制连接已好，声音还没到。先看「来自手机」有没有读数。");
        else if (st == UI_MAIN_CONNECTING || st == UI_MAIN_ERROR)
            wcscpy(out->note, L"还没有声音进来。连上并开始接收后，这里才会有读数。");
        else if (st == UI_MAIN_DRIVER_NOT_READY)
            wcscpy(out->note, L"输出还没准备好；主表要等连接并收到声音后才有读数。");
        else
            wcscpy(out->note, L"连接并收到声音后，这里才会有读数。");
        return;
    }
    if (in->mute) {
        if (in->frames == 0)
            wcscpy(out->note, L"输出已静音；手机还没送来声音，主表暂时没有读数。");
        else
            wcscpy(out->note, L"主表还在读：这是本地静音前的信号。输出已被静音。");
        out->note_strong = 1;
    } else if (silence) {
        wcscpy(out->note, L"手机连着，但这几秒没有信号。手机上可能开了「发送静音」，或把推流音量调到了 0。");
    } else if (clip) {
        wcscpy(out->note, L"本地增益偏高，声音大的时候已经削波。把「本地增益」调低一点。");
        out->note_strong = 1;
    } else if (in->gain_db10 <= -360) {
        wcscpy(out->note, L"本地增益很低，主表也被压低了。可以把它调回 0 dB 附近。");
    } else {
        wcscpy(out->note, L"主表 = 来自手机 + 本地增益；本地静音不会改变它。");
    }
}

void ui_output_view(const UiStateInput *in, UiOutputView *out)
{
    int streaming, error;
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!in) return;

    streaming = in->running && in->engine_state == ST_STREAMING;
    error = (in->running && in->engine_state == ST_ERROR)
            || (!in->running && in->has_error);

    /* 输出状态只读实际输出事实：是否在收、收到多少帧、是否已写入、
     * 驱动是否报告设备可写、本地静音是否截断输出。连接/方式不单独决定它。 */
    if (error) {
        out->state = UI_OUT_NONE;
        wcscpy(out->label, L"没有输出");
        wcscpy(out->note, L"连接没有建立，暂时没有输出。");
        return;
    }
    if (!streaming) {
        if (!in->running) {
            if (!ui_driver_can_connect(in->driver_state)) {
                out->state = UI_OUT_NONE;
                wcscpy(out->label, L"没有输出");
                wcscpy(out->note, L"驱动未就绪，暂时没有输出。");
            } else {
                out->state = UI_OUT_WAITING_CONNECT;
                wcscpy(out->label, L"等待连接");
                wcscpy(out->note, L"驱动已就绪；收到手机的声音后，这里会显示正在写入。");
            }
        } else {
            out->state = UI_OUT_WAITING_CONNECT;
            wcscpy(out->label, L"等待连接");
            wcscpy(out->note, L"正在连接手机，还没有开始写入。");
        }
        return;
    }

    if (in->mute) {
        out->state = UI_OUT_MUTED;
        wcscpy(out->label, L"输出已静音");
        if (in->frames > 0) {
            wcscpy(out->note, L"本地静音只截断输出，手机仍在发送。");
        } else {
            wcscpy(out->note, L"本地静音已开启：只截断输出；手机送来声音时不会写入虚拟麦克风。");
        }
        return;
    }
    if (in->frames == 0) {
        out->state = UI_OUT_WAITING_MEDIA;
        wcscpy(out->label, L"等待手机送来声音");
        wcscpy(out->note, L"控制连接已好；等手机送来第一帧声音。");
        return;
    }
    if (in->injected > 0 && in->device_ready && ui_driver_can_connect(in->driver_state)) {
        out->state = UI_OUT_WRITING;
        wcscpy(out->label, L"正在写入");
        wcscpy(out->note, L"声音正在写入虚拟麦克风。");
    } else {
        out->state = UI_OUT_NONE;
        wcscpy(out->label, L"没有输出");
        wcscpy(out->note, L"已经收到声音，但还没有写入虚拟麦克风；先检查驱动状态。");
    }
}
