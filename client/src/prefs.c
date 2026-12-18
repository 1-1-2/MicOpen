/* prefs.c — Windows 04 的非敏感偏好记忆（UTF-16LE 文本文件）
 *
 * 结构里根本没有口令、静音、监听开关、运行态字段，因此它们从编码上就
 * 不会被写入磁盘。清空记忆只改本文件，不调用任何 WLAN/系统配置 API。
 */
#define WIN32_LEAN_AND_MEAN
#include "transport.h"
#include "prefs.h"
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define PREFS_READ_MAX 65536

static void copy_w(wchar_t *dst, int cap, const wchar_t *src)
{
    size_t n;
    if (!dst || cap <= 0) return;
    if (!src) src = L"";
    n = wcslen(src);
    if (n > (size_t)cap - 1) n = (size_t)cap - 1;
    memcpy(dst, src, n * sizeof(wchar_t));
    dst[n] = 0;
}

static void sanitize_value(const wchar_t *src, wchar_t *dst, int cap)
{
    int n = 0;
    if (!dst || cap <= 0) return;
    if (!src) src = L"";
    for (; *src && n < cap - 1; src++) {
        wchar_t c = *src;
        if (c == L'\r' || c == L'\n') c = L' ';
        dst[n++] = c;
    }
    dst[n] = 0;
}

static int append_kv(wchar_t *out, int cap, int *pos, const wchar_t *key,
                     const wchar_t *value)
{
    int w;
    if (*pos >= cap - 1) return 0;
    w = swprintf(out + *pos, (size_t)(cap - *pos), L"%ls=%ls\n", key, value);
    if (w < 0 || *pos + w >= cap) {
        if (cap > 0) out[cap - 1] = 0;
        return 0;
    }
    *pos += w;
    return 1;
}

static int append_int(wchar_t *out, int cap, int *pos, const wchar_t *key, int v)
{
    wchar_t num[32];
    swprintf(num, 32, L"%d", v);
    return append_kv(out, cap, pos, key, num);
}

void prefs_defaults(Prefs *p)
{
    if (!p) return;
    memset(p, 0, sizeof(*p));
    p->auto_reconnect = 0;
    p->auto_connect_start = 0;
    p->last_transport = TRANSPORT_MODE_WIFI;
    p->wifi_host[0] = 0;
    wcscpy(p->wifi_port, L"8125");
    p->direct_group[0] = 0;
    p->bt_addr[0] = 0;
    p->bt_name[0] = 0;
    p->usb_serial[0] = 0;
    p->gain_db10 = 0;
    p->gain_ext = 0;
    p->monitor_volume = 70;
}

void prefs_clear_remembered(Prefs *p)
{
    int auto_reconnect, auto_connect_start;
    if (!p) return;
    auto_reconnect = p->auto_reconnect;
    auto_connect_start = p->auto_connect_start;
    prefs_defaults(p);
    p->auto_reconnect = auto_reconnect ? 1 : 0;
    p->auto_connect_start = auto_connect_start ? 1 : 0;
}

int prefs_serialize(const Prefs *p, wchar_t *out, int cap)
{
    Prefs d;
    wchar_t v[384];
    int pos = 0;
    if (!out || cap <= 0) return 0;
    out[0] = 0;
    if (!p) {
        prefs_defaults(&d);
        p = &d;
    }
    if (!append_kv(out, cap, &pos, L"version", L"1")) return 0;
    if (!append_int(out, cap, &pos, L"auto_reconnect", p->auto_reconnect ? 1 : 0)) return 0;
    if (!append_int(out, cap, &pos, L"auto_connect_start", p->auto_connect_start ? 1 : 0)) return 0;
    if (!append_int(out, cap, &pos, L"last_transport",
                    (p->last_transport >= TRANSPORT_MODE_WIFI
                     && p->last_transport <= TRANSPORT_MODE_USB) ? p->last_transport
                                                                 : TRANSPORT_MODE_WIFI))
        return 0;
    sanitize_value(p->wifi_host, v, 384);
    if (!append_kv(out, cap, &pos, L"wifi_host", v)) return 0;
    sanitize_value(p->wifi_port, v, 384);
    if (!append_kv(out, cap, &pos, L"wifi_port", v[0] ? v : L"8125")) return 0;
    sanitize_value(p->direct_group, v, 384);
    if (!append_kv(out, cap, &pos, L"direct_group", v)) return 0;
    sanitize_value(p->bt_addr, v, 384);
    if (!append_kv(out, cap, &pos, L"bt_addr", v)) return 0;
    sanitize_value(p->bt_name, v, 384);
    if (!append_kv(out, cap, &pos, L"bt_name", v)) return 0;
    sanitize_value(p->usb_serial, v, 384);
    if (!append_kv(out, cap, &pos, L"usb_serial", v)) return 0;
    if (!append_int(out, cap, &pos, L"gain_db10", p->gain_db10)) return 0;
    if (!append_int(out, cap, &pos, L"gain_ext", p->gain_ext ? 1 : 0)) return 0;
    if (!append_int(out, cap, &pos, L"monitor_volume", p->monitor_volume)) return 0;
    return pos > 0 ? pos : 0;
}

static int parse_long(const wchar_t *s, long *out)
{
    wchar_t *end = NULL;
    long v;
    if (!s || !*s) return 0;
    v = wcstol(s, &end, 10);
    if (!end || *end) return 0;
    *out = v;
    return 1;
}

int prefs_parse(const wchar_t *text, Prefs *out)
{
    const wchar_t *p;
    wchar_t line[1024];
    if (!out) return 0;
    prefs_defaults(out);
    if (!text) return 0;
    p = text;
    if (*p == 0xFEFF) p++;
    while (*p) {
        int n = 0;
        wchar_t *eq;
        wchar_t *key, *val, *kstart;
        while (*p && *p != L'\n' && n < 1023) {
            if (*p != L'\r') line[n++] = *p;
            p++;
        }
        if (*p == L'\n') p++;
        line[n] = 0;
        eq = wcschr(line, L'=');
        if (!eq) continue;
        *eq = 0;
        key = line;
        val = eq + 1;
        while (*key == L' ' || *key == L'\t') key++;
        kstart = key;
        while (*kstart && *kstart != L' ' && *kstart != L'\t') kstart++;
        *kstart = 0;
        while (*val == L' ' || *val == L'\t') val++;
        if (!wcscmp(key, L"auto_reconnect")) {
            long v;
            if (parse_long(val, &v)) out->auto_reconnect = v > 0 ? 1 : 0;
        } else if (!wcscmp(key, L"auto_connect_start")) {
            long v;
            if (parse_long(val, &v)) out->auto_connect_start = v > 0 ? 1 : 0;
        } else if (!wcscmp(key, L"last_transport")) {
            long v;
            if (parse_long(val, &v) && v >= TRANSPORT_MODE_WIFI && v <= TRANSPORT_MODE_USB)
                out->last_transport = (int)v;
        } else if (!wcscmp(key, L"wifi_host")) {
            copy_w(out->wifi_host, 256, val);
        } else if (!wcscmp(key, L"wifi_port")) {
            copy_w(out->wifi_port, 32, val[0] ? val : L"8125");
        } else if (!wcscmp(key, L"direct_group")) {
            copy_w(out->direct_group, 96, val);
        } else if (!wcscmp(key, L"bt_addr")) {
            copy_w(out->bt_addr, 16, val);
        } else if (!wcscmp(key, L"bt_name")) {
            copy_w(out->bt_name, 128, val);
        } else if (!wcscmp(key, L"usb_serial")) {
            copy_w(out->usb_serial, 128, val);
        } else if (!wcscmp(key, L"gain_db10")) {
            long v;
            if (parse_long(val, &v)) {
                if (v < -600) v = -600;
                if (v > 140) v = 140;
                out->gain_db10 = (int)v;
            }
        } else if (!wcscmp(key, L"gain_ext")) {
            long v;
            if (parse_long(val, &v)) out->gain_ext = v > 0 ? 1 : 0;
        } else if (!wcscmp(key, L"monitor_volume")) {
            long v;
            if (parse_long(val, &v)) {
                if (v < 0) v = 0;
                if (v > 100) v = 100;
                out->monitor_volume = (int)v;
            }
        }
        /* 未知键（包括会话状态/口令之类被手工写入的键）一律忽略。 */
    }
    if (out->gain_ext == 0 && out->gain_db10 > 60) out->gain_db10 = 60;
    return 1;
}

int prefs_save(const wchar_t *path, const Prefs *p)
{
    wchar_t text[4096];
    wchar_t dir[MAX_PATH];
    HANDLE h;
    DWORD done;
    const wchar_t *slash;
    const unsigned short bom = 0xFEFF;
    int ok = 0;
    if (!path || !path[0]) return 0;
    if (prefs_serialize(p, text, 4096) <= 0) return 0;
    slash = wcsrchr(path, L'\\');
    if (!slash) slash = wcsrchr(path, L'/');
    if (slash && (size_t)(slash - path + 1) < MAX_PATH) {
        size_t n = (size_t)(slash - path);
        memcpy(dir, path, n * sizeof(wchar_t));
        dir[n] = 0;
        if (!CreateDirectoryW(dir, NULL)) {
            DWORD e = GetLastError();
            if (e != ERROR_ALREADY_EXISTS) {
                /* 再给一层父目录机会（通常已存在）；最终写文件失败会如实返回 0。 */
            }
        }
    }
    h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    ok = WriteFile(h, &bom, sizeof(bom), &done, NULL) && done == sizeof(bom);
    if (ok) {
        DWORD bytes = (DWORD)(wcslen(text) * sizeof(wchar_t));
        ok = WriteFile(h, text, bytes, &done, NULL) && done == bytes;
    }
    CloseHandle(h);
    return ok ? 1 : 0;
}

int prefs_load(const wchar_t *path, Prefs *out)
{
    HANDLE h;
    DWORD got = 0;
    unsigned char *raw;
    int ok = 0;
    if (!out) return 0;
    prefs_defaults(out);
    if (!path || !path[0]) return 0;
    h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    raw = (unsigned char *)malloc(PREFS_READ_MAX + 4);
    if (!raw) {
        CloseHandle(h);
        return 0;
    }
    if (ReadFile(h, raw, PREFS_READ_MAX, &got, NULL) && got >= 2) {
        if (raw[0] == 0xFF && raw[1] == 0xFE) {
            size_t chars = (size_t)(got - 2) / 2;
            wchar_t *text = (wchar_t *)malloc((chars + 1) * sizeof(wchar_t));
            if (text) {
                memcpy(text, raw + 2, chars * sizeof(wchar_t));
                text[chars] = 0;
                ok = prefs_parse(text, out);
                free(text);
            }
        } else {
            int wn = MultiByteToWideChar(CP_UTF8, 0, (const char *)raw, (int)got, NULL, 0);
            if (wn > 0) {
                wchar_t *text = (wchar_t *)malloc(((size_t)wn + 1) * sizeof(wchar_t));
                if (text) {
                    MultiByteToWideChar(CP_UTF8, 0, (const char *)raw, (int)got, text, wn);
                    text[wn] = 0;
                    ok = prefs_parse(text, out);
                    free(text);
                }
            }
            if (!ok) {
                /* UTF-8 解码失败也回退默认值；不再尝试其它编码。 */
                prefs_defaults(out);
            }
        }
    } else if (got == 0) {
        prefs_defaults(out);
        ok = 1;
    }
    free(raw);
    CloseHandle(h);
    return ok;
}

void prefs_default_path(wchar_t *out, int cap)
{
    wchar_t base[MAX_PATH];
    DWORD n;
    if (!out || cap <= 0) return;
    out[0] = 0;
    n = GetEnvironmentVariableW(L"MICLINK_PREFS_PATH", out, (DWORD)cap);
    if (n > 0 && n < (DWORD)cap) return;
    out[0] = 0;
    n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) n = GetEnvironmentVariableW(L"APPDATA", base, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return;
    swprintf(out, (size_t)cap, L"%ls\\MicLink\\preferences.txt", base);
    out[cap - 1] = 0;
}
