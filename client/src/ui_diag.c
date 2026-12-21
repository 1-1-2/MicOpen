/* ui_diag.c — 「排查」事件记录与复制诊断的纯记录层
 *
 * 不依赖窗口或 GDI；测试只需编译 ui_diag.c 就能验证事件写入、暂停、清空、
 * 快照、复制诊断与口令遮盖。视图（ui_draw.c）仍负责滚动条几何和绘制。
 */
#include "ui_diag.h"
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

/* ---------------------------------------------------------------- 事件环 */
static LogLine g_logs[LOG_LINES];
static int g_head, g_count;
static LogLine g_frozen[LOG_LINES];
static int g_paused, g_frozen_count, g_offset;

/* ---------------------------------------------------------------- 敏感值遮盖 */
static wchar_t g_secrets[UI_DIAG_SECRET_SLOTS][UI_DIAG_SECRET_MAX];
static int g_secret_next;

static int secret_match(const wchar_t *p, int *out_len)
{
    int i, best = 0;
    for (i = 0; i < UI_DIAG_SECRET_SLOTS; i++) {
        int n = (int)wcslen(g_secrets[i]);
        if (n > best && n >= 3 && _wcsnicmp(p, g_secrets[i], (size_t)n) == 0) best = n;
    }
    if (best > 0 && out_len) *out_len = best;
    return best > 0;
}

static int value_prefix_len(const wchar_t *p)
{
    static const wchar_t *prefixes[] = {
        L"passphrase=", L"passphrase:", L"password=", L"password:",
        L"pwd=", L"pwd:", L"pass=", L"pass:",
        L"口令=", L"口令：", L"口令:"
    };
    size_t i;
    for (i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++) {
        size_t n = wcslen(prefixes[i]);
        if (_wcsnicmp(p, prefixes[i], n) == 0) return (int)n;
    }
    return 0;
}

static int is_value_end(wchar_t c)
{
    return c == 0 || c == L' ' || c == L'\t' || c == L'\r' || c == L'\n'
           || c == L';' || c == L',' || c == L'&' || c == L'"' || c == L'\''
           || c == L'<' || c == L'。' || c == L'；' || c == L'，';
}

static void sanitize_put(wchar_t *dst, int cap, int *n, const wchar_t *s)
{
    while (s && *s && *n < cap - 1) dst[(*n)++] = *s++;
}

/* 把已登记的口令、keyMaterial 值以及 password=/passphrase:/口令= 等键值形式
 * 统一替换为 ***。src 与 dst 可以不同，也可以相同（调用方需提供临时缓冲）。 */
static void sanitize_w(const wchar_t *src, wchar_t *dst, int cap)
{
    const wchar_t *p = src ? src : L"";
    int n = 0, slen = 0, plen;
    if (!dst || cap <= 0) return;
    dst[0] = 0;
    while (*p && n < cap - 1) {
        if (secret_match(p, &slen)) {
            sanitize_put(dst, cap, &n, L"***");
            p += slen;
            continue;
        }
        if (_wcsnicmp(p, L"<keyMaterial>", 13) == 0) {
            sanitize_put(dst, cap, &n, L"<keyMaterial>***");
            p += 13;
            while (*p && *p != L'<') p++;
            continue;
        }
        plen = value_prefix_len(p);
        if (plen > 0) {
            int k;
            for (k = 0; k < plen && n < cap - 1; k++) dst[n++] = p[k];
            sanitize_put(dst, cap, &n, L"***");
            p += plen;
            while (*p == L' ' || *p == L'\t') {
                if (n < cap - 1) dst[n++] = *p;
                p++;
            }
            while (*p && !is_value_end(*p)) p++;
            continue;
        }
        dst[n++] = *p++;
    }
    dst[n] = 0;
}

static void utf8_to_w(const char *s, wchar_t *out, int cap);
static void w_to_utf8(const wchar_t *s, char *out, int cap);

static void scrub_stored_logs(void)
{
    wchar_t wide[UI_DIAG_TEXT_W], safe[UI_DIAG_TEXT_W];
    char utf8[LOG_LEN];
    int i;
    for (i = 0; i < LOG_LINES; i++) {
        if (g_logs[i].text[0]) {
            utf8_to_w(g_logs[i].text, wide, UI_DIAG_TEXT_W);
            sanitize_w(wide, safe, UI_DIAG_TEXT_W);
            w_to_utf8(safe, utf8, LOG_LEN);
            memcpy(g_logs[i].text, utf8, sizeof(g_logs[i].text));
            g_logs[i].text[LOG_LEN - 1] = 0;
        }
        if (g_frozen[i].text[0]) {
            utf8_to_w(g_frozen[i].text, wide, UI_DIAG_TEXT_W);
            sanitize_w(wide, safe, UI_DIAG_TEXT_W);
            w_to_utf8(safe, utf8, LOG_LEN);
            memcpy(g_frozen[i].text, utf8, sizeof(g_frozen[i].text));
            g_frozen[i].text[LOG_LEN - 1] = 0;
        }
    }
}

void ui_log_add_secret_w(const wchar_t *secret)
{
    int i, n;
    if (!secret) return;
    n = (int)wcslen(secret);
    if (n < 3) return;
    if (n >= UI_DIAG_SECRET_MAX) n = UI_DIAG_SECRET_MAX - 1;
    for (i = 0; i < UI_DIAG_SECRET_SLOTS; i++) {
        if (g_secrets[i][0] && wcsncmp(g_secrets[i], secret, (size_t)n) == 0
            && g_secrets[i][n] == 0)
            return;
    }
    wcsncpy(g_secrets[g_secret_next], secret, (size_t)n);
    g_secrets[g_secret_next][n] = 0;
    g_secret_next = (g_secret_next + 1) % UI_DIAG_SECRET_SLOTS;
    scrub_stored_logs();
}

void ui_log_add_secret_utf8(const char *secret)
{
    wchar_t wide[UI_DIAG_SECRET_MAX];
    if (!secret || !secret[0]) return;
    utf8_to_w(secret, wide, UI_DIAG_SECRET_MAX);
    if (wide[0]) ui_log_add_secret_w(wide);
}

static const LogLine *live_get(int i)
{
    if (i < 0 || i >= g_count) return NULL;
    return &g_logs[(g_head - 1 - i + LOG_LINES * 2) % LOG_LINES];
}

const wchar_t *ui_log_level_label(int kind)
{
    switch (kind) {
    case 1: return L"ERROR";
    case 2: return L"OK";
    case 3: return L"WARN";
    default: return L"INFO";
    }
}

void ui_log_add(const char *s, int kind)
{
    LogLine *L = &g_logs[g_head];
    wchar_t wide[UI_DIAG_TEXT_W], safe[UI_DIAG_TEXT_W];
    char utf8[LOG_LEN];
    if (!s) s = "";
    utf8_to_w(s, wide, UI_DIAG_TEXT_W);
    sanitize_w(wide, safe, UI_DIAG_TEXT_W);
    w_to_utf8(safe, utf8, LOG_LEN);
    strncpy(L->text, utf8, LOG_LEN - 1);
    L->text[LOG_LEN - 1] = 0;
    {
        SYSTEMTIME st;
        GetLocalTime(&st);
        swprintf(L->ts, 16, L"%02u:%02u:%02u.%03u",
                 st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    }
    L->kind = kind;
    g_head = (g_head + 1) % LOG_LINES;
    if (g_count < LOG_LINES) g_count++;
    if (!g_paused && g_offset > 0) g_offset++;
}

int ui_log_count(void) { return g_paused ? g_frozen_count : g_count; }

const LogLine *ui_log_get(int i)
{
    if (i < 0 || i >= ui_log_count()) return NULL;
    if (g_paused) return &g_frozen[i];
    return live_get(i);
}

void ui_log_clear(void)
{
    ZeroMemory(g_logs, sizeof(g_logs));
    ZeroMemory(g_frozen, sizeof(g_frozen));
    g_head = g_count = g_frozen_count = g_offset = 0;
}

void ui_log_toggle_pause(void)
{
    if (!g_paused) {
        int i;
        g_frozen_count = g_count;
        for (i = 0; i < g_count; i++) g_frozen[i] = *live_get(i);
        g_paused = 1;
    } else {
        g_paused = 0;
    }
    g_offset = 0;
}

int ui_log_paused(void) { return g_paused; }
int ui_log_offset(void) { return g_offset; }
void ui_log_set_offset(int offset) { g_offset = offset < 0 ? 0 : offset; }

void ui_diag_scroll(int lines, int visible_rows)
{
    int max = ui_log_count() - (visible_rows > 0 ? visible_rows : 1);
    if (max < 0) max = 0;
    g_offset += lines;
    if (g_offset > max) g_offset = max;
    if (g_offset < 0) g_offset = 0;
}

/* ---------------------------------------------------------------- 复制文本 */
static void append_w(wchar_t *out, size_t cap, size_t *used, const wchar_t *s)
{
    size_t n;
    if (!out || cap == 0 || !s) return;
    n = wcslen(s);
    if (*used + n >= cap) {
        size_t room;
        if (*used + 1 >= cap) return;
        room = cap - 1 - *used;
        wmemcpy(out + *used, s, room);
        *used += room;
        out[*used] = 0;
        return;
    }
    wmemcpy(out + *used, s, n);
    *used += n;
    out[*used] = 0;
}

static void utf8_to_w(const char *s, wchar_t *out, int cap)
{
    if (!out || cap <= 0) return;
    out[0] = 0;
    if (!s) return;
    if (MultiByteToWideChar(CP_UTF8, 0, s, -1, out, cap) <= 0) out[0] = 0;
    out[cap - 1] = 0;
}

static void w_to_utf8(const wchar_t *s, char *out, int cap)
{
    if (!out || cap <= 0) return;
    out[0] = 0;
    if (!s) return;
    if (WideCharToMultiByte(CP_UTF8, 0, s, -1, out, cap, NULL, NULL) > 0) {
        out[cap - 1] = 0;
        return;
    }
    /* Too long for the fixed buffer: keep the longest whole-character prefix.
     * Never cut through a multi-byte UTF-8 sequence (which showed up as a lone
     * replacement glyph at the end of diagnostics) and never blank the line. */
    {
        int n = (int)wcslen(s), k;
        for (k = n; k > 0; k--) {
            int bytes = WideCharToMultiByte(CP_UTF8, 0, s, k, NULL, 0, NULL, NULL);
            if (bytes > 0 && bytes < cap) {
                int written = WideCharToMultiByte(CP_UTF8, 0, s, k, out, cap, NULL, NULL);
                if (written > 0) { out[written] = 0; return; }
            }
        }
    }
    out[0] = 0;
}

int ui_log_format_snapshot(wchar_t *out, size_t cap)
{
    size_t used = 0;
    int i, n = ui_log_count();
    wchar_t msg[UI_DIAG_TEXT_W], safe[UI_DIAG_TEXT_W];
    if (!out || cap == 0) return 0;
    out[0] = 0;
    for (i = n - 1; i >= 0; i--) {
        const LogLine *L = ui_log_get(i);
        if (!L) continue;
        utf8_to_w(L->text, msg, UI_DIAG_TEXT_W);
        sanitize_w(msg, safe, UI_DIAG_TEXT_W);
        append_w(out, cap, &used, L->ts);
        append_w(out, cap, &used, L" ");
        append_w(out, cap, &used, ui_log_level_label(L->kind));
        append_w(out, cap, &used, L" ");
        append_w(out, cap, &used, safe);
        append_w(out, cap, &used, L"\r\n");
    }
    return n;
}

static void append_field(wchar_t *out, size_t cap, size_t *used,
                         const wchar_t *label, const wchar_t *value, const wchar_t *empty)
{
    wchar_t safe[UI_DIAG_TEXT_W];
    const wchar_t *v = (value && value[0]) ? value : ((empty && empty[0]) ? empty : L"—");
    sanitize_w(v, safe, UI_DIAG_TEXT_W);
    append_w(out, cap, used, label);
    append_w(out, cap, used, safe);
    append_w(out, cap, used, L"\r\n");
}

int ui_diag_format(const UiDiagScene *scene, wchar_t *out, size_t cap)
{
    size_t used = 0;
    const UiDiagScene *sc = scene;
    UiDiagScene empty_scene;
    wchar_t state[512];
    wchar_t msg[UI_DIAG_TEXT_W], safe[UI_DIAG_TEXT_W];
    int i, attached, live, start;

    if (!sc) {
        ZeroMemory(&empty_scene, sizeof(empty_scene));
        sc = &empty_scene;
    }
    if (!out || cap == 0) return 0;
    out[0] = 0;

    append_w(out, cap, &used, L"MicLink Open · 诊断摘要\r\n");
    append_field(out, cap, &used, L"生成时间：", sc->now, L"—");
    append_field(out, cap, &used, L"版本：", sc->version, L"—");
    append_field(out, cap, &used, L"连接方式：", sc->method, L"—");
    if (sc->state_tag[0] && sc->title[0])
        swprintf(state, 512, L"%ls · %ls", sc->state_tag, sc->title);
    else if (sc->title[0])
        swprintf(state, 512, L"%ls", sc->title);
    else if (sc->state_tag[0])
        swprintf(state, 512, L"%ls", sc->state_tag);
    else
        state[0] = 0;
    append_field(out, cap, &used, L"当前状态：", state, L"—");
    append_field(out, cap, &used, L"下一步：", sc->next, L"—");
    append_field(out, cap, &used, L"驱动：", sc->driver, L"—");
    append_field(out, cap, &used, L"本地增益：", sc->gain, L"—");
    append_field(out, cap, &used, L"本地静音：", sc->mute, L"关");
    append_field(out, cap, &used, L"本机监听：", sc->monitor, L"关");
    append_field(out, cap, &used, L"当前错误：", sc->error, L"无");
    if (sc->error_raw[0])
        append_field(out, cap, &used, L"原始信息：", sc->error_raw, L"无");
    append_w(out, cap, &used, L"\r\n");

    live = g_count;
    attached = live < UI_DIAG_RECENT_MAX ? live : UI_DIAG_RECENT_MAX;
    if (attached <= 0) {
        append_w(out, cap, &used, L"最近事件：还没有事件。\r\n");
        return 0;
    }
    {
        wchar_t head[160];
        swprintf(head, 160, L"最近事件（最新在前，共 %d 条，最多 %d 条）：\r\n",
                 attached, UI_DIAG_RECENT_MAX);
        append_w(out, cap, &used, head);
    }
    start = 0;  /* live_get(0) 是最新一条；复制诊断始终用实时记录，不受暂停影响 */
    for (i = start; i < attached; i++) {
        const LogLine *L = live_get(i);
        if (!L) continue;
        utf8_to_w(L->text, msg, UI_DIAG_TEXT_W);
        sanitize_w(msg, safe, UI_DIAG_TEXT_W);
        append_w(out, cap, &used, L"[");
        append_w(out, cap, &used, L->ts);
        append_w(out, cap, &used, L"] [");
        append_w(out, cap, &used, ui_log_level_label(L->kind));
        append_w(out, cap, &used, L"] ");
        append_w(out, cap, &used, safe);
        append_w(out, cap, &used, L"\r\n");
    }
    return attached;
}

void ui_diag_copy_log_feedback(int ok, int count, wchar_t *out, int cap)
{
    if (!out || cap <= 0) return;
    if (ok) swprintf(out, (size_t)cap, L"已复制当前 %d 条记录", count);
    else swprintf(out, (size_t)cap, L"复制失败：剪贴板被其他程序占用");
}

void ui_diag_copy_diag_feedback(int ok, int count, wchar_t *out, int cap)
{
    if (!out || cap <= 0) return;
    if (ok && count > 0) swprintf(out, (size_t)cap, L"已复制诊断摘要和最近 %d 条事件", count);
    else if (ok) swprintf(out, (size_t)cap, L"已复制诊断摘要（还没有事件）");
    else swprintf(out, (size_t)cap, L"复制诊断失败：剪贴板被其他程序占用");
}
