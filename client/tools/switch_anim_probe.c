/* switch_anim_probe.c — R-46 开关动画离屏取证
 *
 * 目的：在无 WM / 无真机的环境里，证明「开关不是贴图、且真的在插值」：
 *   同一控件矩形，pos = 0 / 125 / … / 1000 各渲染一帧，
 *   逐帧找出滑块圆心位置 —— 若为硬切（贴图两态），圆心只有两个位置。
 *
 * 用法：见 client/build.sh 的 probe 模式
 *   ./build.sh probe   → 产出 build/switch_anim_probe.exe 并在 wine 下跑
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

/* 复用真实实现，避免"复制一份假实现"导致验证失真 */
#include "../src/app.h"
#include "../src/ui_draw.h"
#include "../src/theme.h"
#include "../src/ui_layout.h"
#include "../src/ui_model.h"

Ui g_ui;

/* ui_draw.c 里除开关之外的卡片绘制会引用布局符号（g_lo / ui_title_h …），
 * 那是"绘制与命中必须同源"的架构要求。探针路径不会执行到那些函数，
 * 这里给最小 stub 满足链接即可 —— 不复制业务逻辑，只补符号。 */
UiLayout g_lo;
int ui_title_h(void)  { return 48; }
int ui_status_h(void) { return 28; }
const wchar_t *ui_step_label(int i) { (void)i; return L""; }
const wchar_t *ui_lbl_uninstall(void) { return L""; }
const wchar_t *ui_lbl_help(void) { return L""; }
void ui_meter_draw(HDC dc, RECT r) { (void)dc; (void)r; }

/* 04 主窗口的业务绘制仍在 ui_draw.c 里；探针只调到开关与主题原语。
 * 下面这些是链接期符号占位，探针路径不会执行到，不复制任何业务逻辑。 */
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

int main(void)
{
    HDC screen = GetDC(NULL);
    HDC mem;
    HBITMAP bmp, old;
    RECT r = { 100, 100, 152, 132 };   /* 52×32，与实际开关同尺寸 */
    int pos;
    int prev_cx = -1;
    int moved = 0;

    memset(&g_ui, 0, sizeof(g_ui));
    g_ui.dpi = 96;
    theme_apply(1);                 /* 真实色板，不用手调值 */

    ui_gdiplus_init();

    mem = CreateCompatibleDC(screen);
    bmp = CreateCompatibleBitmap(screen, 400, 300);
    old = (HBITMAP)SelectObject(mem, bmp);

    for (pos = 0; pos <= 1000; pos += 125) {
        int cx = -1, x;
        HDC pm;
        HBITMAP pb, po;

        ui_fill_round(mem, r, 16, g_th.bg, 255);
        ui_switch(mem, r, pos >= 500, pos);

        pm = CreateCompatibleDC(mem);
        pb = CreateCompatibleBitmap(mem, 400, 300);
        po = (HBITMAP)SelectObject(pm, pb);
        BitBlt(pm, 0, 0, 400, 300, mem, 0, 0, SRCCOPY);

        /* 沿中线找滑块：滑块是轨道上最亮的一段。
         * 04 夜墨色板下关闭态滑块 = ink_3 #7E897F（平均亮度约 130），
         * 轨道底 paper-low #121713（约 18）；阈值 80 仍能避开抗锯齿边缘，
         * 只取滑块核心像素，圆心随 pos 连续移动。 */
        {
            int lo = -1, hi = -1;
            for (x = r.left; x < r.right; x++) {
                COLORREF c = GetPixel(pm, x, (r.top + r.bottom) / 2);
                int lum = (GetRValue(c) + GetGValue(c) + GetBValue(c)) / 3;
                if (lum >= 80) { if (lo < 0) lo = x; hi = x; }
            }
            if (lo >= 0) cx = (lo + hi) / 2;
        }
        SelectObject(pm, po);
        DeleteObject(pb);
        DeleteDC(pm);

        printf("pos=%4d  knob_cx=%3d\n", pos, cx);
        if (prev_cx >= 0 && cx != prev_cx) moved++;
        prev_cx = cx;
    }

    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(NULL, screen);

    /* 期望：9 帧里滑块有 8 次位移（连续插值）。
     * 若 moved <= 1，说明是硬切（两态贴图），不合格。 */
    printf("%s: moved=%d (期望 >=8 表示连续插值，而非两态硬切)\n",
           moved >= 8 ? "PASS" : "FAIL", moved);
    return moved >= 8 ? 0 : 1;
}
