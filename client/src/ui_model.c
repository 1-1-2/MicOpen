/* ui_model.c — 04 Windows 主框架的显示派生（只读投影，无副作用）。
 *
 * 所有文案/可用性决定都从现有会话、驱动与表单事实派生；这里不保存连接状态，
 * 不触碰窗口、网络、音频设备或驱动。调用方仍以引擎与 UI 输入控件为唯一事实源。
 */
#include "ui_model.h"
#include <wchar.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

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
static int is_hex_w(wchar_t c)
{
    return is_digit_w(c) || (c >= L'a' && c <= L'f') || (c >= L'A' && c <= L'F');
}
static wchar_t hex_upper_w(wchar_t c)
{
    return (c >= L'a' && c <= L'f') ? (wchar_t)(c - L'a' + L'A') : c;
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
    out->rate = form->rate;
    out->buffer_ms = form->buffer_ms;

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

/* ------------------------------------------------------------ 无线直连 */

static int wide_to_utf8(const wchar_t *src, char *dst, int cap)
{
    int n;
    if (!src || !dst || cap <= 0) return 0;
    n = WideCharToMultiByte(CP_UTF8, 0, src, -1, dst, cap, NULL, NULL);
    if (n <= 0) { dst[0] = 0; return 0; }
    return n - 1;
}

static void set_text(wchar_t *dst, int cap, const wchar_t *src)
{
    if (!dst || cap <= 0) return;
    wcsncpy(dst, src ? src : L"", (size_t)cap - 1);
    dst[cap - 1] = 0;
}

void ui_direct_validate(const UiDirectForm *form, const UiDirectAdapter *adapters,
                        int count, int selected, UiDirectValidation *out)
{
    wchar_t ssid[96];
    int i, len;
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->selected = -1;
    out->first_bad = UI_DIRECT_FIELD_NONE;

    if (!form) {
        wcscpy(out->ssid_error, L"填手机无线直连页面上显示的组名。");
        wcscpy(out->pass_error, L"填手机建组时显示的口令。");
        out->first_bad = UI_DIRECT_FIELD_SSID;
    } else {
        trim_copy(ssid, 96, form->ssid);
        if (!ssid[0]) {
            wcscpy(out->ssid_error, L"填手机无线直连页面上显示的组名。");
            out->first_bad = UI_DIRECT_FIELD_SSID;
        } else {
            len = wide_to_utf8(ssid, out->ssid_utf8, (int)sizeof(out->ssid_utf8));
            if (len <= 0 || len > 32) {
                out->ssid_utf8[0] = 0;
                wcscpy(out->ssid_error, L"组名最多 32 字节，照着手机上抄全。");
                if (out->first_bad == UI_DIRECT_FIELD_NONE) out->first_bad = UI_DIRECT_FIELD_SSID;
            }
        }

        if (!form->passphrase[0]) {
            wcscpy(out->pass_error, L"填手机建组时显示的口令。");
            if (out->first_bad == UI_DIRECT_FIELD_NONE) out->first_bad = UI_DIRECT_FIELD_PASS;
        } else {
            int bad_char = 0;
            for (i = 0; form->passphrase[i]; i++) {
                wchar_t c = form->passphrase[i];
                if (c < 0x20 || c > 0x7E) { bad_char = 1; break; }
            }
            if (bad_char) {
                wcscpy(out->pass_error, L"口令里只能有英文字母、数字和常见符号。");
                if (out->first_bad == UI_DIRECT_FIELD_NONE) out->first_bad = UI_DIRECT_FIELD_PASS;
            } else {
                len = wide_to_utf8(form->passphrase, out->passphrase_utf8,
                                   (int)sizeof(out->passphrase_utf8));
                if (len < 8) {
                    out->passphrase_utf8[0] = 0;
                    wcscpy(out->pass_error, L"口令通常至少 8 位，照着手机上的抄全。");
                    if (out->first_bad == UI_DIRECT_FIELD_NONE) out->first_bad = UI_DIRECT_FIELD_PASS;
                } else if (len > 63) {
                    out->passphrase_utf8[0] = 0;
                    wcscpy(out->pass_error, L"口令通常不超过 63 位，请核对。");
                    if (out->first_bad == UI_DIRECT_FIELD_NONE) out->first_bad = UI_DIRECT_FIELD_PASS;
                }
            }
        }
    }

    if (!adapters || count <= 0) {
        wcscpy(out->adapter_error, L"没有检测到可用的无线网卡。");
        if (out->first_bad == UI_DIRECT_FIELD_NONE) out->first_bad = UI_DIRECT_FIELD_ADAPTER;
    } else if (selected < 0 || selected >= count) {
        wcscpy(out->adapter_error, L"选一块可用来加入的无线网卡。");
        if (out->first_bad == UI_DIRECT_FIELD_NONE) out->first_bad = UI_DIRECT_FIELD_ADAPTER;
    } else if (!adapters[selected].wireless) {
        wcscpy(out->adapter_error, L"所选网卡不是无线网卡，不能用于加入手机组。");
        if (out->first_bad == UI_DIRECT_FIELD_NONE) out->first_bad = UI_DIRECT_FIELD_ADAPTER;
    } else if (adapters[selected].carries_default_route || adapters[selected].internet) {
        wcscpy(out->adapter_error, L"所选网卡承载默认路由或正在上网，不能用于加入。");
        if (out->first_bad == UI_DIRECT_FIELD_NONE) out->first_bad = UI_DIRECT_FIELD_ADAPTER;
    } else {
        out->selected = selected;
    }
    out->ok = (out->first_bad == UI_DIRECT_FIELD_NONE);
}

int ui_direct_adapter_selectable(const UiDirectAdapter *adapter)
{
    return adapter && adapter->wireless && !adapter->carries_default_route
           && !adapter->internet;
}

void ui_direct_adapter_status(const UiDirectAdapter *adapter, wchar_t *out, int cap)
{
    if (!out || cap <= 0) return;
    out[0] = 0;
    if (!adapter) return;
    if (!adapter->wireless)
        set_text(out, cap, L"不可选：不是无线网卡");
    else if (adapter->internet)
        set_text(out, cap, L"不可选：正承载上网连接，不会自动切走");
    else if (adapter->carries_default_route)
        set_text(out, cap, L"不可选：承载默认路由，不会自动切走");
    else if (adapter->band == UI_DIRECT_BAND_24_ONLY)
        set_text(out, cap, L"仅 2.4 GHz · 请对照手机频段");
    else
        set_text(out, cap, L"频段无法自动判断 · 请对照手机");
}

void ui_direct_adapter_note(const UiDirectAdapter *adapter, wchar_t *out, int cap)
{
    if (!out || cap <= 0) return;
    out[0] = 0;
    if (!adapter) return;
    if (adapter->band == UI_DIRECT_BAND_24_ONLY)
        set_text(out, cap,
                 L"这块网卡只支持 2.4 GHz；如果手机建的是 5 GHz 组，会加不进去。请对照手机上显示的频段。");
    else
        set_text(out, cap,
                 L"MicLink 无法自动判断手机组和这块网卡的频段；请对照手机上显示的频段。");
}

const wchar_t *ui_direct_hint_text(void)
{
    return L"MicLink 不会自动搜索手机组；加入不会切换上网网络，也不会改动默认路由。";
}

void ui_direct_summary(const UiDirectForm *form, const UiDirectAdapter *selected_adapter,
                       const char *local_ipv4, UiDirectSummary *out)
{
    wchar_t ssid[96];
    if (!out) return;
    memset(out, 0, sizeof(*out));
    trim_copy(ssid, 96, form ? form->ssid : L"");
    set_text(out->ssid, 96, ssid[0] ? ssid : L"—");
    if (form && form->passphrase[0])
        set_text(out->pass_masked, 64, L"••••••••（连接期间收起）");
    else
        set_text(out->pass_masked, 64, L"—");
    if (selected_adapter && selected_adapter->name[0])
        set_text(out->adapter, 256, selected_adapter->name);
    else
        set_text(out->adapter, 256, L"—");
    if (local_ipv4 && local_ipv4[0]) {
        wchar_t tmp[24];
        if (MultiByteToWideChar(CP_UTF8, 0, local_ipv4, -1, tmp, 24) > 0) {
            tmp[23] = 0;
            set_text(out->local_ipv4, 24, tmp);
        } else {
            set_text(out->local_ipv4, 24, L"—");
        }
    } else {
        set_text(out->local_ipv4, 24, L"—");
    }
}

static int has_txt(const char *haystack, const char *needle)
{
    return haystack && needle && strstr(haystack, needle) != NULL;
}

/* 回滚部分失败的原文里带着本次尝试的定向错误码；主界面照实呈现这一句，
 * 不把它降成普通错误或普通取消。 */
static void rollback_fact_text(const char *raw, wchar_t *out, int cap)
{
    const char *p = raw ? strstr(raw, "定向回滚部分失败") : NULL;
    if (p) {
        wchar_t tmp[192];
        wchar_t *cut;
        if (MultiByteToWideChar(CP_UTF8, 0, p, -1, tmp, 192) > 0) {
            tmp[191] = 0;
            cut = wcspbrk(tmp, L"；;\r\n");
            if (cut) *cut = 0;
            if (tmp[0]) {
                set_text(out, cap, tmp);
                return;
            }
        }
    }
    set_text(out, cap, L"加入失败，部分配置没恢复。");
}

void ui_direct_error_view(const char *raw_error_utf8, UiErrorCopy *out)
{
    const char *raw = raw_error_utf8 ? raw_error_utf8 : "";
    if (!out) return;
    memset(out, 0, sizeof(*out));

    /* 回滚失败优先：它比最初的加入失败更需要用户知道发生了什么。 */
    if (has_txt(raw, "定向回滚部分失败") || has_txt(raw, "回滚失败") ||
        has_txt(raw, "撤销") ||
        (has_txt(raw, "删除") && has_txt(raw, "失败"))) {
        rollback_fact_text(raw, out->fact, 192);
        set_text(out->cause, 192,
                 L"本次尝试的 profile、防火墙规则或网卡 metric 可能仍有残留；系统没有全部撤销。");
        set_text(out->next, 224,
                 L"先看「排查」的原始信息，再核对本次直连的 profile、防火墙规则和网卡 metric；确认前不要重复加入。");
        return;
    }
    if (has_txt(raw, "清理旧配对记录") || has_txt(raw, "旧端点清理=否") ||
        has_txt(raw, "无法清理")) {
        set_text(out->fact, 192, L"WPS 配对未完成：旧配对记录没清理掉。");
        set_text(out->cause, 192, L"手机当前可能不可发现，或 Windows 的配对状态暂时忙碌。");
        set_text(out->next, 224,
                 L"请让手机保持“无线直连”等待页并重新可发现，再点「WPS 配对」重试；仍失败时可在 Windows 设置中移除该手机配对后重试。");
        return;
    }
    if (has_txt(raw, "系统配对") || has_txt(raw, "未知配对失败") ||
        has_txt(raw, "配对认证") || has_txt(raw, "配对方式") ||
        has_txt(raw, "系统未完成配对") || has_txt(raw, "系统已有配对操作") ||
        has_txt(raw, "尚未进入音频握手")) {
        set_text(out->fact, 192, L"WPS 配对没有完成。");
        set_text(out->cause, 192,
                 L"手机可能没有停在无线直连等待页、没有确认连接邀请，或系统配对暂时忙碌。");
        set_text(out->next, 224,
                 L"请让手机保持无线直连等待页并在弹窗点“连接”，再点「WPS 配对」重试；详情看「排查」。");
        return;
    }
    if (has_txt(raw, "取消")) {
        set_text(out->fact, 192, L"已经取消了本次加入。");
        set_text(out->next, 224, L"要再次加入，点「加入手机无线直连组」。");
        return;
    }
    if (has_txt(raw, "WLAN 服务") || has_txt(raw, "WLAN 不可用") ||
        has_txt(raw, "无法枚举") || has_txt(raw, "WLANAutoConfig")) {
        set_text(out->fact, 192, L"无线服务没能加入手机组。");
        set_text(out->cause, 192, L"WLAN 服务没运行，或无线网卡暂时不可用。");
        set_text(out->next, 224, L"确认 WLAN 服务和无线网卡正常后重新加入。");
        return;
    }
    if (has_txt(raw, "默认路由") || has_txt(raw, "不是无线网卡") ||
        has_txt(raw, "所选接口") || has_txt(raw, "所选网卡")) {
        set_text(out->fact, 192, L"这块网卡不能用于加入。");
        set_text(out->cause, 192, L"它正在上网或承载默认路由，或不是无线网卡。");
        set_text(out->next, 224, L"换一块不承载上网的无线网卡，再点「重新加入」。");
        return;
    }
    if (has_txt(raw, "扫描不到") || has_txt(raw, "关联失败") ||
        has_txt(raw, "未获得 IPv4") || has_txt(raw, "DHCP") ||
        has_txt(raw, "加入后未取得")) {
        set_text(out->fact, 192, L"电脑没有加入手机直连组。");
        set_text(out->cause, 192, L"组名或口令不对、手机组关了，或网卡频段不符。");
        set_text(out->next, 224, L"核对手机上显示的组名、口令和频段后再重试。");
        return;
    }
    if (has_txt(raw, "口令") || has_txt(raw, "WPA2-PSK") || has_txt(raw, "profile XML")) {
        set_text(out->fact, 192, L"口令和手机组对不上。");
        set_text(out->cause, 192, L"手机拒绝了这次加入，通常是口令抄错或漏位。");
        set_text(out->next, 224, L"照着手机上显示的口令重新输入，再点「重新加入」。");
        return;
    }
    if (has_txt(raw, "添加本次尝试") || has_txt(raw, "profile") ||
        has_txt(raw, "profile 名称") || has_txt(raw, "接口 GUID")) {
        set_text(out->fact, 192, L"无线配置没能用于加入。");
        set_text(out->cause, 192, L"系统拒绝了本次尝试的直连配置。");
        set_text(out->next, 224, L"确认 WLAN 服务正常后重新加入；详情看排查。");
        return;
    }
    if (has_txt(raw, "握手") || has_txt(raw, "101") || has_txt(raw, "102") ||
        has_txt(raw, "103") || has_txt(raw, "UDP") || has_txt(raw, "媒体") ||
        has_txt(raw, "回执") || has_txt(raw, "控制连接") || has_txt(raw, "音频") ||
        has_txt(raw, "会话") || has_txt(raw, "引擎") || has_txt(raw, "socket") ||
        has_txt(raw, "SOCKET") || has_txt(raw, "连接失败") || has_txt(raw, "无应答") ||
        has_txt(raw, "被拒") || has_txt(raw, "无法确定手机")) {
        set_text(out->fact, 192, L"已加入，但音频连接没建立。");
        set_text(out->cause, 192, L"手机可能没停在等待画面，或控制/媒体连接失败。");
        set_text(out->next, 224, L"确认手机在等待后点「重新加入」；详情看排查。");
        return;
    }
    set_text(out->fact, 192, L"没有加入手机直连组。");
    set_text(out->cause, 192, L"无法从系统返回确定具体原因。");
    set_text(out->next, 224, L"核对组名、口令和网卡后点「重新加入」；详情看「排查」。");
}

/* 当前媒体是否仍在到达：必须有真实帧时间戳且落在新鲜窗口内。历史 frames
 * 只说明“曾经收到过”，不能拿来声称此刻仍在接收。 */
static int ui_media_live(const UiStateInput *in)
{
    if (!in || !in->running || in->engine_state != ST_STREAMING || in->frames == 0)
        return 0;
    if (!in->now_ms || !in->last_frame_ms || in->now_ms < in->last_frame_ms) return 0;
    return (in->now_ms - in->last_frame_ms) <= UI_MEDIA_STALE_MS;
}

/* 当前是否仍在真实写入驱动：媒体新鲜、设备可写、驱动就绪，且最近有成功写入。
 * 只用累计 injected 会在断流/写入停止后继续声称“正在写入”。 */
static int ui_inject_live(const UiStateInput *in)
{
    if (!ui_media_live(in)) return 0;
    if (!in->device_ready || in->injected == 0) return 0;
    if (!ui_driver_can_connect(in->driver_state)) return 0;
    if (!in->now_ms || !in->last_inject_ms || in->now_ms < in->last_inject_ms) return 0;
    return (in->now_ms - in->last_inject_ms) <= UI_MEDIA_STALE_MS;
}

/* 连接中/已连接/接收/静音/驱动未就绪这些运行态在直连与其它方式下共用；
 * 只有“握手是否已经算连上”这一处按方式参数化。 */
static UiMainState main_state_running(const UiStateInput *in, int handshake_connected)
{
    if (in->running && in->engine_state == ST_ERROR) return UI_MAIN_ERROR;
    if (!in->running && in->has_error) return UI_MAIN_ERROR;
    /* 驱动是输出的前提。会话进行中驱动掉线时，不能继续用「正在接收」把
     * 接力句写成「声音正在写入虚拟麦克风」；主表读数由 ui_channel_view
     * 按真实到达的媒体单独保留。 */
    if (in->driver_state != DRV_READY) return UI_MAIN_DRIVER_NOT_READY;
    if (in->running) {
        if (in->engine_state == ST_STREAMING) {
            if (in->mute) return UI_MAIN_LOCAL_MUTED;
            if (!ui_media_live(in)) return UI_MAIN_CONNECTED_NO_MEDIA;
            return UI_MAIN_RECEIVING;
        }
        if (handshake_connected && in->engine_state == ST_HANDSHAKE)
            return UI_MAIN_CONNECTED_NO_MEDIA;
        return UI_MAIN_CONNECTING;
    }
    return UI_MAIN_IDLE;
}

UiMainState ui_main_state(const UiStateInput *in)
{
    if (!in) return UI_MAIN_IDLE;
    if (in->reconnect_active) return UI_MAIN_RECONNECTING;
    if (in->transport == TRANSPORT_MODE_DIRECT) {
        /* 无线直连：加入阶段与引擎加入后的音频等待是两件事。加入中即使引擎
         * 还没启动（ST_IDLE）也必须保持 CONNECTING，不能当成空闲。 */
        if (in->direct_phase == MIC_JOIN_SESSION_JOINING) return UI_MAIN_CONNECTING;
        if (in->direct_phase == MIC_JOIN_SESSION_ERROR) return UI_MAIN_ERROR;
        return main_state_running(in, 1);
    }
    return main_state_running(in, 0);
}

/* ---------------------------------------------------------- 蓝牙 / USB */

/* 手动 12 位蓝牙地址：与原型一致，允许冒号 / 连字符 / 空白作分隔，
 * 去掉分隔后必须正好 12 位十六进制；结果规范化为 12 位大写以便交给连接层。 */
void ui_bt_address_validate(const wchar_t *text, wchar_t *normalized, int ncap,
                            wchar_t *error, int ecap, int *ok)
{
    const wchar_t *p;
    wchar_t clean[16];
    int n = 0;
    int bad = 0;
    if (normalized && ncap > 0) normalized[0] = 0;
    if (error && ecap > 0) error[0] = 0;
    if (ok) *ok = 0;
    if (!text) text = L"";
    while (is_space_w(*text)) text++;
    p = text + wcslen(text);
    while (p > text && is_space_w(p[-1])) p--;
    if (p == text) {
        if (error && ecap > 0) wcsncpy(error, L"填 12 位蓝牙地址。", (size_t)ecap - 1);
        if (error && ecap > 0) error[ecap - 1] = 0;
        return;
    }
    {
        const wchar_t *q;
        for (q = text; q < p; q++) {
            wchar_t c = *q;
            if (c == L':' || c == L'-' || is_space_w(c)) continue;
            if (!is_hex_w(c) || n >= 12) { bad = 1; break; }
            clean[n++] = hex_upper_w(c);
        }
    }
    clean[n] = 0;
    if (bad || n != 12) {
        if (error && ecap > 0)
            wcsncpy(error, L"手动地址要 12 位十六进制字符，例如 AA:BB:CC:DD:EE:FF。", (size_t)ecap - 1);
        if (error && ecap > 0) error[ecap - 1] = 0;
        return;
    }
    if (normalized && ncap > 0) {
        wcsncpy(normalized, clean, (size_t)ncap - 1);
        normalized[ncap - 1] = 0;
    }
    if (ok) *ok = 1;
}

void ui_bluetooth_view(const UiBluetoothForm *form, UiBluetoothView *out)
{
    wchar_t manual_err[128];
    int manual_ok = 0;
    int i;
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!form) {
        wcscpy(out->guard, L"先检查已配对的蓝牙手机。");
        return;
    }

    manual_err[0] = 0;
    ui_bt_address_validate(form->manual_text, out->manual_normalized, 16,
                           manual_err, 128, &manual_ok);
    out->manual_ok = manual_ok;
    out->manual = form->manual ? 1 : 0;
    if (form->manual) set_text(out->manual_error, 128, manual_err);

    if (form->manual) {
        if (!manual_ok) {
            out->focus_manual = 1;
            swprintf(out->guard, 256, L"手动蓝牙地址要填对：%ls", manual_err);
            return;
        }
        out->ready = 1;
        wide_to_utf8(out->manual_normalized, out->endpoint, (int)sizeof(out->endpoint));
        set_text(out->target, 128, out->manual_normalized);
        return;
    }

    /* 正常路径只从已配对设备里选，不显示、也不要求任何地址。 */
    if (form->count <= 0 || !form->devices) {
        wcscpy(out->guard, L"还没有已配对的手机；先在 Windows 设置里配对。");
        return;
    }
    for (i = 0; i < form->count; i++) {
        if (form->selected[0] && wcscmp(form->devices[i].address, form->selected) == 0) {
            out->ready = 1;
            if (form->devices[i].name[0]) set_text(out->target, 128, form->devices[i].name);
            else set_text(out->target, 128, form->devices[i].address);
            wide_to_utf8(form->devices[i].address, out->endpoint, (int)sizeof(out->endpoint));
            return;
        }
    }
    wcscpy(out->guard, L"先选一台已配对的手机。");
}

void ui_usb_view(const UiUsbForm *form, UiUsbView *out)
{
    const UiUsbProbe *p = form ? form->probe : NULL;
    int i, count, match = 0;
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!p) {
        out->state = UI_USB_UNCHECKED;
        set_text(out->title, 128, L"还没检查 USB 设备");
        set_text(out->detail, 384, L"点「重新检查」确认 ADB 和手机的 USB 调试授权。");
        set_text(out->guard, 256, L"先检查 USB 手机。");
        return;
    }
    if (p->checking) {
        out->state = UI_USB_CHECKING;
        set_text(out->title, 128, L"正在检查 USB 设备…");
        set_text(out->detail, 384, L"正在确认 ADB 与手机授权，稍等一下。");
        set_text(out->guard, 256, L"正在检查 USB 设备，稍等。");
        return;
    }
    if (!p->adb_available) {
        out->state = UI_USB_NO_ADB;
        set_text(out->title, 128, L"电脑上还没有 ADB");
        set_text(out->detail, 384,
                 L"可能是没装 Google Platform-Tools，或 adb.exe 不在 PATH / MicLink 同目录。先点「怎么准备 ADB」放好 adb.exe，再点「重新检查」。MicLink 不会自动下载。");
        set_text(out->guard, 256, L"电脑上还没有 ADB；USB 连接需要它。");
        return;
    }
    count = p->count;
    if (count < 0) count = 0;
    if (count > UI_USB_MAX_DEVICES) count = UI_USB_MAX_DEVICES;
    if (count == 0) {
        if (p->saw_unauthorized) {
            out->state = UI_USB_UNAUTHORIZED;
            set_text(out->title, 128, L"手机还没有允许这台电脑");
            set_text(out->detail, 384,
                     L"可能是在手机上点了「不允许」，或提示还没确认。解锁手机，在「允许 USB 调试吗？」的提示里点「允许」，再点「重新检查」。");
            set_text(out->guard, 256, L"手机还没有允许这台电脑的 USB 调试。");
        } else {
            out->state = UI_USB_NO_DEVICE;
            set_text(out->title, 128, L"没有发现开启 USB 调试的手机");
            set_text(out->detail, 384,
                     L"可能原因：数据线只充电、USB 调试没开，或手机锁屏了。先用数据线连好手机，在「开发者选项」里打开 USB 调试，并在手机上允许这台电脑。");
            set_text(out->guard, 256, L"没有发现开启 USB 调试的手机。");
        }
        return;
    }
    if (count == 1) {
        out->state = UI_USB_ONE;
        out->ready = 1;
        set_text(out->selected_serial, UI_USB_SERIAL_MAX, p->serials[0]);
        set_text(out->title, 128, L"已找到 1 台手机");
        swprintf(out->detail, 384,
                 L"%ls · 已授权这台电脑。电脑会自动使用它，不需要填端口。", p->serials[0]);
        return;
    }
    out->state = UI_USB_MULTI;
    set_text(out->title, 128, L"选择手机");
    set_text(out->detail, 384, L"一次只连一台。插着多台时，选你要用的那台。");
    for (i = 0; i < count; i++) {
        if (form->selected[0] && wcscmp(form->selected, p->serials[i]) == 0) { match = 1; break; }
    }
    if (!match) {
        set_text(out->guard, 256, L"检测到多台手机，先选一台。");
        return;
    }
    out->ready = 1;
    set_text(out->selected_serial, UI_USB_SERIAL_MAX, form->selected);
}

/* 驱动每个状态的全部文案与可用性只在这张表里定义一次；各显示函数不再
 * 各自 switch，避免同一状态的徽标、原因、动作与门控互相漂移。 */
typedef struct {
    const wchar_t *badge;
    const wchar_t *guard;
    const wchar_t *description;
    const wchar_t *action_label;
    const wchar_t *alt_label;
    int action_enabled;
    int can_connect;
    int can_uninstall;
} DriverCopy;

static const DriverCopy g_driver_copy[] = {
    [DRV_UNKNOWN] = {
        L"状态未知",
        L"无法确认驱动状态；先在右侧重新检查，再连接。",
        L"无法确认虚拟麦克风驱动是否可用；先重新检查。",
        L"重新检查", L"", 1, 0, 0
    },
    [DRV_NOT_INSTALLED] = {
        L"驱动未安装",
        L"先安装 WO Mic 虚拟麦克风驱动，再连接手机。",
        L"未检测到驱动。先装驱动，才能把手机声音送进 Windows。",
        L"安装驱动", L"", 1, 0, 0
    },
    [DRV_READY] = {
        L"驱动已就绪",
        L"",
        L"已就绪。在会议或录音软件里把麦克风选成「WO Mic」。",
        L"打开声音设置", L"重新检查", 1, 1, 1
    },
    [DRV_NEED_REBOOT] = {
        L"驱动需重启",
        L"重启电脑并重新检查驱动后，才能连接。",
        L"驱动已经装好，重启电脑后再点「重新检查」；不需要再安装一遍。",
        L"重新检查", L"", 1, 0, 1
    },
    [DRV_INSTALLING] = {
        L"安装中",
        L"驱动正在安装，装好后才能连接。",
        L"正在启动驱动安装程序；马上会请 Windows 确认权限。",
        L"正在启动安装程序…", L"", 0, 0, 0
    },
    [DRV_WAIT_UAC] = {
        L"等待 UAC",
        L"先在 Windows 的权限提示（UAC）里允许安装，再连接。",
        L"正在等待 Windows 的权限提示；请在提示里点「是」。没看到提示时，看看任务栏有没有闪动的盾牌。",
        L"等待 Windows 权限提示…", L"", 0, 0, 0
    },
    [DRV_WRITING] = {
        L"正在写入",
        L"驱动正在写入，装好并重新检查后才能连接。",
        L"正在写入虚拟麦克风驱动，装好后会自动更新状态。",
        L"正在写入驱动…", L"", 0, 0, 0
    },
    [DRV_ERROR] = {
        L"驱动错误",
        L"驱动没有正常工作；先修好输出，再连接。",
        L"驱动没有正常工作，无法确定具体原因。先重新安装一次；仍然失败，就到「排查」里看细节并复制诊断。",
        L"重新安装驱动", L"查看排查", 1, 0, 1
    }
};

/* 越界/未知枚举值保持旧回退语义：不冒充可用，也不启用动作。 */
static const DriverCopy g_driver_other = {
    L"状态未知",
    L"先安装 WO Mic 虚拟麦克风驱动，再连接手机。",
    L"未检测到驱动。先装驱动，才能把手机声音送进 Windows。",
    L"安装驱动", L"", 0, 0, 0
};

static const DriverCopy *driver_copy(int driver_state)
{
    if (driver_state < 0
        || driver_state >= (int)(sizeof(g_driver_copy) / sizeof(g_driver_copy[0])))
        return &g_driver_other;
    return &g_driver_copy[driver_state];
}

const wchar_t *ui_driver_badge(int driver_state) { return driver_copy(driver_state)->badge; }
const wchar_t *ui_driver_guard(int driver_state) { return driver_copy(driver_state)->guard; }
const wchar_t *ui_driver_description(int driver_state) { return driver_copy(driver_state)->description; }
const wchar_t *ui_driver_action_label(int driver_state) { return driver_copy(driver_state)->action_label; }
const wchar_t *ui_driver_alt_label(int driver_state) { return driver_copy(driver_state)->alt_label; }
int ui_driver_action_enabled(int driver_state) { return driver_copy(driver_state)->action_enabled; }
int ui_driver_can_connect(int driver_state) { return driver_copy(driver_state)->can_connect; }
int ui_driver_can_uninstall(int driver_state) { return driver_copy(driver_state)->can_uninstall; }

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
    case TRANSPORT_MODE_DIRECT: return L"加入手机无线直连组";
    case TRANSPORT_MODE_BLUETOOTH: return L"连接蓝牙手机";
    case TRANSPORT_MODE_USB: return L"连接 USB 手机";
    default: return L"连接手机";
    }
}

/* 自动重连 / 启动自动连接的专用错误文案；普通错误返回 0 走原路径。 */
static int relay_specific_error(const UiStateInput *in, UiRelayView *out)
{
    if (!in || !out) return 0;
    switch (in->error_kind) {
    case UI_ERR_RECONNECT_EXHAUSTED:
        wcscpy(out->tag, L"自动重连未成功");
        wcscpy(out->title, L"自动重连没有成功。");
        wcscpy(out->turn, L"你");
        wcscpy(out->next,
               L"已经试了 3 次，已停止自动重试。确认手机仍在等待后，点「重新连接」手动再试。");
        out->neutral = 0;
        return 1;
    case UI_ERR_RECONNECT_CANCELED:
        wcscpy(out->tag, L"已取消重连");
        wcscpy(out->title, L"已取消自动重连。");
        wcscpy(out->turn, L"你");
        wcscpy(out->next,
               L"连接保持断开。点「重新连接」可手动再试；手动连接不会再自动重试。");
        out->neutral = 0;
        return 1;
    case UI_ERR_RECONNECT_DISABLED:
        wcscpy(out->tag, L"已停止重连");
        wcscpy(out->title, L"已关闭自动重连，重试已停止。");
        wcscpy(out->turn, L"你");
        wcscpy(out->next,
               L"点「重新连接」可手动再连；需要自动重试时再到设置里打开。");
        out->neutral = 0;
        return 1;
    case UI_ERR_STARTUP_FAILED:
        wcscpy(out->tag, L"启动连接未成功");
        wcscpy(out->title, L"启动时的一次自动连接没有成功。");
        wcscpy(out->turn, L"你");
        wcscpy(out->next, L"已经停止自动尝试；点「重新连接」手动再试。");
        out->neutral = 0;
        return 1;
    default:
        return 0;
    }
}

static void relay_put(UiRelayView *out, const wchar_t *tag, const wchar_t *title,
                      const wchar_t *turn, const wchar_t *next, int neutral)
{
    wcscpy(out->tag, tag);
    wcscpy(out->title, title);
    wcscpy(out->turn, turn);
    wcscpy(out->next, next);
    out->neutral = neutral;
}

/* 驱动未就绪的接力文案：直连与其它方式只在“装好后做什么”的末尾不同。 */
static void relay_driver_not_ready(const UiStateInput *in, UiRelayView *out, int direct)
{
    if (in->driver_state == DRV_NEED_REBOOT) {
        relay_put(out, L"需要重启", L"驱动装好了，还差一次重启。", L"电脑",
                  L"重启电脑后回到这里，点「重新检查」。现在不需要再装一遍驱动。", 1);
    } else if (in->driver_state == DRV_INSTALLING) {
        relay_put(out, L"驱动安装中", L"正在安装虚拟麦克风驱动。", L"电脑",
                  direct ? L"安装程序马上会请 Windows 确认权限。装好前不用加入手机组。"
                         : L"安装程序马上会请 Windows 确认权限。装好前不用连接手机。", 1);
    } else if (in->driver_state == DRV_WAIT_UAC) {
        relay_put(out, L"等待 UAC", L"正在等你允许安装驱动。", L"你",
                  L"在 Windows 弹出的权限提示里点「是」。没看到提示时，看看任务栏有没有闪动的盾牌。", 0);
    } else if (in->driver_state == DRV_WRITING) {
        relay_put(out, L"驱动写入中", L"正在写入虚拟麦克风驱动。", L"电脑",
                  L"不用操作。装好后，这里会变成「手机先开始，电脑再连接」。", 1);
    } else if (in->driver_state == DRV_ERROR) {
        relay_put(out, L"驱动错误", L"虚拟麦克风驱动没有正常工作。", L"电脑",
                  L"无法确定具体原因。在右侧重新安装一次；仍然失败，就到「排查」里复制日志。", 1);
    } else if (in->driver_state == DRV_UNKNOWN) {
        relay_put(out, L"输出未就绪 · 状态未知", L"还无法确认驱动状态。", L"电脑",
                  L"先在右侧「输出与监听」点「重新检查」；仍然无法确认，就到「排查」里看细节。", 1);
    } else {
        relay_put(out, L"输出未就绪", L"还差驱动，声音才有地方去。", L"电脑",
                  direct ? L"先在右侧「输出与监听」里安装 WO Mic 驱动。装好后，再加入手机组。"
                         : L"先在右侧「输出与监听」里安装 WO Mic 驱动。装好后，再连接手机。", 1);
    }
}

/* 已连接/已加入但没有当前媒体：区分“从未收到”和“曾有历史帧、现在断流”。 */
static void relay_no_current_media(const UiStateInput *in, UiRelayView *out, int direct)
{
    if (in->frames > 0) {
        relay_put(out,
                  direct ? L"已加入 · 没有声音" : L"已连接 · 没有声音",
                  direct ? L"已加入，但现在没有收到声音。" : L"电脑连着手机，但现在没有收到声音。",
                  L"手机",
                  direct ? L"手机可能停止了发送或暂时断流；看「来自手机」有没有读数，必要时重新加入。"
                         : L"手机可能停止了发送或暂时断流；看「来自手机」有没有读数，必要时重新连接。",
                  0);
        return;
    }
    if (direct) {
        relay_put(out, L"已加入 · 等待音频", L"已加入，等待音频。", L"手机",
                  L"确认手机已点「开始采集」并在无线直连发射，再看「来自手机」有没有读数。", 0);
    } else {
        relay_put(out, L"已连接 · 尚无媒体", L"电脑连上手机了，还没收到声音。", L"手机",
                  L"确认已经点了「开始采集」，再对着手机说话。等几秒，看「来自手机」有没有读数。", 0);
    }
}

/* 本地静音与正在接收：直连/非直连共用，只在标签和“接收 vs 写入”结论上参数化。 */
static void relay_media_state(const UiStateInput *in, UiRelayView *out, int direct,
                              int media_live, int writing)
{
    if (in->mute) {
        if (media_live) {
            relay_put(out, L"正在接收 · 输出已静音", L"手机还在发送，电脑的输出被静音了。", L"电脑",
                      L"取消「本地静音」后，会议软件才会重新收到声音。手机那边不用动。", 1);
        } else if (in->frames == 0) {
            relay_put(out, direct ? L"已加入 · 输出已静音" : L"已连接 · 输出已静音",
                      L"电脑的输出已静音，手机还没送来声音。", L"电脑",
                      L"取消「本地静音」后，手机开始发送时声音才会写入虚拟麦克风。", 1);
        } else {
            relay_put(out, direct ? L"已加入 · 输出已静音" : L"已连接 · 输出已静音",
                      L"电脑的输出已静音，现在没有收到手机的声音。", L"电脑",
                      L"取消「本地静音」后，等手机重新送来声音，才会写入虚拟麦克风。", 1);
        }
        return;
    }
    if (media_live) {
        if (writing) {
            relay_put(out, L"正在接收",
                      direct ? L"正在接收声音。" : L"声音正在写入虚拟麦克风。", L"电脑",
                      L"去会议或录音软件里，把麦克风选成「WO Mic」。听到你的声音，就算成了。", 1);
        } else {
            relay_put(out, L"正在接收", L"正在接收声音，但还没有写入虚拟麦克风。", L"电脑",
                      L"先检查右侧「输出与监听」和驱动状态；手机的声音已经到达电脑。", 1);
        }
        return;
    }
    relay_no_current_media(in, out, direct);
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

    if (st == UI_MAIN_RECONNECTING) {
        int secs = 0;
        wcscpy(out->tag, L"自动重连");
        wcscpy(out->title, L"连接断了，正在自动重连。");
        wcscpy(out->turn, L"电脑");
        out->neutral = 1;
        if (in->reconnect_remaining_ms > 0)
            secs = (in->reconnect_remaining_ms + 999) / 1000;
        if (in->reconnect_trying)
            swprintf(out->next, 256,
                     L"第 %d 次，共 %d 次。正在尝试…也可以取消，改用手动连接。",
                     in->reconnect_attempt > 0 ? in->reconnect_attempt : 1,
                     in->reconnect_total > 0 ? in->reconnect_total : 3);
        else if (secs > 0)
            swprintf(out->next, 256,
                     L"第 %d 次，共 %d 次。约 %d 秒后重试。也可以取消，改用手动连接。",
                     in->reconnect_attempt > 0 ? in->reconnect_attempt : 1,
                     in->reconnect_total > 0 ? in->reconnect_total : 3, secs);
        else
            swprintf(out->next, 256,
                     L"第 %d 次，共 %d 次。马上重试。也可以取消，改用手动连接。",
                     in->reconnect_attempt > 0 ? in->reconnect_attempt : 1,
                     in->reconnect_total > 0 ? in->reconnect_total : 3);
        return;
    }

    if (in->transport == TRANSPORT_MODE_DIRECT) {
        if (st == UI_MAIN_ERROR) {
            if (relay_specific_error(in, out)) return;
            wcscpy(out->tag, L"需要处理");
            wcscpy(out->title, L"没有加入手机组。");
            wcscpy(out->turn, L"你");
            wcscpy(out->next, L"核对手机上显示的组名、口令和网卡，再点「重新加入」。");
            out->neutral = 0;
            return;
        }
        if (st == UI_MAIN_CONNECTING) {
            wcscpy(out->tag, L"正在加入");
            wcscpy(out->title, L"正在加入手机直连组…");
            wcscpy(out->turn, L"电脑");
            wcscpy(out->next, L"正在用所选无线网卡加入；保持手机停在无线直连等待画面。");
            return;
        }
        if (st == UI_MAIN_CONNECTED_NO_MEDIA) {
            relay_no_current_media(in, out, 1);
            return;
        }
        if (st == UI_MAIN_LOCAL_MUTED || st == UI_MAIN_RECEIVING) {
            relay_media_state(in, out, 1, ui_media_live(in), ui_inject_live(in));
            return;
        }
        if (st == UI_MAIN_DRIVER_NOT_READY) {
            relay_driver_not_ready(in, out, 1);
            return;
        }
        relay_put(out, L"等手机先开始", L"手机先开始，电脑再连接。", L"手机",
                  L"点「开始采集」并选无线直连，建立网络；再把组名和口令填到左侧，加入手机组。", 0);
        return;
    }

    if (st == UI_MAIN_ERROR) {
        if (relay_specific_error(in, out)) return;
        wcscpy(out->tag, L"需要处理");
        wcscpy(out->title, L"没有连上手机。");
        wcscpy(out->turn, L"你");
        if (in->transport == TRANSPORT_MODE_BLUETOOTH)
            wcscpy(out->next, L"先在系统设置里确认蓝牙已打开并与手机配对，再点「重新连接」。");
        else if (in->transport == TRANSPORT_MODE_USB)
            wcscpy(out->next, L"在手机上确认 USB 调试已打开并允许了这台电脑，然后点「重新连接」。");
        else
            wcscpy(out->next, L"确认手机还在等待连接，核对左侧手机地址后点「重新连接」。");
        out->neutral = 0;
        return;
    }
    if (st == UI_MAIN_CONNECTING) {
        wcscpy(out->tag, L"正在连接");
        wcscpy(out->turn, L"电脑");
        if (in->transport == TRANSPORT_MODE_BLUETOOTH) {
            wcscpy(out->title, L"正在连接蓝牙手机…");
            wcscpy(out->next, L"正在联系蓝牙手机。先在系统里确认蓝牙已打开、设备已配对。");
        } else if (in->transport == TRANSPORT_MODE_USB) {
            wcscpy(out->title, L"正在通过 USB 找手机…");
            wcscpy(out->next, L"正在通过 ADB 找到手机。手机上应该已允许 USB 调试。");
        } else {
            wcscpy(out->title, L"正在找手机…");
            wcscpy(out->next, L"正在联系手机。手机上应该显示「等待电脑连接」。");
        }
        return;
    }
    if (st == UI_MAIN_CONNECTED_NO_MEDIA) {
        relay_no_current_media(in, out, 0);
        return;
    }
    if (st == UI_MAIN_LOCAL_MUTED || st == UI_MAIN_RECEIVING) {
        relay_media_state(in, out, 0, ui_media_live(in), ui_inject_live(in));
        return;
    }
    if (st == UI_MAIN_DRIVER_NOT_READY) {
        relay_driver_not_ready(in, out, 0);
        return;
    }

    /* UI_MAIN_IDLE */
    out->neutral = 0;
    if (in->transport == TRANSPORT_MODE_BLUETOOTH) {
        wcscpy(out->tag, L"等手机先开始");
        wcscpy(out->title, L"手机先开始，电脑再连接。");
        wcscpy(out->turn, L"手机");
        wcscpy(out->next, L"点「开始采集」并选蓝牙；确认两台设备已在系统里配对，再从左侧选择手机连接。");
        return;
    }
    if (in->transport == TRANSPORT_MODE_USB) {
        wcscpy(out->tag, L"等手机先开始");
        wcscpy(out->title, L"手机先开始，电脑再连接。");
        wcscpy(out->turn, L"手机");
        wcscpy(out->next, L"打开 USB 调试并授权这台电脑，点「开始采集」；电脑会自动找到它。");
        return;
    }
    wcscpy(out->tag, L"等手机先开始");
    wcscpy(out->title, L"手机先开始，电脑再连接。");
    wcscpy(out->turn, L"手机");
    wcscpy(out->next, L"点「开始采集」并选 Wi-Fi；把手机显示的地址填到左侧，然后连接。");
}

void ui_primary_view_full(const UiStateInput *in, const UiWifiValidation *wifi,
                          const UiDirectValidation *direct,
                          const UiBluetoothView *bt, const UiUsbView *usb,
                          UiPrimaryView *out)
{
    int err_state;
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->focus_field = UI_FIELD_NONE;
    out->direct_focus_field = UI_DIRECT_FIELD_NONE;
    if (!in) return;

    if (in->reconnect_active) {
        out->action = UI_ACT_CANCEL;
        wcscpy(out->label, L"取消自动重连");
        wcscpy(out->helper, L"正在自动重连；取消后要手动连接。");
        out->enabled = 1;
        return;
    }

    if (in->transport == TRANSPORT_MODE_DIRECT) {
        if (in->running && in->direct_phase != MIC_JOIN_SESSION_ERROR) {
            if (in->direct_phase == MIC_JOIN_SESSION_JOINING) {
                out->action = UI_ACT_CANCEL;
                wcscpy(out->label, L"取消加入");
                wcscpy(out->helper, L"正在加入手机直连组…输入先锁着。");
                out->enabled = 1;
                return;
            }
            if (in->engine_state != ST_ERROR) {
                out->action = UI_ACT_DISCONNECT;
                wcscpy(out->label, L"断开连接");
                wcscpy(out->helper, L"已加入手机组；输入已锁定。断开后可以改组名、口令或换网卡。");
                out->enabled = 1;
                return;
            }
        }

        err_state = in->has_error || in->direct_phase == MIC_JOIN_SESSION_ERROR
                    || (in->running && in->engine_state == ST_ERROR);
        out->action = err_state ? UI_ACT_RETRY : UI_ACT_CONNECT;
        wcscpy(out->label, err_state ? L"重新加入" : ui_method_action(in->transport));

        if (in->driver_state != DRV_READY) {
            wcscpy(out->guard, ui_driver_guard(in->driver_state));
            out->blocked = 1;
            return;
        }
        if (!direct) {
            wcscpy(out->guard, L"先填好手机显示的组名、口令并选择无线网卡。");
            out->blocked = 1;
            return;
        }
        if (!direct->ok) {
            UiDirectField bad = direct->first_bad == UI_DIRECT_FIELD_NONE
                                ? UI_DIRECT_FIELD_SSID : direct->first_bad;
            const wchar_t *e = L"";
            if (bad == UI_DIRECT_FIELD_SSID) e = direct->ssid_error;
            else if (bad == UI_DIRECT_FIELD_PASS) e = direct->pass_error;
            else e = direct->adapter_error;
            if (bad == UI_DIRECT_FIELD_SSID) swprintf(out->guard, 256, L"组名要改对：%ls", e);
            else if (bad == UI_DIRECT_FIELD_PASS) swprintf(out->guard, 256, L"口令要改对：%ls", e);
            else swprintf(out->guard, 256, L"%ls", e[0] ? e : L"先选一块可用来加入的无线网卡。");
            out->direct_focus_field = bad;
            out->blocked = 1;
            return;
        }
        out->enabled = 1;
        return;
    }

    if (in->running && in->engine_state != ST_ERROR) {
        if (in->engine_state == ST_STREAMING) {
            out->action = UI_ACT_DISCONNECT;
            wcscpy(out->label, L"断开连接");
            wcscpy(out->helper, L"输入已锁定。断开后可以修改或换方式。");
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

    if (!ui_driver_can_connect(in->driver_state)) {
        wcscpy(out->guard, ui_driver_guard(in->driver_state));
        out->blocked = 1;
        return;
    }
    if (in->transport == TRANSPORT_MODE_BLUETOOTH) {
        if (!bt || !bt->ready) {
            const wchar_t *g = (bt && bt->guard[0]) ? bt->guard
                                                    : L"先检查并选择一台已配对的蓝牙手机。";
            wcsncpy(out->guard, g, 255);
            out->guard[255] = 0;
            if (bt && bt->focus_manual) out->focus_field = UI_FIELD_BT_MANUAL;
            out->blocked = 1;
            return;
        }
        out->enabled = 1;
        return;
    }
    if (in->transport == TRANSPORT_MODE_USB) {
        if (!usb || !usb->ready) {
            const wchar_t *g = (usb && usb->guard[0]) ? usb->guard : L"先检查 USB 手机。";
            wcsncpy(out->guard, g, 255);
            out->guard[255] = 0;
            if (usb && usb->state == UI_USB_MULTI) out->focus_field = UI_FIELD_USB_DEVICE;
            out->blocked = 1;
            return;
        }
        out->enabled = 1;
        return;
    }
    if (in->transport != TRANSPORT_MODE_WIFI) {
        swprintf(out->guard, 256, L"「%ls」的接入界面将在后续步骤提供。", ui_method_label(in->transport));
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

void ui_primary_view(const UiStateInput *in, const UiWifiValidation *wifi,
                     const UiDirectValidation *direct, UiPrimaryView *out)
{
    ui_primary_view_full(in, wifi, direct, NULL, NULL, out);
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
    int silence, clip, sig_ok, receiving;
    double raw;
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!in) return;
    st = ui_main_state(in);
    receiving = ui_media_live(in);
    /* 驱动掉线时接力句/输出必须说「驱动未就绪」，但主表读的是手机送来的
     * 信号（本地静音前）；仍要显示真实到达的读数，不能倒退回「无信号」。 */
    out->live = (st == UI_MAIN_RECEIVING
                 || (st == UI_MAIN_LOCAL_MUTED && receiving)
                 || (st == UI_MAIN_DRIVER_NOT_READY && receiving));
    out->can_mute = (st == UI_MAIN_RECEIVING || st == UI_MAIN_LOCAL_MUTED
                     || st == UI_MAIN_CONNECTED_NO_MEDIA
                     || (st == UI_MAIN_DRIVER_NOT_READY && receiving));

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
        if (st == UI_MAIN_LOCAL_MUTED) {
            if (in->frames == 0)
                wcscpy(out->note, L"输出已静音；手机还没送来声音，主表暂时没有读数。");
            else
                wcscpy(out->note, L"输出已静音；现在没有收到手机的声音，主表暂时没有读数。");
            out->note_strong = 1;
        } else if (st == UI_MAIN_RECONNECTING)
            wcscpy(out->note, L"自动重连进行中；接上并收到声音后，这里才会有读数。");
        else if (st == UI_MAIN_CONNECTED_NO_MEDIA)
            wcscpy(out->note, in->frames > 0
                   ? L"控制连接还在，但最近没有新声音；先看「来自手机」有没有读数。"
                   : L"控制连接已好，声音还没到。先看「来自手机」有没有读数。");
        else if (st == UI_MAIN_CONNECTING || st == UI_MAIN_ERROR)
            wcscpy(out->note, L"还没有声音进来。连上并开始接收后，这里才会有读数。");
        else if (st == UI_MAIN_DRIVER_NOT_READY)
            wcscpy(out->note, L"输出还没准备好；主表要等连接并收到声音后才有读数。");
        else
            wcscpy(out->note, L"连接并收到声音后，这里才会有读数。");
        return;
    }
    if (st == UI_MAIN_DRIVER_NOT_READY) {
        wcscpy(out->note, L"主表仍在读；驱动未就绪，声音还没有写入虚拟麦克风。");
        out->note_strong = 1;
    } else if (in->mute) {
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
    int streaming, error, media_live;
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!in) return;

    if (in->reconnect_active) {
        out->state = UI_OUT_WAITING_CONNECT;
        wcscpy(out->label, L"等待连接");
        wcscpy(out->note, L"自动重连进行中；接上并收到声音后才会开始写入。");
        return;
    }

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

    media_live = ui_media_live(in);
    if (in->mute) {
        out->state = UI_OUT_MUTED;
        wcscpy(out->label, L"输出已静音");
        if (media_live) {
            wcscpy(out->note, L"本地静音只截断输出，手机仍在发送。");
        } else if (in->frames == 0) {
            wcscpy(out->note, L"本地静音已开启：只截断输出；手机送来声音时不会写入虚拟麦克风。");
        } else {
            wcscpy(out->note, L"本地静音已开启：只截断输出；现在没有收到手机的声音，不会写入虚拟麦克风。");
        }
        return;
    }
    if (!media_live) {
        out->state = UI_OUT_WAITING_MEDIA;
        if (in->frames == 0) {
            wcscpy(out->label, L"等待手机送来声音");
            wcscpy(out->note, L"控制连接已好；等手机送来第一帧声音。");
        } else {
            wcscpy(out->label, L"没有收到声音");
            wcscpy(out->note, L"控制连接还在，但已经有一会儿没有收到新声音；手机可能停止发送或断流。");
        }
        return;
    }
    if (ui_inject_live(in)) {
        out->state = UI_OUT_WRITING;
        wcscpy(out->label, L"正在写入");
        wcscpy(out->note, L"声音正在写入虚拟麦克风。");
    } else if (in->injected > 0 && in->device_ready
               && ui_driver_can_connect(in->driver_state)) {
        out->state = UI_OUT_NONE;
        wcscpy(out->label, L"没有输出");
        wcscpy(out->note, L"已经收到声音，但最近没有写入虚拟麦克风；先检查驱动状态。");
    } else {
        out->state = UI_OUT_NONE;
        wcscpy(out->label, L"没有输出");
        wcscpy(out->note, L"已经收到声音，但还没有写入虚拟麦克风；先检查驱动状态。");
    }
}

static int clamp_int(int v, int lo, int hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

/* 监听处理效果的真实口径：
 *  - 只有监听正在播放（active）且模块可用，才可能写「正在处理」；
 *  - 正在切换到另一个模块时写「正在切换」，不说已生效；
 *  - 模块缺失/初始化失败时明确写「当前原声」，不把选项冒充已生效。 */
static void monitor_effect_text(const MonitorStatus *mon, wchar_t *out, int cap)
{
    int delay = clamp_int(mon->delay_ms, 10, 400);
    int selected = mon->suppression ? (mon->module == 1 ? 2 : 1) : 0;
    if (!out || cap <= 0) return;

    if (selected == 0) {
        wcsncpy(out, L"原声（未加处理）", cap - 1);
        out[cap - 1] = 0;
        return;
    }
    if (selected == 1) {
        if (!mon->ring_available)
            swprintf(out, cap, L"Ring Out 不可用，当前原声");
        else if (!mon->wanted)
            swprintf(out, cap, L"Ring Out · 打开监听后生效");
        else if (!mon->active)
            swprintf(out, cap, L"Ring Out · 等待监听开始");
        else if (mon->switching)
            swprintf(out, cap, L"正在切换到 Ring Out…");
        else
            swprintf(out, cap, L"Ring Out 正在处理 · 陷波 %d 个", mon->filters);
        return;
    }
    if (!mon->aec_available)
        swprintf(out, cap, L"SpeexDSP AEC（实验）不可用，当前原声");
    else if (!mon->wanted)
        swprintf(out, cap, L"SpeexDSP AEC（实验）· 打开监听后生效 · 延迟 %d ms", delay);
    else if (!mon->active)
        swprintf(out, cap, L"SpeexDSP AEC（实验）· 等待监听开始 · 延迟 %d ms", delay);
    else if (mon->switching)
        swprintf(out, cap, L"正在切换到 SpeexDSP AEC（实验）…");
    else
        swprintf(out, cap, L"SpeexDSP AEC（实验）正在处理 · 延迟 %d ms", delay);
}

static void monitor_device_text(const MonitorStatus *mon, wchar_t *out, int cap)
{
    const wchar_t *name;
    if (!out || cap <= 0) return;
    if (mon->issue == MON_ISSUE_NO_DEVICE) {
        wcsncpy(out, L"未发现播放设备", cap - 1);
        out[cap - 1] = 0;
        return;
    }
    if (!mon->selected_id[0]) {
        if (mon->active && mon->device[0])
            swprintf(out, cap, L"跟随系统默认 · %ls", mon->device);
        else
            swprintf(out, cap, L"跟随系统默认");
        return;
    }
    if (mon->selected_name[0])
        name = mon->selected_name;
    else if (mon->active && mon->device[0])
        name = mon->device;
    else
        name = L"所选输出设备";
    if (mon->issue == MON_ISSUE_DEVICE_MISSING)
        swprintf(out, cap, L"%ls（不可用）", name);
    else
        swprintf(out, cap, L"%ls", name);
}

void ui_monitor_view(const UiStateInput *in, const MonitorStatus *mon, UiMonitorView *out)
{
    MonitorStatus zero;
    int mute_blocked;
    int on, active;
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!mon) {
        memset(&zero, 0, sizeof(zero));
        zero.volume = 70;
        zero.delay_ms = 100;
        mon = &zero;
    }

    on = mon->wanted != 0;
    active = on && mon->active != 0;
    mute_blocked = in && in->mute && in->running && in->engine_state == ST_STREAMING;

    out->on = on;
    out->active = active;
    out->muted = mute_blocked;
    out->issue = mon->issue;
    swprintf(out->volume, 32, L"%d%%", clamp_int(mon->volume, 0, 100));
    monitor_device_text(mon, out->device, 360);
    monitor_effect_text(mon, out->effect, 256);
    if (mute_blocked)
        wcscpy(out->mute_note, L"本地静音也会拦住本机监听；取消本地静音后才会再听到声音。");

    if (mon->issue != MON_ISSUE_NONE) {
        /* 输出不可用优先于「开着/关着」：给出可读原因和下一步。 */
        out->state = UI_MON_UNAVAILABLE;
        out->warning = 1;
        wcscpy(out->badge, on ? L"开 · 无输出" : L"不可用");
        switch (mon->issue) {
        case MON_ISSUE_NO_DEVICE:
            wcscpy(out->note, L"没有可用的播放设备。接上耳机或扬声器；监听保持开启时会自动重试。");
            break;
        case MON_ISSUE_DEVICE_MISSING:
            wcscpy(out->note, L"所选输出设备当前不可用，不会改用其他扬声器。重新接上它，或在「输出设备」里改选。");
            break;
        case MON_ISSUE_DEVICE_LOST:
            wcscpy(out->note, L"播放设备断开了，监听已暂停。检查耳机或扬声器连接；保持监听开启会自动重试当前设备。");
            break;
        case MON_ISSUE_INIT_FAILED:
            wcscpy(out->note, L"监听初始化失败，暂时打不开输出设备。重新打开 MicLink；仍失败时检查 Windows 音频服务。");
            break;
        default:
            wcscpy(out->note, L"监听暂时没有输出。重新打开监听；仍失败时检查系统音频设备。");
            break;
        }
        return;
    }

    if (!on) {
        out->state = UI_MON_OFF;
        wcscpy(out->badge, L"关");
        wcscpy(out->note, L"独立旁路，默认关闭；启动时不会自动开启。");
        return;
    }
    if (!active) {
        out->state = UI_MON_OPENING;
        wcscpy(out->badge, L"开 · 启动中");
        wcscpy(out->note, L"正在打开输出设备；就绪后才会播放。");
        return;
    }
    if (mute_blocked) {
        out->state = UI_MON_MUTED;
        out->warning = 1;
        wcscpy(out->badge, L"开 · 静音拦截");
    } else {
        out->state = UI_MON_PLAYING;
        wcscpy(out->badge, L"开");
    }
    wcscpy(out->note, L"只处理你听到的监听副本，不写回虚拟麦克风，也不代表虚拟麦克风输出成功。");
}

/* 就地错误：按当前方式说明事实、可能原因与一个最可能的下一步。
 * 原始错误码 / 系统返回码只经日志进入「排查」，不在这里出现。 */
void ui_error_view(const UiStateInput *in, UiErrorView *out)
{
    int t;
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (in) {
        switch (in->error_kind) {
        case UI_ERR_RECONNECT_EXHAUSTED:
            wcscpy(out->fact, L"自动重连没有成功。");
            wcscpy(out->cause, L"连续 3 次尝试都没有接上手机，已经停止自动重试。");
            wcscpy(out->next, L"确认手机仍在等待画面，再点「重新连接」手动重试。");
            return;
        case UI_ERR_RECONNECT_CANCELED:
            wcscpy(out->fact, L"已取消自动重连。");
            wcscpy(out->cause, L"你取消了自动重试，连接保持断开。");
            wcscpy(out->next, L"点「重新连接」可以手动再试。");
            return;
        case UI_ERR_RECONNECT_DISABLED:
            wcscpy(out->fact, L"已关闭自动重连，重试已停止。");
            wcscpy(out->cause, L"自动重试不会在后台继续。");
            wcscpy(out->next, L"点「重新连接」手动再连；需要时再到设置里打开自动重连。");
            return;
        case UI_ERR_STARTUP_FAILED:
            wcscpy(out->fact, L"启动时的一次自动连接没有成功。");
            wcscpy(out->cause, L"启动时只会自动尝试一次，现在已经停止。");
            wcscpy(out->next, L"确认手机在等待、地址正确，再点「重新连接」手动重试。");
            return;
        default:
            break;
        }
    }
    t = in ? in->transport : TRANSPORT_MODE_WIFI;
    if (t == TRANSPORT_MODE_BLUETOOTH) {
        wcscpy(out->fact, L"电脑没有连上蓝牙手机。");
        wcscpy(out->cause, L"可能是蓝牙没打开、手机不再等待，或还没有在系统里配对。");
        wcscpy(out->next, L"先在系统设置里确认蓝牙和配对，再重试。");
    } else if (t == TRANSPORT_MODE_USB) {
        wcscpy(out->fact, L"电脑没有连上 USB 手机。");
        wcscpy(out->cause, L"可能是数据线松了、USB 调试没开，或手机还没授权这台电脑。");
        wcscpy(out->next, L"在手机上确认 USB 调试已打开并允许了这台电脑，然后重试。");
    } else if (t == TRANSPORT_MODE_WIFI) {
        wcscpy(out->fact, L"电脑和手机之间的连接没有建立。");
        wcscpy(out->cause, L"可能是手机还没开始采集，或地址不对。");
        wcscpy(out->next, L"核对后点「重新连接」。");
    } else {
        /* 无线直连有自己的 ui_direct_error_view；这里只作安全的通用回退。 */
        wcscpy(out->fact, L"电脑和手机之间的连接没有建立。");
        wcscpy(out->cause, L"确认手机还在等待，且左侧信息与手机上显示的一致。");
        wcscpy(out->next, L"核对后重试。");
    }
}

static int summary_add(UiSummaryRow *rows, int capacity, int n,
                       const wchar_t *label, const wchar_t *value)
{
    if (n >= capacity) return n;
    set_text(rows[n].label, 32, label);
    set_text(rows[n].value, 160, value);
    return n + 1;
}

/* 只读摘要行：只列当前方式真正用到的字段。
 * Wi-Fi 是地址 / 端口 / 媒体端口 / 采样率·缓冲；蓝牙只列设备或手动地址；
 * USB 只列选中的手机序列号，不出现端口字段。
 * 无线直连的只读摘要仍由 ui_direct_summary 负责（四行独立绘制）。 */
int ui_lock_summary_rows(const UiStateInput *in, const UiWifiValidation *wifi,
                         const UiBluetoothView *bt, const UiUsbView *usb,
                         UiSummaryRow *rows, int capacity)
{
    int n = 0;
    int t;
    if (!in || !rows || capacity <= 0) return 0;
    t = in->transport;
    if (t == TRANSPORT_MODE_WIFI) {
        wchar_t host[256];
        wchar_t num[32];
        wchar_t media[32];
        wchar_t rate[64];
        host[0] = 0;
        if (wifi && wifi->host_utf8[0]) {
            if (!MultiByteToWideChar(CP_UTF8, 0, wifi->host_utf8, -1, host, 256)) host[0] = 0;
        }
        if (!host[0]) wcscpy(host, L"—");
        if (wifi && wifi->port > 0) swprintf(num, 32, L"%d", wifi->port);
        else wcscpy(num, L"—");
        if (wifi && wifi->media_port > 0) swprintf(media, 32, L"%d", wifi->media_port);
        else wcscpy(media, L"自动随机");
        if (wifi && wifi->rate > 0 && wifi->buffer_ms > 0)
            swprintf(rate, 64, L"%d kHz · %d ms", wifi->rate / 1000, wifi->buffer_ms);
        else wcscpy(rate, L"—");
        n = summary_add(rows, capacity, n, L"手机地址", host);
        n = summary_add(rows, capacity, n, L"控制端口", num);
        n = summary_add(rows, capacity, n, L"媒体端口", media);
        n = summary_add(rows, capacity, n, L"采样率 · 缓冲", rate);
        return n;
    }
    if (t == TRANSPORT_MODE_BLUETOOTH) {
        const wchar_t *value = (bt && bt->target[0]) ? bt->target : L"—";
        return summary_add(rows, capacity, n,
                           (bt && bt->manual) ? L"手动蓝牙地址" : L"已配对手机", value);
    }
    if (t == TRANSPORT_MODE_USB) {
        const wchar_t *value = (usb && usb->selected_serial[0]) ? usb->selected_serial : L"—";
        return summary_add(rows, capacity, n, L"USB 手机", value);
    }
    return summary_add(rows, capacity, n, L"连接方式", ui_method_label(t));
}

static void settings_gain_text(int db10, wchar_t *out, int cap)
{
    double db, pct;
    if (db10 < -600) db10 = -600;
    if (db10 > 140) db10 = 140;
    db = (double)db10 / 10.0;
    pct = pow(10.0, db / 20.0) * 100.0;
    if (db10 == 0) swprintf(out, (size_t)cap, L"100%% · 0.0 dB");
    else if (pct < 10.0) swprintf(out, (size_t)cap, L"%.1f%% · %+.1f dB", pct, db);
    else swprintf(out, (size_t)cap, L"%d%% · %+.1f dB", (int)(pct + 0.5), db);
}

void ui_settings_view(const Prefs *prefs, int locked, UiSettingsView *out)
{
    Prefs d;
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!prefs) {
        prefs_defaults(&d);
        prefs = &d;
    }
    set_text(out->remembered_method, 32, ui_method_label(prefs->last_transport));
    switch (prefs->last_transport) {
    case TRANSPORT_MODE_WIFI:
        if (prefs->wifi_host[0]) {
            swprintf(out->remembered_target, 256, L"%ls:%ls", prefs->wifi_host,
                     prefs->wifi_port[0] ? prefs->wifi_port : L"8125");
        } else {
            set_text(out->remembered_target, 256, L"还没有填过");
        }
        break;
    case TRANSPORT_MODE_DIRECT:
        set_text(out->remembered_target, 256,
                 prefs->direct_group[0] ? prefs->direct_group : L"还没有填过");
        break;
    case TRANSPORT_MODE_BLUETOOTH:
        if (prefs->bt_name[0]) set_text(out->remembered_target, 256, prefs->bt_name);
        else if (prefs->bt_addr[0]) set_text(out->remembered_target, 256, prefs->bt_addr);
        else set_text(out->remembered_target, 256, L"还没有填过");
        break;
    case TRANSPORT_MODE_USB:
        set_text(out->remembered_target, 256,
                 prefs->usb_serial[0] ? prefs->usb_serial : L"还没有填过");
        break;
    default:
        set_text(out->remembered_target, 256, L"还没有填过");
        break;
    }
    settings_gain_text(prefs->gain_db10, out->remembered_gain, 64);
    swprintf(out->remembered_volume, 32, L"%d%%", clamp_int(prefs->monitor_volume, 0, 100));
    out->auto_reconnect = prefs->auto_reconnect ? 1 : 0;
    out->auto_connect_start = prefs->auto_connect_start ? 1 : 0;
    out->clear_enabled = locked ? 0 : 1;

    set_text(out->clear_label, 128,
             L"清空已记住的连接方式、地址、设备提示、增益和监听音量");
    set_text(out->clear_guard, 192, locked
             ? L"连接或自动重连进行中；先断开或取消，再清空已记住的内容。"
             : L"");
    set_text(out->memory_note, 384,
             L"只恢复填写，不会自动开始。不会记住：当前是否连接、是否静音、是否监听。");
    set_text(out->pass_note, 384,
             L"无线直连口令只交给 Windows 的无线配置管理，MicLink 不另存明文、不写日志；清空记忆不会删除系统 WLAN 配置。");
    set_text(out->choice1_title, 64, L"会话中断后自动重连");
    set_text(out->choice1_desc, 384,
             L"只在这段会话意外中断时试，最多 3 次，一次比一次多等一会儿，随时可以取消。手动断开或取消之后，它不会自己接回来。");
    set_text(out->choice2_title, 64, L"启动时自动连接上次设备");
    set_text(out->choice2_desc, 384,
             L"只尝试一次。失败后把操作交还给你；就算接上了，也不会自动开启本机监听。");
    set_text(out->startup_title, 64, L"启动的时候");
    set_text(out->startup_note, 384,
             L"打开 MicLink 时只恢复上次的连接方式和填写内容，不会自动打开本机监听。无线直连口令不保存；USB 会记住上次使用的设备提示，但不会自动连接。");
}
