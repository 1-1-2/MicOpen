/* font_probe.c — 真实 Windows 系统字体 / 回退 / SimSun 600 字形检查
 *
 * 复用产品 ui_draw.c 的 ui_font / face_get（不是复制字体栈）：在真实系统的
 * GDI 枚举出 Microsoft YaHei UI、Consolas、SimSun 的已安装面，检查产品实际选到
 * 的 face、请求 400/600 时 GDI 得到的面与字形覆盖，并比较 SimSun 400/600 的
 * 实际栅格是否不同（合成粗体）。
 *
 * 只读系统字体，不写注册表、不安装字体、不联网。
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "../src/app.h"
#include "../src/ui_draw.h"
#include "../src/theme.h"
#include "../src/ui_layout.h"
#include "../src/ui_model.h"
#include "../src/ui_diag.h"

Ui g_ui;
UiLayout g_lo;

/* ui_draw.c 的其它绘制会引用布局/业务符号；本探针只调用字体与 GDI 原语，
 * 下面的占位只满足链接，不复制任何业务逻辑（同 switch_anim_probe.c）。 */
int ui_title_h(void)  { return 48; }
const wchar_t *ui_step_label(int i) { (void)i; return L""; }
const wchar_t *ui_lbl_uninstall(void) { return L""; }
const wchar_t *ui_lbl_help(void) { return L""; }
void ui_meter_draw(HDC dc, RECT r) { (void)dc; (void)r; }
void ui_state_input(UiStateInput *o) { if (o) memset(o, 0, sizeof(*o)); }
void ui_current_wifi_validation(UiWifiValidation *o) { if (o) memset(o, 0, sizeof(*o)); }
void ui_relay_view(const UiStateInput *i, UiRelayView *o) { (void)i; if (o) memset(o, 0, sizeof(*o)); }
void ui_primary_view(const UiStateInput *i, const UiWifiValidation *v,
                     const UiDirectValidation *d, UiPrimaryView *o)
{ (void)i; (void)v; (void)d; if (o) memset(o, 0, sizeof(*o)); }
void ui_primary_view_full(const UiStateInput *i, const UiWifiValidation *v,
                          const UiDirectValidation *d,
                          const UiBluetoothView *b, const UiUsbView *u, UiPrimaryView *o)
{ (void)i; (void)v; (void)d; (void)b; (void)u; if (o) memset(o, 0, sizeof(*o)); }
void ui_current_bt_view(UiBluetoothView *o) { if (o) memset(o, 0, sizeof(*o)); }
void ui_current_usb_view(UiUsbView *o) { if (o) memset(o, 0, sizeof(*o)); }
void ui_current_error_view(UiErrorView *o) { if (o) memset(o, 0, sizeof(*o)); }
int ui_current_lock_summary(UiSummaryRow *r, int cap) { (void)r; (void)cap; return 0; }
void ui_current_direct_validation(UiDirectValidation *o) { if (o) memset(o, 0, sizeof(*o)); }
int ui_direct_adapter_count(void) { return 0; }
int ui_direct_selected_index(void) { return -1; }
void ui_direct_adapter_get(int i, UiDirectAdapter *o) { (void)i; if (o) memset(o, 0, sizeof(*o)); }
void ui_current_direct_summary(UiDirectSummary *o, const char *ip) { (void)ip; if (o) memset(o, 0, sizeof(*o)); }
int ui_direct_adapter_selectable(const UiDirectAdapter *a) { (void)a; return 0; }
void ui_direct_adapter_status(const UiDirectAdapter *a, wchar_t *o, int c) { (void)a; if (o && c > 0) o[0] = 0; }
void ui_direct_adapter_note(const UiDirectAdapter *a, wchar_t *o, int c) { (void)a; if (o && c > 0) o[0] = 0; }
const wchar_t *ui_direct_hint_text(void) { return L""; }
void ui_direct_error_view(const char *r, UiErrorCopy *o) { (void)r; if (o) memset(o, 0, sizeof(*o)); }
void ui_monitor_view(const UiStateInput *i, const MonitorStatus *m, UiMonitorView *o)
{ (void)i; (void)m; if (o) memset(o, 0, sizeof(*o)); }
void ui_channel_view(const UiStateInput *i, float a, float b, float c, UiChannelView *o)
{ (void)i; (void)a; (void)b; (void)c; if (o) memset(o, 0, sizeof(*o)); }
void ui_output_view(const UiStateInput *i, UiOutputView *o) { (void)i; if (o) memset(o, 0, sizeof(*o)); }
const wchar_t *ui_method_label(int t) { (void)t; return L""; }
void ui_phone_vol_text(int vol, wchar_t *out, int cap) { (void)vol; if (out && cap > 0) out[0] = 0; }
const wchar_t *ui_driver_badge(int s) { (void)s; return L""; }
const wchar_t *ui_driver_description(int s) { (void)s; return L""; }
const wchar_t *ui_driver_action_label(int s) { (void)s; return L""; }
const wchar_t *ui_driver_alt_label(int s) { (void)s; return L""; }
int ui_driver_action_enabled(int s) { (void)s; return 0; }
int ui_driver_can_connect(int s) { (void)s; return 0; }
int ui_driver_can_uninstall(int s) { (void)s; return 0; }
float ui_meter_phone_db(void) { return -96.0f; }
float ui_meter_signal_db(void) { return -96.0f; }
float ui_meter_peak_db(void) { return -96.0f; }
const wchar_t *ui_driver_guard(int s) { (void)s; return L""; }
int ui_a11y_rect(int id, RECT *r) { (void)id; (void)r; return 0; }
int ui_session_locked(void) { return 0; }
const wchar_t *ui_help_text(void) { return L""; }
int ui_log_count(void) { return 0; }
const LogLine *ui_log_get(int i) { (void)i; return NULL; }
int ui_log_paused(void) { return 0; }
const wchar_t *ui_log_level_label(int kind) { (void)kind; return L""; }
int ui_log_offset(void) { return 0; }
void ui_log_set_offset(int offset) { (void)offset; }
void ui_diag_scroll(int lines, int visible_rows) { (void)lines; (void)visible_rows; }
int ui_log_format_snapshot(wchar_t *out, size_t cap) { if (out && cap) out[0] = 0; return 0; }
void ui_settings_view(const Prefs *prefs, int locked, UiSettingsView *out)
{ (void)prefs; (void)locked; if (out) memset(out, 0, sizeof(*out)); }

static int failures;

static void print_face_codepoints(const wchar_t *s)
{
    int i, non_ascii = 0;
    for (i = 0; s[i]; i++) if (s[i] > 127) non_ascii = 1;
    if (!non_ascii) return;
    wprintf(L" [cps:");
    for (i = 0; s[i]; i++) if (s[i] > 127) wprintf(L" U+%04X", (unsigned)s[i]);
    wprintf(L"]");
}

static int CALLBACK enum_cb(const LOGFONTW *lf, const TEXTMETRICW *tm, DWORD type, LPARAM lp)
{
    (void)tm; (void)type; (void)lp;
    wprintf(L"  installed face %-28ls weight=%ld italic=%lu",
            lf->lfFaceName, (long)lf->lfWeight, (unsigned long)lf->lfItalic);
    print_face_codepoints(lf->lfFaceName);
    wprintf(L"\n");
    return 1;
}

static void enum_family(HDC dc, const wchar_t *name)
{
    LOGFONTW lf;
    memset(&lf, 0, sizeof(lf));
    lf.lfCharSet = DEFAULT_CHARSET;
    wcsncpy(lf.lfFaceName, name, LF_FACESIZE - 1);
    wprintf(L"family enumeration: %ls\n", name);
    EnumFontFamiliesExW(dc, &lf, enum_cb, 0, 0);
}

static void check_font(HDC dc, const wchar_t *label, int kind, int px, int weight,
                       const wchar_t *sample)
{
    const wchar_t *picked = ui_font_face_name(kind);
    HFONT f = ui_font(px, weight, kind);
    HGDIOBJ old = SelectObject(dc, f);
    wchar_t actual[LF_FACESIZE + 8];
    LOGFONTW lf;
    actual[0] = 0;
    GetTextFaceW(dc, LF_FACESIZE + 8, actual);
    memset(&lf, 0, sizeof(lf));
    GetObjectW(f, sizeof(lf), &lf);
    {
        int n = (int)wcslen(sample);
        WORD *glyphs = (WORD *)calloc((size_t)(n > 0 ? n : 1), sizeof(WORD));
        DWORD missing = 0;
        int i;
        GetGlyphIndicesW(dc, sample, n, glyphs, GGI_MARK_NONEXISTING_GLYPHS);
        for (i = 0; i < n; i++) if (glyphs[i] == 0xFFFF) missing++;
        wprintf(L"%ls: requested=%ls px=%d weight=%d -> face=%ls logFontWeight=%ld missingGlyphs=%lu",
                label, picked, px, weight, actual, (long)lf.lfWeight, (unsigned long)missing);
        print_face_codepoints(actual);
        wprintf(L"\n");
        if (missing) {
            wprintf(L"  MISSING in sample:");
            for (i = 0; i < n; i++) if (glyphs[i] == 0xFFFF) wprintf(L" U+%04X(%lc)", sample[i], sample[i]);
            wprintf(L"\n");
            failures++;
        }
        free(glyphs);
    }
    SelectObject(dc, old);
}

static int render_hash(HDC screen, HFONT f, const wchar_t *text, int w, int h, unsigned long long *hash)
{
    HDC mem = CreateCompatibleDC(screen);
    HBITMAP bmp = CreateCompatibleBitmap(screen, w, h);
    HGDIOBJ old = SelectObject(mem, bmp);
    RECT r = { 0, 0, w, h };
    HBRUSH white = CreateSolidBrush(RGB(255, 255, 255));
    unsigned char *bits = (unsigned char *)calloc((size_t)w * (size_t)h * 4, 1);
    BITMAPINFO bi;
    unsigned long long hv = 1469598103934665603ULL;
    int i;
    FillRect(mem, &r, white);
    SetBkMode(mem, TRANSPARENT);
    SetTextColor(mem, RGB(0, 0, 0));
    SelectObject(mem, f);
    DrawTextW(mem, text, -1, &r, DT_LEFT | DT_TOP | DT_SINGLELINE);
    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    GetDIBits(mem, bmp, 0, (UINT)h, bits, &bi, DIB_RGB_COLORS);
    for (i = 0; i < w * h; i++) {
        hv ^= bits[i * 4] + bits[i * 4 + 1] * 3 + bits[i * 4 + 2] * 7 + 1;
        hv *= 1099511628211ULL;
    }
    *hash = hv;
    /* 返回非白像素数，作为实际有墨迹的独立检查。 */
    {
        int ink = 0;
        for (i = 0; i < w * h; i++)
            if (bits[i * 4] != 255 || bits[i * 4 + 1] != 255 || bits[i * 4 + 2] != 255) ink++;
        free(bits);
        DeleteObject(white);
        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
        return ink;
    }
}

int main(void)
{
    HDC screen;
    HDC dc;
    unsigned long long h400 = 0, h600 = 0;
    int ink400, ink600;
    static const wchar_t *serif_sample =
        L"MicLink 手机先开始，电脑再连接。正在接收声音。已加入，等待音频。"
        L"驱动装好了，还差一次重启。";
    static const wchar_t *ui_sample =
        L"设置 外观 · 日间 接入 通道 输出与监听 本地增益 100% · 0.0 dB 正在写入虚拟麦克风";
    static const wchar_t *mono_sample =
        L"100% · 0.0 dB  -18.0 dBFS  12:34  WLAN 2  DIRECT-4X";

    SetConsoleOutputCP(65001);
    memset(&g_ui, 0, sizeof(g_ui));
    g_ui.dpi = 96;
    theme_apply(0);
    ui_gdiplus_init();

    screen = GetDC(NULL);
    dc = CreateCompatibleDC(screen);
    enum_family(dc, L"Microsoft YaHei UI");
    enum_family(dc, L"Consolas");
    enum_family(dc, L"SimSun");

    check_font(dc, L"UI 400", 0, 14, FW_NORMAL, ui_sample);
    check_font(dc, L"UI 600", 0, 20, FW_SEMIBOLD, ui_sample);
    check_font(dc, L"MONO 400", 1, 12, FW_NORMAL, mono_sample);
    check_font(dc, L"MONO 600", 1, 44, FW_SEMIBOLD, mono_sample);
    check_font(dc, L"SERIF 400", 2, 28, FW_NORMAL, serif_sample);
    check_font(dc, L"SERIF 600", 2, 28, FW_SEMIBOLD, serif_sample);

    ink400 = render_hash(screen, ui_font(28, FW_NORMAL, 2), serif_sample,
                         820, 52, &h400);
    ink600 = render_hash(screen, ui_font(28, FW_SEMIBOLD, 2), serif_sample,
                         820, 52, &h600);
    wprintf(L"SimSun 28px raster: 400 ink=%d hash=%016llx; 600 ink=%d hash=%016llx; %ls\n",
            ink400, h400, ink600, h600, h400 == h600 ? L"identical (no synthetic bold)" : L"different (weight affects raster)");
    if (ink400 <= 0 || ink600 <= 0) failures++;

    DeleteDC(dc);
    ReleaseDC(NULL, screen);
    wprintf(L"%ls (%d failure(s))\n", failures ? L"FONT PROBE FAILED" : L"FONT PROBE PASSED", failures);
    return failures ? 1 : 0;
}
