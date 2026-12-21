/* ui_draw.c — 04「安静助手」Windows 主窗口绘制
 *
 * 结构：深色标题条 → 顶部接力横条 → 三栏（01 接入 / 02 通道 / 03 输出与监听）
 * → 底部会话条（本次连接统计 + 排查）。字体只用系统自带
 * Microsoft YaHei UI / SimSun / Consolas；字号 12/14/16/20 + 28/44；字重 400/600。
 */
#include "ui_draw.h"
#include "ui_layout.h"
#include "ui_voicemeter.h"
#include "ui_diag.h"
#include "ui_a11y.h"
#include <windowsx.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <math.h>

/* ---------------------------------------------------------------- GDI+ 动态绑定 */
typedef struct { UINT32 ver; void *cb; BOOL no_thread; BOOL no_codecs; } GpStartupInput;
typedef int GpStatus;
typedef void *GpGraphics, *GpPath, *GpBrush, *GpPen;
typedef float REAL;

static struct {
    HMODULE mod;
    GpStatus (WINAPI *startup)(ULONG_PTR *, const GpStartupInput *, void **);
    GpStatus (WINAPI *shutdown)(ULONG_PTR);
    GpStatus (WINAPI *from_hdc)(HDC, GpGraphics *);
    GpStatus (WINAPI *del_graphics)(GpGraphics);
    GpStatus (WINAPI *set_smooth)(GpGraphics, int);
    GpStatus (WINAPI *create_path)(int, GpPath *);
    GpStatus (WINAPI *add_arc)(GpPath, REAL, REAL, REAL, REAL, REAL, REAL);
    GpStatus (WINAPI *add_line)(GpPath, REAL, REAL, REAL, REAL);
    GpStatus (WINAPI *close_fig)(GpPath);
    GpStatus (WINAPI *solid_fill)(UINT32, GpBrush *);
    GpStatus (WINAPI *fill_path)(GpGraphics, GpBrush, GpPath);
    GpStatus (WINAPI *draw_path)(GpGraphics, GpPen, GpPath);
    GpStatus (WINAPI *create_pen)(UINT32, REAL, int, GpPen *);
    GpStatus (WINAPI *del_brush)(GpBrush);
    GpStatus (WINAPI *del_pen)(GpPen);
    GpStatus (WINAPI *del_path)(GpPath);
    ULONG_PTR token;
    int ready;
} gp;

#define GPA(field, sym, type) gp.field = (type)(void *)GetProcAddress(gp.mod, "Gdip" sym)

void ui_gdiplus_init(void)
{
    gp.mod = LoadLibraryW(L"gdiplus.dll");
    if (!gp.mod) return;
    GPA(from_hdc, "CreateFromHDC", GpStatus (WINAPI *)(HDC, GpGraphics *));
    GPA(del_graphics, "DeleteGraphics", GpStatus (WINAPI *)(GpGraphics));
    GPA(set_smooth, "SetSmoothingMode", GpStatus (WINAPI *)(GpGraphics, int));
    GPA(create_path, "CreatePath", GpStatus (WINAPI *)(int, GpPath *));
    GPA(add_arc, "AddPathArc", GpStatus (WINAPI *)(GpPath, REAL, REAL, REAL, REAL, REAL, REAL));
    GPA(add_line, "AddPathLine", GpStatus (WINAPI *)(GpPath, REAL, REAL, REAL, REAL));
    GPA(close_fig, "ClosePathFigure", GpStatus (WINAPI *)(GpPath));
    GPA(solid_fill, "CreateSolidFill", GpStatus (WINAPI *)(UINT32, GpBrush *));
    GPA(fill_path, "FillPath", GpStatus (WINAPI *)(GpGraphics, GpBrush, GpPath));
    GPA(draw_path, "DrawPath", GpStatus (WINAPI *)(GpGraphics, GpPen, GpPath));
    GPA(create_pen, "CreatePen1", GpStatus (WINAPI *)(UINT32, REAL, int, GpPen *));
    GPA(del_brush, "DeleteBrush", GpStatus (WINAPI *)(GpBrush));
    GPA(del_pen, "DeletePen", GpStatus (WINAPI *)(GpPen));
    GPA(del_path, "DeletePath", GpStatus (WINAPI *)(GpPath));
    gp.startup = (GpStatus (WINAPI *)(ULONG_PTR *, const GpStartupInput *, void **))
                 (void *)GetProcAddress(gp.mod, "GdiplusStartup");
    gp.shutdown = (GpStatus (WINAPI *)(ULONG_PTR))
                  (void *)GetProcAddress(gp.mod, "GdiplusShutdown");
    if (!gp.from_hdc || !gp.create_path || !gp.fill_path || !gp.startup) { gp.mod = NULL; return; }
    {
        GpStartupInput in = { 1, NULL, FALSE, FALSE };
        if (gp.startup(&gp.token, &in, NULL) != 0) { gp.mod = NULL; return; }
    }
    gp.ready = 1;
}

int ui_gdiplus_ready(void) { return gp.ready; }

/* ---------------------------------------------------------------- DPI / 字体 */
int sd(int v) { return MulDiv(v, (int)g_ui.dpi, 96); }

typedef struct { int px, weight, mono, dpi; HFONT f; } FontEnt;
static FontEnt g_fonts[64];
static int     g_nfont;

static int font_has_glyph(const wchar_t *face, wchar_t ch)
{
    HDC dc = GetDC(NULL);
    HFONT f, old;
    WORD idx = 0xFFFF;
    int ok = 0;
    if (dc) {
        f = CreateFontW(-16, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                        CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
        old = (HFONT)SelectObject(dc, f);
        if (GetGlyphIndicesW(dc, &ch, 1, &idx, GGI_MARK_NONEXISTING_GLYPHS) == 1)
            ok = (idx != 0xFFFF);
        SelectObject(dc, old);
        DeleteObject(f);
        ReleaseDC(NULL, dc);
    }
    return ok;
}

static int CALLBACK font_enum_cjk_cb(const LOGFONTW *lf, const TEXTMETRICW *tm,
                                     DWORD type, LPARAM lp)
{
    (void)tm; (void)type;
    if (lf && font_has_glyph(lf->lfFaceName, 0x4E2D)) {
        wcscpy((wchar_t *)lp, lf->lfFaceName);
        return 0;
    }
    return 1;
}

static void font_scan_cjk(wchar_t *out)
{
    LOGFONTW lf;
    HDC dc;
    out[0] = 0;
    memset(&lf, 0, sizeof(lf));
    lf.lfCharSet = DEFAULT_CHARSET;
    dc = GetDC(NULL);
    if (dc) {
        EnumFontFamiliesExW(dc, &lf, font_enum_cjk_cb, (LPARAM)out, 0);
        ReleaseDC(NULL, dc);
    }
}

static void face_pick(const wchar_t *const *chain, int n, wchar_t glyph, wchar_t *cache)
{
    int i;
    cache[0] = 0;
    for (i = 0; i < n; i++)
        if (font_has_glyph(chain[i], glyph)) { wcscpy(cache, chain[i]); break; }
}

static const wchar_t *const chain_ui[] = {
    L"Microsoft YaHei UI", L"Microsoft YaHei", L"DengXian", L"SimHei",
    L"Noto Sans CJK SC", L"Noto Sans CJK JP", L"WenQuanYi Zen Hei",
    L"Droid Sans Fallback"
};
static const wchar_t *const chain_mono[] = { L"Consolas", L"Lucida Console", L"Courier New" };
static const wchar_t *const chain_serif[] = { L"SimSun", L"NSimSun", L"SimHei", L"DengXian" };

static wchar_t g_face_cache[3][LF_FACESIZE];
static int     g_face_done[3];

/* kind：0 界面无衬线 / 1 Consolas 等宽 / 2 SimSun 宋体 */
static const wchar_t *face_get(int kind)
{
    if (kind < 0 || kind > 2) kind = 0;
    if (!g_face_done[kind]) {
        if (kind == 2) {
            face_pick(chain_serif, 4, 0x4E2D, g_face_cache[2]);
            if (!g_face_cache[2][0]) {
                const wchar_t *ui = face_get(0);
                wcsncpy(g_face_cache[2], ui, LF_FACESIZE - 1);
                g_face_cache[2][LF_FACESIZE - 1] = 0;
            }
        } else {
            if (kind == 0) face_pick(chain_ui, 8, 0x4E2D, g_face_cache[0]);
            else face_pick(chain_mono, 3, 0x30, g_face_cache[1]);
            if (!g_face_cache[kind][0] && kind == 0) {
                font_scan_cjk(g_face_cache[0]);
                if (!g_face_cache[0][0]) wcscpy(g_face_cache[0], chain_ui[0]);
            }
            if (!g_face_cache[kind][0])
                wcscpy(g_face_cache[kind], kind == 0 ? chain_ui[0] : chain_mono[0]);
        }
        g_face_done[kind] = 1;
    }
    return g_face_cache[kind];
}

const wchar_t *ui_font_face_name(int mono)
{
    if (mono < 0 || mono > 2) mono = 0;
    return face_get(mono);
}

HFONT ui_font(int px, int weight, int mono)
{
    LOGFONTW lf;
    int i, slot;
    if (px < 6) px = 6;
    for (i = 0; i < g_nfont; i++)
        if (g_fonts[i].px == px && g_fonts[i].weight == weight &&
            g_fonts[i].mono == mono && g_fonts[i].dpi == (int)g_ui.dpi)
            return g_fonts[i].f;

    memset(&lf, 0, sizeof(lf));
    lf.lfHeight = -MulDiv(px, (int)g_ui.dpi, 96);
    lf.lfWeight = weight;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfQuality = CLEARTYPE_QUALITY;
    wcscpy(lf.lfFaceName, face_get(mono == 1 ? 1 : mono == 2 ? 2 : 0));
    slot = g_nfont < 64 ? g_nfont++ : 0;
    if (g_fonts[slot].f) DeleteObject(g_fonts[slot].f);
    g_fonts[slot].px = px;
    g_fonts[slot].weight = weight;
    g_fonts[slot].mono = mono;
    g_fonts[slot].dpi = (int)g_ui.dpi;
    g_fonts[slot].f = CreateFontIndirectW(&lf);
    return g_fonts[slot].f;
}

void ui_fonts_reset(void)
{
    int i;
    for (i = 0; i < g_nfont; i++) if (g_fonts[i].f) DeleteObject(g_fonts[i].f);
    memset(g_fonts, 0, sizeof(g_fonts));
    g_nfont = 0;
}

int ui_pad(void) { return sd(14); }

int ui_clip_push(HDC dc, RECT r)
{
    int saved = SaveDC(dc);
    IntersectClipRect(dc, r.left, r.top, r.right, r.bottom);
    return saved;
}

void ui_clip_pop(HDC dc, int saved) { RestoreDC(dc, saved); }

int ui_text_height(int px)
{
    HDC dc = CreateCompatibleDC(NULL);
    TEXTMETRICW tm;
    HFONT f, old;
    int h = px;
    if (!dc) return h;
    f = ui_font(px, FW_NORMAL, 1);
    old = (HFONT)SelectObject(dc, f);
    if (GetTextMetricsW(dc, &tm)) h = tm.tmHeight;
    SelectObject(dc, old);
    DeleteDC(dc);
    return h;
}

int ui_measure_text(const wchar_t *s, HFONT f)
{
    HDC dc = CreateCompatibleDC(NULL);
    SIZE sz = { 0, 0 };
    HFONT old;
    if (!dc || !s) return 0;
    old = (HFONT)SelectObject(dc, f);
    GetTextExtentPoint32W(dc, s, (int)wcslen(s), &sz);
    SelectObject(dc, old);
    DeleteDC(dc);
    return sz.cx;
}

int ui_text_wrap_h(const wchar_t *s, int width, int px, int weight, int mono)
{
    HDC dc;
    HFONT f, old;
    RECT r;
    int h = 0;
    if (!s || !s[0] || width <= 0) return 0;
    dc = CreateCompatibleDC(NULL);
    if (!dc) return px + 4;
    f = ui_font(px, weight, mono);
    old = (HFONT)SelectObject(dc, f);
    r.left = 0; r.top = 0; r.right = width; r.bottom = 0;
    DrawTextW(dc, s, -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    h = r.bottom - r.top;
    SelectObject(dc, old);
    DeleteDC(dc);
    return h > 0 ? h : px + 4;
}

/* ---------------------------------------------------------------- 原语 */
static UINT32 argb(COLORREF c, int a)
{
    if (a < 0) a = 0;
    if (a > 255) a = 255;
    return ((UINT32)a << 24) | (GetRValue(c) << 16) | (GetGValue(c) << 8) | GetBValue(c);
}

static COLORREF mix_c(COLORREF a, COLORREF b, int pct)
{
    int r, g, bb;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    r  = (GetRValue(a) * (100 - pct) + GetRValue(b) * pct) / 100;
    g  = (GetGValue(a) * (100 - pct) + GetGValue(b) * pct) / 100;
    bb = (GetBValue(a) * (100 - pct) + GetBValue(b) * pct) / 100;
    return RGB(r, g, bb);
}

COLORREF ui_mix(COLORREF a, COLORREF b, int pct) { return mix_c(a, b, pct); }

static void path_round(GpPath p, RECT r, int rad)
{
    REAL x = (REAL)r.left, y = (REAL)r.top;
    REAL w = (REAL)(r.right - r.left) - 1, h = (REAL)(r.bottom - r.top) - 1;
    REAL d = (REAL)(rad * 2);
    if (d > w) d = w;
    if (d > h) d = h;
    gp.add_arc(p, x, y, d, d, 180, 90);
    gp.add_arc(p, x + w - d, y, d, d, 270, 90);
    gp.add_arc(p, x + w - d, y + h - d, d, d, 0, 90);
    gp.add_arc(p, x, y + h - d, d, d, 90, 90);
    gp.close_fig(p);
}

void ui_fill_round(HDC dc, RECT r, int rad, COLORREF c, int alpha)
{
    if (r.right <= r.left || r.bottom <= r.top) return;
    if (!gp.ready) {
        HBRUSH b = CreateSolidBrush(c);
        FillRect(dc, &r, b);
        DeleteObject(b);
        return;
    }
    {
        GpGraphics gfx = NULL; GpPath p = NULL; GpBrush b = NULL;
        int done = 0;
        gp.from_hdc(dc, &gfx);
        if (gfx) {
            gp.set_smooth(gfx, 4);
            if (rad <= 0 && !gp.add_line) {
                HBRUSH gb = CreateSolidBrush(c);
                FillRect(dc, &r, gb);
                DeleteObject(gb);
                done = 1;
            } else {
                gp.create_path(0, &p);
                if (p) {
                    if (rad <= 0) {
                        REAL x0 = (REAL)r.left, y0 = (REAL)r.top;
                        REAL x1 = (REAL)r.right, y1 = (REAL)r.bottom;
                        gp.add_line(p, x0, y0, x1, y0);
                        gp.add_line(p, x1, y0, x1, y1);
                        gp.add_line(p, x1, y1, x0, y1);
                        gp.add_line(p, x0, y1, x0, y0);
                    } else path_round(p, r, rad);
                    gp.close_fig(p);
                    gp.solid_fill(argb(c, alpha), &b);
                    if (b) { gp.fill_path(gfx, b, p); gp.del_brush(b); }
                    gp.del_path(p);
                    done = 1;
                }
            }
            gp.del_graphics(gfx);
        }
        if (!done) {
            HBRUSH gb = CreateSolidBrush(c);
            FillRect(dc, &r, gb);
            DeleteObject(gb);
        }
    }
}

void ui_stroke_round(HDC dc, RECT r, int rad, COLORREF c, int alpha, int width)
{
    if (!gp.ready || r.right <= r.left || r.bottom <= r.top) return;
    {
        GpGraphics gfx = NULL; GpPath p = NULL; GpPen pen = NULL;
        gp.from_hdc(dc, &gfx);
        if (!gfx) return;
        gp.set_smooth(gfx, 4);
        gp.create_path(0, &p);
        if (!p) { gp.del_graphics(gfx); return; }
        if (rad <= 0) {
            REAL x0 = (REAL)r.left, y0 = (REAL)r.top;
            REAL x1 = (REAL)r.right - 1, y1 = (REAL)r.bottom - 1;
            gp.add_line(p, x0, y0, x1, y0);
            gp.add_line(p, x1, y0, x1, y1);
            gp.add_line(p, x1, y1, x0, y1);
            gp.add_line(p, x0, y1, x0, y0);
        } else path_round(p, r, rad);
        gp.close_fig(p);
        gp.create_pen(argb(c, alpha), (REAL)(width < 1 ? 1 : width), 0, &pen);
        if (pen) { gp.draw_path(gfx, pen, p); gp.del_pen(pen); }
        gp.del_path(p);
        gp.del_graphics(gfx);
    }
}

void ui_bg(HDC dc, RECT r)
{
    HBRUSH b = CreateSolidBrush(g_th.paper);
    FillRect(dc, &r, b);
    DeleteObject(b);
}

void ui_text(HDC dc, RECT r, const wchar_t *s, HFONT f, COLORREF c, UINT fmt)
{
    HFONT old = (HFONT)SelectObject(dc, f);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, c);
    DrawTextW(dc, s, -1, &r, fmt);
    SelectObject(dc, old);
}

void ui_text_u8(HDC dc, RECT r, const char *s, HFONT f, COLORREF c, UINT fmt)
{
    wchar_t w[512];
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w, 512);
    w[511] = 0;
    ui_text(dc, r, w, f, c, fmt);
}

void ui_line(HDC dc, int x0, int y0, int x1, int y1, COLORREF c, double width, int alpha)
{
    if (gp.ready && gp.add_line) {
        GpGraphics gfx = NULL; GpPath p = NULL; GpPen pen = NULL;
        gp.from_hdc(dc, &gfx);
        if (!gfx) return;
        gp.set_smooth(gfx, 4);
        gp.create_path(0, &p);
        if (p) {
            gp.add_line(p, (REAL)x0, (REAL)y0, (REAL)x1, (REAL)y1);
            gp.create_pen(argb(c, alpha), (REAL)width, 0, &pen);
            if (pen) { gp.draw_path(gfx, pen, p); gp.del_pen(pen); }
            gp.del_path(p);
        }
        gp.del_graphics(gfx);
    } else {
        HPEN pen = CreatePen(PS_SOLID, width < 1 ? 1 : (int)(width + 0.5), c);
        HPEN old = (HPEN)SelectObject(dc, pen);
        MoveToEx(dc, x0, y0, NULL);
        LineTo(dc, x1, y1);
        SelectObject(dc, old);
        DeleteObject(pen);
    }
}

void ui_arc(HDC dc, int cx, int cy, int rad, double a0, double a1,
            COLORREF c, int width, int alpha)
{
    if (rad <= 0) return;
    if (gp.ready) {
        GpGraphics gfx = NULL; GpPath p = NULL; GpPen pen = NULL;
        gp.from_hdc(dc, &gfx);
        if (!gfx) return;
        gp.set_smooth(gfx, 4);
        gp.create_path(0, &p);
        if (p) {
            REAL d = (REAL)(rad * 2);
            gp.add_arc(p, (REAL)(cx - rad), (REAL)(cy - rad), d, d,
                       (REAL)a0, (REAL)(a1 - a0));
            gp.create_pen(argb(c, alpha), (REAL)width, 0, &pen);
            if (pen) { gp.draw_path(gfx, pen, p); gp.del_pen(pen); }
            gp.del_path(p);
        }
        gp.del_graphics(gfx);
    } else {
        HPEN pen = CreatePen(PS_SOLID, width < 1 ? 1 : width, c);
        HPEN old = (HPEN)SelectObject(dc, pen);
        double r0 = a0 * 3.14159265358979 / 180.0, r1 = a1 * 3.14159265358979 / 180.0;
        int x0 = cx + (int)(rad * cos(r0)), y0 = cy + (int)(rad * sin(r0));
        int x1 = cx + (int)(rad * cos(r1)), y1 = cy + (int)(rad * sin(r1));
        Arc(dc, cx - rad, cy - rad, cx + rad, cy + rad, x0, y0, x1, y1);
        SelectObject(dc, old);
        DeleteObject(pen);
    }
}

void ui_icon(HDC dc, RECT r, int kind, COLORREF c, int width)
{
    int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
    int hx = (r.right - r.left) / 2, hy = (r.bottom - r.top) / 2;
    (void)width;
    switch (kind) {
    case IC_MIN:
        ui_line(dc, cx - hx, cy, cx + hx, cy, c, 1.0, 255);
        break;
    case IC_MAX:
        ui_line(dc, cx - hx, cy - hy, cx + hx, cy - hy, c, 1.0, 255);
        ui_line(dc, cx + hx, cy - hy, cx + hx, cy + hy, c, 1.0, 255);
        ui_line(dc, cx + hx, cy + hy, cx - hx, cy + hy, c, 1.0, 255);
        ui_line(dc, cx - hx, cy + hy, cx - hx, cy - hy, c, 1.0, 255);
        break;
    case IC_CLOSE:
        ui_line(dc, cx - hx, cy - hy, cx + hx, cy + hy, c, 1.0, 255);
        ui_line(dc, cx + hx, cy - hy, cx - hx, cy + hy, c, 1.0, 255);
        break;
    case IC_CHECK:
        ui_line(dc, cx - hx * 70 / 100, cy + hy * 10 / 100,
                cx - hx * 20 / 100, cy + hy * 60 / 100, c, 1.6, 255);
        ui_line(dc, cx - hx * 20 / 100, cy + hy * 60 / 100,
                cx + hx * 70 / 100, cy - hy * 60 / 100, c, 1.6, 255);
        break;
    default: break;
    }
}

/* ---------------------------------------------------------- 04 界面小工具 */
static int has_focus(HWND h)
{
    return h && GetFocus() == h;
}

static void draw_focus_color(HDC dc, RECT r, COLORREF c)
{
    RECT f = r;
    InflateRect(&f, sd(2), sd(2));
    ui_stroke_round(dc, f, sd(6), c, 255, sd(2));
}

static void draw_focus(HDC dc, RECT r)
{
    draw_focus_color(dc, r, g_th.focus);
}

static void draw_badge(HDC dc, int right_x, int y, const wchar_t *text,
                       COLORREF fg, COLORREF bg, int *w_out)
{
    HFONT f = ui_font(12, FW_SEMIBOLD, 0);
    int tw = ui_measure_text(text, f);
    int w = tw + sd(25), h = sd(22);
    int x = right_x - w;
    RECT r = { x, y, x + w, y + h };
    RECT dot = { x + sd(9), y + sd(9), x + sd(14), y + sd(14) };
    ui_fill_round(dc, r, sd(11), bg, 255);
    ui_fill_round(dc, dot, sd(3), fg, 255);
    ui_text(dc, (RECT){ x + sd(18), y, x + w - sd(4), y + h }, text, f, fg,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    if (w_out) *w_out = w;
}

static int badge_width(const wchar_t *text)
{
    return ui_measure_text(text, ui_font(12, FW_SEMIBOLD, 0)) + sd(25);
}

/* 04 的小开关：关 = 纸轨 + 左圆点，开 = 苔绿轨 + 右圆点；悬停/焦点有额外轮廓。 */
static void draw_toggle04(HDC dc, RECT r, int on, int hovered)
{
    int h = r.bottom - r.top;
    int rad = h / 2;
    int knob = h - sd(6);
    COLORREF bg = on ? (hovered ? ui_mix(g_th.moss, g_th.ink, 12) : g_th.moss)
                     : (hovered ? g_th.paper_low : g_th.paper_low);
    COLORREF bd = on ? g_th.moss : (hovered ? g_th.ink_2 : g_th.line_2);
    RECT k;
    ui_fill_round(dc, r, rad, bg, 255);
    ui_stroke_round(dc, r, rad, bd, 255, 1);
    k.top = r.top + sd(3);
    k.bottom = k.top + knob;
    if (on) {
        k.right = r.right - sd(3);
        k.left = k.right - knob;
    } else {
        k.left = r.left + sd(3);
        k.right = k.left + knob;
    }
    ui_fill_round(dc, k, knob / 2, on ? RGB(0xFF, 0xF8, 0xEF) : g_th.paper_hi, 255);
    ui_stroke_round(dc, k, knob / 2, on ? g_th.moss : g_th.line_2, 255, 1);
    if (hovered) draw_focus(dc, r);
}

enum { BTN04_PRIMARY = 0, BTN04_SECONDARY, BTN04_GHOST };

static void draw_button04(HDC dc, RECT r, const wchar_t *label, int style,
                          int enabled, int hovered, int px)
{
    HFONT f = ui_font(px, FW_SEMIBOLD, 0);
    COLORREF fg, bg = g_th.paper_hi, border = g_th.line;
    int filled = 0;
    if (style == BTN04_GHOST) {
        fg = hovered ? g_th.ink : g_th.ink_2;
        if (!enabled) fg = g_th.ink_3;
        ui_text(dc, r, label, f, fg, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        return;
    }
    if (!enabled) {
        bg = g_th.paper_low; border = g_th.line; fg = g_th.ink_3; filled = 1;
    } else if (style == BTN04_PRIMARY) {
        bg = hovered ? mix_c(g_th.clay, g_th.ink, 14) : g_th.clay;
        border = bg; fg = RGB(0xFF, 0xF8, 0xEF); filled = 1;
    } else {
        bg = hovered ? g_th.paper_low : g_th.paper_hi;
        border = hovered ? g_th.ink_2 : g_th.line_2;
        fg = g_th.ink; filled = 1;
    }
    if (g_ui.pressed && hovered && enabled) InflateRect(&r, -sd(1), -sd(1));
    if (filled) ui_fill_round(dc, r, sd(6), bg, 255);
    ui_stroke_round(dc, r, sd(6), border, 255, 1);
    ui_text(dc, r, label, f, fg, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

static void draw_input_box(HDC dc, RECT box, int focused)
{
    ui_fill_round(dc, box, sd(5), g_th.paper_hi, 255);
    ui_stroke_round(dc, box, sd(5), focused ? g_th.ink : g_th.line_2, 255, 1);
    if (focused) draw_focus(dc, box);
}

static void trim_w(wchar_t *dst, int cap, const wchar_t *src)
{
    const wchar_t *a = src ? src : L"";
    const wchar_t *b;
    int n;
    while (*a == L' ' || *a == L'\t' || *a == L'\r' || *a == L'\n') a++;
    b = a + wcslen(a);
    while (b > a && (b[-1] == L' ' || b[-1] == L'\t' || b[-1] == L'\r' || b[-1] == L'\n')) b--;
    n = (int)(b - a);
    if (n >= cap) n = cap - 1;
    if (cap <= 0) return;
    memcpy(dst, a, (size_t)n * sizeof(wchar_t));
    dst[n] = 0;
}

static int draw_panel_head(HDC dc, RECT col, const wchar_t *num,
                           const wchar_t *title, const wchar_t *note)
{
    int x = col.left + sd(UI_COL_PAD);
    int w = (col.right - col.left) - 2 * sd(UI_COL_PAD);
    int y = col.top + sd(12);
    HFONT nf = ui_font(12, FW_NORMAL, 1);
    HFONT tf = ui_font(16, FW_SEMIBOLD, 0);
    HFONT cf = ui_font(12, FW_NORMAL, 0);
    int nx, tw, nw;
    ui_text(dc, (RECT){ x, y, x + sd(24), y + sd(22) }, num, nf, g_th.ink_3,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    nx = x + ui_measure_text(num, nf) + sd(7);
    tw = ui_measure_text(title, tf);
    ui_text(dc, (RECT){ nx, y, nx + tw + sd(4), y + sd(22) }, title, tf, g_th.ink,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    nw = ui_measure_text(note, cf);
    if (nx + tw + sd(12) + nw <= x + w)
        ui_text(dc, (RECT){ x, y, x + w, y + sd(22) }, note, cf, g_th.ink_3,
                DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    {
        RECT ln = { x, y + sd(26), x + w, y + sd(27) };
        ui_fill_round(dc, ln, 0, g_th.line, 255);
    }
    return y + sd(38);
}

/* ---------------------------------------------------------------- 标题条 */
void ui_draw_titlebar(HDC dc)
{
    int th = ui_title_h();
    int cy = th / 2, x;
    RECT bar = { 0, 0, g_ui.w, th };
    HFONT brandf = ui_font(20, FW_SEMIBOLD, 2);
    HFONT midf = ui_font(12, FW_NORMAL, 0);
    HFONT tf = ui_font(14, FW_NORMAL, 0);

    ui_fill_round(dc, bar, 0, g_th.bar_bg, 255);
    x = sd(20);
    {
        RECT mark = { x, cy - sd(7), x + sd(14), cy + sd(7) };
        ui_stroke_round(dc, mark, sd(7), g_th.title_fg, 255, sd(2));
    }
    x += sd(22);
    ui_text(dc, (RECT){ x, 0, x + sd(90), th }, L"MicLink", brandf, g_th.title_fg,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    x += ui_measure_text(L"MicLink", brandf) + sd(8);
    ui_text(dc, (RECT){ x, cy - sd(8), x + sd(46), cy + sd(8) }, L"OPEN",
            ui_font(12, FW_SEMIBOLD, 1), g_th.title_dim,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    {
        const wchar_t *mid = L"电脑端 · 接收与输出";
        int mw = ui_measure_text(mid, midf);
        int mx = (g_ui.w - mw) / 2;
        if (mx < x + sd(54)) mx = x + sd(54);
        if (mx + mw > g_lo.btn_settings.left - sd(12)) mx = g_lo.btn_settings.left - sd(12) - mw;
        if (mx > x + sd(46))
            ui_text(dc, (RECT){ mx, 0, mx + mw + sd(4), th }, mid, midf, g_th.title_dim,
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }

    /* 设置抽屉 + 外观切换：一个按钮循环日间/夜间 */
    if (g_ui.hover == ID_SETTINGS)
        ui_fill_round(dc, g_lo.btn_settings, sd(5), g_th.bar_line, 255);
    ui_text(dc, g_lo.btn_settings, L"设置", tf, g_th.title_fg,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    if (g_ui.hover == ID_THEME)
        ui_fill_round(dc, g_lo.btn_theme, sd(5), g_th.bar_line, 255);
    ui_text(dc, g_lo.btn_theme, g_ui.dark ? L"外观 · 夜间" : L"外观 · 日间", tf,
            g_th.title_fg, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    /* 窗口三键 */
    if (g_ui.hover == ID_MIN) ui_fill_round(dc, g_lo.btn_min, 0, g_th.bar_line, 255);
    if (g_ui.hover == ID_MAX) ui_fill_round(dc, g_lo.btn_max, 0, g_th.bar_line, 255);
    if (g_ui.hover == ID_CLOSE) ui_fill_round(dc, g_lo.btn_close, 0, g_th.bad, 255);
    {
        int gw = sd(10);
        RECT g;
        g.left = (g_lo.btn_min.left + g_lo.btn_min.right) / 2 - gw / 2;
        g.top = cy - gw / 2; g.right = g.left + gw; g.bottom = g.top + gw;
        ui_icon(dc, g, IC_MIN, g_th.title_fg, 1);
        g.left = (g_lo.btn_max.left + g_lo.btn_max.right) / 2 - gw / 2;
        g.right = g.left + gw;
        ui_icon(dc, g, IC_MAX, g_th.title_fg, 1);
        g.left = (g_lo.btn_close.left + g_lo.btn_close.right) / 2 - gw / 2;
        g.right = g.left + gw;
        ui_icon(dc, g, IC_CLOSE, g_th.title_fg, 1);
    }
}

/* ---------------------------------------------------------------- 接力横条 */
static const wchar_t *link_short_tag(UiMainState s)
{
    switch (s) {
    case UI_MAIN_CONNECTING: return L"连接中";
    case UI_MAIN_CONNECTED_NO_MEDIA: return L"已连上";
    case UI_MAIN_RECEIVING: case UI_MAIN_LOCAL_MUTED: return L"接收中";
    case UI_MAIN_ERROR: return L"错误";
    case UI_MAIN_DRIVER_NOT_READY: return L"未就绪";
    case UI_MAIN_RECONNECTING: return L"自动重连";
    default: return L"未连接";
    }
}

void ui_draw_relay(HDC dc)
{
    RECT r = g_lo.relay;
    UiStateInput st;
    UiRelayView rv;
    int x = sd(24), y = r.top + sd(10);
    int side_w = sd(150);
    int side_x = g_ui.w - sd(24) - side_w;
    int text_r = side_x - sd(20);
    HFONT capf = ui_font(12, FW_NORMAL, 0);
    HFONT capb = ui_font(12, FW_SEMIBOLD, 0);
    HFONT titlef = ui_font(28, FW_SEMIBOLD, 2);
    HFONT nextf = ui_font(14, FW_NORMAL, 0);
    HFONT turnf = ui_font(12, FW_SEMIBOLD, 0);
    HFONT timerf = ui_font(20, FW_NORMAL, 1);

    ui_state_input(&st);
    ui_relay_view(&st, &rv);

    /* eyebrow: 现在 · tag */
    ui_text(dc, (RECT){ x, y, x + sd(30), y + sd(18) }, L"现在", capb, g_th.ink,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    x += ui_measure_text(L"现在", capb) + sd(6);
    ui_text(dc, (RECT){ x, y, x + sd(10), y + sd(18) }, L"·", capf, g_th.ink_3,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    x += sd(12);
    ui_text(dc, (RECT){ x, y, text_r, y + sd(18) }, rv.tag, capf, g_th.ink_2,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    /* 宋体大字结论 */
    ui_text(dc, (RECT){ sd(24), r.top + sd(28), text_r, r.top + sd(68) }, rv.title, titlef,
            g_th.ink, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    /* 轮到谁 + 下一步 */
    {
        int ty = r.top + sd(72);
        int tw = ui_measure_text(rv.turn, turnf) + sd(12);
        RECT tr = { sd(24), ty + sd(1), sd(24) + tw, ty + sd(21) };
        COLORREF fg = rv.neutral ? g_th.ink_2 : g_th.clay_ink;
        COLORREF bg = rv.neutral ? g_th.paper_low : g_th.clay_bg;
        ui_fill_round(dc, tr, sd(3), bg, 255);
        ui_text(dc, tr, rv.turn, turnf, fg, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        ui_text(dc, (RECT){ tr.right + sd(8), ty, text_r, ty + sd(22) }, rv.next, nextf, g_th.ink_2,
                DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    /* 右侧：本次会话秒表 + 方式/链路 */
    {
        RECT ln = { side_x, r.top + sd(14), side_x + 1, r.bottom - sd(14) };
        ui_fill_round(dc, ln, 0, g_th.line, 255);
        ui_text(dc, (RECT){ side_x + sd(18), r.top + sd(12), g_ui.w - sd(24), r.top + sd(28) },
                L"本次会话", capf, g_th.ink_3, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        {
            wchar_t tbuf[24] = L"—";
            if (g_ui.running && g_ui.st.state == ST_STREAMING && g_ui.st.started_at) {
                int dur = (int)((GetTickCount() - g_ui.st.started_at) / 1000);
                swprintf(tbuf, 24, L"%02d:%02d", dur / 60, dur % 60);
            }
            ui_text(dc, (RECT){ side_x + sd(18), r.top + sd(32), g_ui.w - sd(24), r.top + sd(58) },
                    tbuf, timerf, g_th.ink, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }
        {
            wchar_t mbuf[96];
            swprintf(mbuf, 96, L"%ls · %ls", ui_method_label(g_ui.transport), link_short_tag(rv.state));
            ui_text(dc, (RECT){ side_x + sd(18), r.top + sd(64), g_ui.w - sd(24), r.top + sd(84) },
                    mbuf, capf, g_th.ink_2, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
    }
    {
        RECT bl = { 0, r.bottom - 1, g_ui.w, r.bottom };
        ui_fill_round(dc, bl, 0, g_th.line, 255);
    }
}

/* ---------------------------------------------------------------- 01 接入 */
static void draw_lock_summary(HDC dc, int in_l, int in_r, int top)
{
    RECT box = { in_l, top, in_r, top + sd(150) };
    wchar_t host[256], port[32], media[64], ratebuf[48];
    int x = in_l + sd(12), y = top + sd(8);
    int lx, vx, i;
    ui_fill_round(dc, box, sd(6), g_th.paper_hi, 255);
    ui_stroke_round(dc, box, sd(6), g_th.line, 255, 1);
    trim_w(host, 256, g_ui.form_host);
    trim_w(port, 32, g_ui.form_port);
    trim_w(media, 32, g_ui.form_media);
    ui_text(dc, (RECT){ x, y, in_r - sd(10), y + sd(18) }, L"连接期间只读",
            ui_font(12, FW_NORMAL, 0), g_th.ink_3, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    y += sd(20);
    ui_fill_round(dc, (RECT){ x, y, in_r - sd(12), y + 1 }, 0, g_th.line, 255);
    y += sd(2);
    lx = x; vx = x + sd(88);
    {
        const wchar_t *labels[4] = { L"手机地址", L"控制端口", L"媒体端口", L"采样率 · 缓冲" };
        wchar_t values[4][256];
        wcsncpy(values[0], host[0] ? host : L"—", 255); values[0][255] = 0;
        wcsncpy(values[1], port[0] ? port : L"—", 255); values[1][255] = 0;
        wcsncpy(values[2], media[0] ? media : L"自动随机", 255); values[2][255] = 0;
        swprintf(ratebuf, 48, L"%d kHz · %d ms",
                 g_ui.seg_rate == 0 ? 48 : g_ui.seg_rate == 1 ? 16 : 8,
                 g_ui.buf_idx == 0 ? 26 : g_ui.buf_idx == 1 ? 60 : 120);
        wcsncpy(values[3], ratebuf, 255); values[3][255] = 0;
        for (i = 0; i < 4; i++) {
            int ry = y + i * sd(28);
            ui_text(dc, (RECT){ lx, ry, vx - sd(6), ry + sd(28) }, labels[i],
                    ui_font(14, FW_NORMAL, 0), g_th.ink_3, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            ui_text(dc, (RECT){ vx, ry, in_r - sd(12), ry + sd(28) }, values[i],
                    ui_font(14, FW_SEMIBOLD, 1), g_th.ink,
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            if (i < 3)
                ui_fill_round(dc, (RECT){ x, ry + sd(28), in_r - sd(12), ry + sd(29) }, 0, g_th.line, 255);
        }
    }
}

static void draw_direct_lock_summary(HDC dc, int in_l, int in_r, int top,
                                     const char *local_ipv4)
{
    RECT box = { in_l, top, in_r, top + sd(150) };
    UiDirectSummary s;
    int x = in_l + sd(12), y = top + sd(8);
    int lx, vx, i;
    ui_current_direct_summary(&s, local_ipv4);
    ui_fill_round(dc, box, sd(6), g_th.paper_hi, 255);
    ui_stroke_round(dc, box, sd(6), g_th.line, 255, 1);
    ui_text(dc, (RECT){ x, y, in_r - sd(10), y + sd(18) }, L"连接期间只读",
            ui_font(12, FW_NORMAL, 0), g_th.ink_3, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    y += sd(20);
    ui_fill_round(dc, (RECT){ x, y, in_r - sd(12), y + 1 }, 0, g_th.line, 255);
    y += sd(2);
    lx = x; vx = x + sd(88);
    {
        const wchar_t *labels[4] = { L"手机组名", L"口令", L"加入用网卡", L"本机 P2P 地址" };
        const wchar_t *values[4];
        values[0] = s.ssid; values[1] = s.pass_masked;
        values[2] = s.adapter; values[3] = s.local_ipv4;
        for (i = 0; i < 4; i++) {
            int ry = y + i * sd(28);
            ui_text(dc, (RECT){ lx, ry, vx - sd(6), ry + sd(28) }, labels[i],
                    ui_font(14, FW_NORMAL, 0), g_th.ink_3, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            ui_text(dc, (RECT){ vx, ry, in_r - sd(12), ry + sd(28) }, values[i],
                    ui_font(14, FW_SEMIBOLD, 1), g_th.ink,
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            if (i < 3)
                ui_fill_round(dc, (RECT){ x, ry + sd(28), in_r - sd(12), ry + sd(29) }, 0, g_th.line, 255);
        }
    }
}

static void draw_method_tabs(HDC dc, int in_l, int in_r, int top, int h)
{
    static const wchar_t *lb[4] = { L"Wi-Fi", L"无线直连", L"蓝牙", L"USB" };
    RECT frame = { g_lo.seg_trans[0].left, g_lo.seg_trans[0].top,
                   g_lo.seg_trans[3].right, g_lo.seg_trans[0].bottom };
    int cw = (in_r - in_l) / 4;
    int i;
    (void)h;
    ui_fill_round(dc, frame, sd(6), g_th.paper_hi, 255);
    for (i = 0; i < 4; i++) {
        RECT cell = { in_l + i * cw, top, in_l + (i + 1) * cw, top + sd(36) };
        int active = (g_ui.transport == i);
        int en = !ui_session_locked() || active;
        int hov = (g_ui.hover == ID_TRANS0 + i) && !active && !ui_session_locked();
        if (active) ui_fill_round(dc, cell, 0, g_th.paper, 255);
        else if (hov) ui_fill_round(dc, cell, 0, g_th.paper_low, 255);
        if (active)
            ui_fill_round(dc, (RECT){ cell.left + sd(1), cell.bottom - sd(2), cell.right - sd(1), cell.bottom }, 0, g_th.clay, 255);
        ui_text(dc, cell, lb[i], ui_font(14, active ? FW_SEMIBOLD : FW_NORMAL, 0),
                active ? g_th.ink : (en ? g_th.ink_2 : g_th.ink_3),
                DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    for (i = 1; i < 4; i++)
        ui_fill_round(dc, (RECT){ in_l + i * cw, top + 1, in_l + i * cw + 1, top + sd(36) - 1 }, 0, g_th.line, 255);
    ui_stroke_round(dc, frame, sd(6), g_th.line_2, 255, 1);
}

/* 蓝牙 / USB 连接期间的只读摘要（Wi-Fi 与无线直连各有自己的四行摘要）。 */
static void draw_compact_lock_summary(HDC dc)
{
    RECT box = g_lo.lock_box;
    UiSummaryRow rows[8];
    int i, real_n, n;
    int x = box.left + sd(12), y = box.top + sd(8);
    int lx, vx;
    memset(rows, 0, sizeof(rows));
    real_n = ui_current_lock_summary(rows, 8);
    n = real_n;
    if (n < 1) n = 1;
    if (n > 8) n = 8;
    ui_fill_round(dc, box, sd(6), g_th.paper_hi, 255);
    ui_stroke_round(dc, box, sd(6), g_th.line, 255, 1);
    ui_text(dc, (RECT){ x, y, box.right - sd(10), y + sd(18) }, L"连接期间只读",
            ui_font(12, FW_NORMAL, 0), g_th.ink_3, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    y += sd(20);
    ui_fill_round(dc, (RECT){ x, y, box.right - sd(12), y + 1 }, 0, g_th.line, 255);
    y += sd(2);
    lx = x; vx = x + sd(88);
    for (i = 0; i < n; i++) {
        int ry = y + i * sd(28);
        if (i < real_n) {
            ui_text(dc, (RECT){ lx, ry, vx - sd(6), ry + sd(28) }, rows[i].label,
                    ui_font(14, FW_NORMAL, 0), g_th.ink_3, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            ui_text(dc, (RECT){ vx, ry, box.right - sd(12), ry + sd(28) }, rows[i].value,
                    ui_font(14, FW_SEMIBOLD, 1), g_th.ink,
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
        if (i < n - 1)
            ui_fill_round(dc, (RECT){ x, ry + sd(28), box.right - sd(12), ry + sd(29) },
                          0, g_th.line, 255);
    }
}

/* ---- 蓝牙 / USB 接入小部件 ---- */
static int draw_eq_ascii(const wchar_t *w, const char *a)
{
    int i;
    if (!w || !a) return 0;
    for (i = 0; w[i] || a[i]; i++)
        if ((unsigned char)w[i] != (unsigned char)a[i]) return 0;
    return 1;
}

static void draw_notice_text(HDC dc, RECT box, const wchar_t *title, const wchar_t *body,
                             int warn, int moss_bar)
{
    int tx = box.left + sd(12);
    int bw = (box.right - box.left) - sd(24);
    COLORREF bg = warn ? g_th.bad_bg : g_th.paper_hi;
    COLORREF bar = warn ? g_th.bad : (moss_bar ? g_th.moss : g_th.line_2);
    ui_fill_round(dc, box, sd(4), bg, 255);
    ui_fill_round(dc, (RECT){ box.left, box.top, box.left + sd(2), box.bottom }, 0, bar, 255);
    ui_text(dc, (RECT){ tx, box.top + sd(10), box.right - sd(12), box.top + sd(32) }, title,
            ui_font(14, FW_SEMIBOLD, 0), g_th.ink,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    {
        int h = ui_text_wrap_h(body, bw, 14, FW_NORMAL, 0);
        ui_text(dc, (RECT){ tx, box.top + sd(32), box.right - sd(12), box.top + sd(32) + h },
                body, ui_font(14, FW_NORMAL, 0), g_th.ink_2,
                DT_LEFT | DT_TOP | DT_WORDBREAK);
    }
}

static void draw_radio_row(HDC dc, RECT r, const wchar_t *label, int selected,
                           int hovered, int mono)
{
    int cy = (r.top + r.bottom) / 2;
    RECT dot = { r.left + sd(4), cy - sd(7), r.left + sd(18), cy + sd(7) };
    int tx = r.left + sd(26);
    if (selected) ui_fill_round(dc, r, sd(4), g_th.paper_hi, 255);
    else if (hovered) ui_fill_round(dc, r, sd(4), g_th.paper_low, 255);
    ui_stroke_round(dc, dot, sd(7), selected ? g_th.clay : g_th.line_2, 255, 1);
    if (selected) {
        RECT in = { dot.left + sd(4), dot.top + sd(4), dot.right - sd(4), dot.bottom - sd(4) };
        ui_fill_round(dc, in, sd(3), g_th.clay, 255);
    }
    ui_text(dc, (RECT){ tx, r.top, r.right - sd(6), r.bottom }, label,
            ui_font(14, selected ? FW_SEMIBOLD : FW_NORMAL, mono), g_th.ink,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
}

static void draw_check_row(HDC dc, RECT r, const wchar_t *label, int on, int hovered)
{
    int cy = (r.top + r.bottom) / 2;
    RECT box = { r.left, cy - sd(8), r.left + sd(16), cy + sd(8) };
    if (hovered) ui_fill_round(dc, r, sd(4), g_th.paper_low, 255);
    ui_stroke_round(dc, box, sd(3), on ? g_th.clay : g_th.line_2, 255, 1);
    if (on) {
        ui_fill_round(dc, box, sd(3), g_th.clay, 255);
        ui_icon(dc, box, IC_CHECK, RGB(0xFF, 0xF8, 0xEF), 2);
    }
    ui_text(dc, (RECT){ box.right + sd(8), r.top, r.right, r.bottom }, label,
            ui_font(14, FW_NORMAL, 0), g_th.ink_2, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
}

static void draw_bt_access(HDC dc, const UiBluetoothView *bt, int in_l, int in_r, int inner)
{
    HFONT body = ui_font(14, FW_NORMAL, 0);
    HFONT cap = ui_font(12, FW_NORMAL, 0);
    if (g_ui.bt_count <= 0) {
        draw_notice_text(dc, g_lo.bt_notice, L"还没有已配对的手机",
            L"可能原因：手机还没在这台电脑的 Windows 蓝牙设置里配对。先到 设置 › 蓝牙和其他设备 配对手机，再回来点「重新检查」。MicLink 不会替你配对。",
            1, 0);
        draw_button04(dc, g_lo.btn_bt_settings, L"打开蓝牙设置", BTN04_SECONDARY, 1,
                      g_ui.hover == ID_BT_OPEN_SETTINGS, 14);
        draw_button04(dc, g_lo.btn_bt_recheck, L"重新检查", BTN04_SECONDARY, 1,
                      g_ui.hover == ID_BT_RECHECK, 14);
    } else {
        int i, n = g_lo.bt_dev_count;
        int top = g_lo.bt_dev[0].top - sd(22);
        ui_text(dc, (RECT){ in_l, top, in_l + sd(140), top + sd(22) }, L"已配对的手机",
                body, g_th.ink_2, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        ui_text(dc, (RECT){ in_l, top, in_r, top + sd(22) }, L"来自 Windows 蓝牙设备",
                cap, g_th.ink_3, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        for (i = 0; i < n && i < UI_BT_MAX_PAIRED; i++) {
            wchar_t label[256];
            int sel = !g_ui.bt_manual
                      && draw_eq_ascii(g_ui.form_bt_addr, g_ui.bt_devices[i].address);
            if (g_ui.bt_devices[i].name[0]) {
                wcsncpy(label, g_ui.bt_devices[i].name, 255);
                label[255] = 0;
            } else {
                int k = 0;
                const char *a = g_ui.bt_devices[i].address;
                for (; a[k] && k < 255; k++) label[k] = (wchar_t)(unsigned char)a[k];
                label[k] = 0;
            }
            draw_radio_row(dc, g_lo.bt_dev[i], label, sel, g_ui.hover == ID_BT_DEV0 + i, 0);
        }
        {
            const wchar_t *lh = g_ui.bt_manual
                ? L"列表里没有手机时，先在系统设置里配对并打开蓝牙。现在会使用下面的手动地址。"
                : L"列表里没有手机时，先在系统设置里配对并打开蓝牙。";
            int h = ui_text_wrap_h(lh, inner, 14, FW_NORMAL, 0);
            ui_text(dc, (RECT){ in_l, g_lo.bt_list_hint.top, in_r, g_lo.bt_list_hint.top + h },
                    lh, body, g_th.ink_3, DT_LEFT | DT_TOP | DT_WORDBREAK);
        }
        ui_text(dc, g_lo.btn_bt_recheck, L"重新检查", ui_font(14, FW_SEMIBOLD, 0),
                g_ui.hover == ID_BT_RECHECK ? g_th.ink : g_th.clay_ink,
                DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }

    /* 更多连接设置 */
    if (g_ui.hover == ID_ADV) ui_fill_round(dc, g_lo.btn_adv, sd(4), g_th.paper_low, 255);
    ui_text(dc, g_lo.btn_adv, L"更多连接设置", ui_font(14, FW_SEMIBOLD, 0), g_th.ink_2,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    ui_text(dc, g_lo.btn_adv, g_ui.advanced_open ? L"−" : L"+", ui_font(16, FW_NORMAL, 0),
            g_th.ink_2, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    if (g_ui.advanced_open) {
        draw_check_row(dc, g_lo.btn_bt_manual, L"改用手动输入 12 位蓝牙地址", g_ui.bt_manual,
                       g_ui.hover == ID_BT_MANUAL);
        if (g_ui.bt_manual) {
            RECT eb = g_lo.ed_bt;
            ui_text(dc, (RECT){ in_l, eb.top - sd(22), in_l + sd(120), eb.top }, L"蓝牙地址",
                    body, g_th.ink_2, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            ui_text(dc, (RECT){ in_l, eb.top - sd(22), in_r, eb.top }, L"12 位十六进制",
                    cap, g_th.ink_3, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
            draw_input_box(dc, eb, has_focus(g_ui.edit_bt));
            if (bt->manual_error[0]) {
                int eh = ui_text_wrap_h(bt->manual_error, inner, 14, FW_NORMAL, 0);
                ui_text(dc, (RECT){ in_l, eb.bottom + sd(4), in_r, eb.bottom + sd(4) + eh },
                        bt->manual_error, body, g_th.bad, DT_LEFT | DT_TOP | DT_WORDBREAK);
            }
        }
        {
            const wchar_t *ah = L"平时从已配对设备里选就好。只有列表里找不到时，才需要手动地址。";
            int h = ui_text_wrap_h(ah, inner, 14, FW_NORMAL, 0);
            ui_text(dc, (RECT){ in_l, g_lo.bt_adv_hint.top, in_r, g_lo.bt_adv_hint.top + h },
                    ah, body, g_th.ink_3, DT_LEFT | DT_TOP | DT_WORDBREAK);
        }
    }
}

static void draw_usb_access(HDC dc, const UiUsbView *usv, int in_l, int in_r, int inner)
{
    HFONT body = ui_font(14, FW_NORMAL, 0);
    HFONT cap = ui_font(12, FW_NORMAL, 0);
    if (usv->state == UI_USB_MULTI) {
        int i, n = g_lo.usb_dev_count;
        int top = g_lo.usb_dev[0].top - sd(22);
        wchar_t note[64];
        ui_text(dc, (RECT){ in_l, top, in_l + sd(100), top + sd(22) }, L"选择手机",
                body, g_th.ink_2, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        swprintf(note, 64, L"检测到 %d 台", g_ui.usb_probe.count);
        ui_text(dc, (RECT){ in_l, top, in_r, top + sd(22) }, note, cap, g_th.ink_3,
                DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        for (i = 0; i < n && i < UI_USB_MAX_DEVICES; i++) {
            wchar_t label[UI_USB_SERIAL_MAX];
            int k = 0;
            const char *a = g_ui.usb_probe.serials[i];
            for (; a[k] && k < UI_USB_SERIAL_MAX - 1; k++) label[k] = (wchar_t)(unsigned char)a[k];
            label[k] = 0;
            draw_radio_row(dc, g_lo.usb_dev[i], label,
                           draw_eq_ascii(g_ui.form_usb_serial, a),
                           g_ui.hover == ID_USB_DEV0 + i, 1);
        }
        {
            int h = ui_text_wrap_h(usv->detail, inner, 14, FW_NORMAL, 0);
            ui_text(dc, (RECT){ in_l, g_lo.usb_hint.top, in_r, g_lo.usb_hint.top + h },
                    usv->detail, body, g_th.ink_3, DT_LEFT | DT_TOP | DT_WORDBREAK);
        }
        draw_button04(dc, g_lo.btn_usb_recheck, L"重新检查", BTN04_SECONDARY, 1,
                      g_ui.hover == ID_USB_RECHECK, 14);
        return;
    }
    {
        int warn = (usv->state == UI_USB_NO_ADB || usv->state == UI_USB_UNAUTHORIZED
                    || usv->state == UI_USB_NO_DEVICE);
        int moss = (usv->state == UI_USB_ONE);
        draw_notice_text(dc, g_lo.usb_notice, usv->title, usv->detail, warn, moss);
        if (usv->state == UI_USB_NO_ADB) {
            draw_button04(dc, g_lo.btn_usb_recheck, L"重新检查", BTN04_SECONDARY, 1,
                          g_ui.hover == ID_USB_RECHECK, 14);
            draw_button04(dc, g_lo.btn_usb_help, L"怎么准备 ADB", BTN04_SECONDARY, 1,
                          g_ui.hover == ID_USB_HELP, 14);
        } else if (usv->state != UI_USB_CHECKING) {
            draw_button04(dc, g_lo.btn_usb_recheck, L"重新检查", BTN04_SECONDARY, 1,
                          g_ui.hover == ID_USB_RECHECK, 14);
        }
        if (usv->state == UI_USB_NO_ADB && g_ui.usb_help_open
            && !IsRectEmpty(&g_lo.usb_help_body)) {
            static const wchar_t *help =
                L"1. 下载 Google Platform-Tools 的 Windows 版，解压到一个完整目录，不要挪走里面的 DLL。\n"
                L"2. 把目录加入 PATH；或者把 adb.exe 和配套 DLL 放到 MicLink 同目录。\n"
                L"3. 回到这里点「重新检查」。";
            RECT hb = g_lo.usb_help_body;
            int h = ui_text_wrap_h(help, (hb.right - hb.left) - sd(20), 14, FW_NORMAL, 0);
            ui_fill_round(dc, hb, sd(4), g_th.paper_low, 255);
            ui_text(dc, (RECT){ hb.left + sd(10), hb.top + sd(10), hb.right - sd(10), hb.top + sd(30) },
                    L"准备 ADB（只需一次）", ui_font(14, FW_SEMIBOLD, 0), g_th.ink,
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            ui_text(dc, (RECT){ hb.left + sd(10), hb.top + sd(30), hb.right - sd(10), hb.top + sd(30) + h },
                    help, body, g_th.ink_2, DT_LEFT | DT_TOP | DT_WORDBREAK);
        }
    }
}

void ui_draw_access(HDC dc)
{
    RECT col = g_lo.col_access;
    int in_l = col.left + sd(UI_COL_PAD), in_r = col.right - sd(UI_COL_PAD);
    int inner = in_r - in_l;
    int dy;
    UiStateInput st;
    UiWifiValidation v;
    UiDirectValidation dv;
    UiBluetoothView bt;
    UiUsbView usv;
    UiErrorView ev;
    UiPrimaryView pv;
    HFONT body = ui_font(14, FW_NORMAL, 0);
    HFONT cap = ui_font(12, FW_NORMAL, 0);

    ui_state_input(&st);
    ui_current_wifi_validation(&v);
    ui_current_direct_validation(&dv);
    ui_current_bt_view(&bt);
    ui_current_usb_view(&usv);
    ui_primary_view_full(&st, &v, &dv, &bt, &usv, &pv);

    dy = draw_panel_head(dc, col, L"01", L"接入", L"手机先开始，电脑再连接");
    draw_method_tabs(dc, in_l, in_r, dy, sd(36));
    dy += sd(36) + sd(12);

    if (g_ui.transport == TRANSPORT_MODE_DIRECT) {
        if (!ui_session_locked()) {
            const wchar_t *wps_hint =
                L"点此选择手机并发起 WPS 配对；需在手机上点“连接”确认。";
            int wh = ui_text_wrap_h(wps_hint, inner, 14, FW_NORMAL, 0);
            draw_button04(dc, g_lo.btn_wps, L"WPS 配对（免口令）", BTN04_SECONDARY,
                          1, g_ui.hover == ID_WPS, 15);
            dy += sd(40) + sd(6);
            ui_text(dc, (RECT){ in_l, dy, in_r, dy + wh }, wps_hint, body, g_th.ink_3,
                    DT_LEFT | DT_TOP | DT_WORDBREAK);
            dy += wh + sd(8);
            draw_button04(dc, g_lo.btn_wps_manual,
                          g_ui.direct_manual_open ? L"收起口令加入"
                                                  : L"使用组名与口令加入（备用）",
                          BTN04_GHOST, 1, g_ui.hover == ID_WPS_MANUAL, 14);
            dy += sd(30) + sd(4);
        }
        if (ui_session_locked()) {
            draw_direct_lock_summary(dc, in_l, in_r, dy, st.direct_local_ipv4);
            dy += sd(150) + sd(6);
            ui_text(dc, (RECT){ in_l, dy, in_r, dy + sd(22) }, L"输入已锁定，断开或取消后可以修改。",
                    body, g_th.ink_3, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            dy += sd(22) + sd(4);
        } else if (g_ui.direct_manual_open) {
            int selidx = ui_direct_selected_index();
            int cnt = ui_direct_adapter_count();
            int i;
            if (cnt > 8) cnt = 8;
            if (cnt < 0) cnt = 0;

            /* 组名 */
            ui_text(dc, (RECT){ in_l, dy, in_l + sd(80), dy + sd(22) }, L"组名", body, g_th.ink_2,
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            ui_text(dc, (RECT){ in_l, dy, in_r, dy + sd(22) }, L"手机无线直连页面显示", cap, g_th.ink_3,
                    DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
            dy += sd(22);
            draw_input_box(dc, g_lo.ed_ssid, has_focus(g_ui.edit_ssid));
            dy += sd(38) + sd(4);
            if (dv.ssid_error[0]) {
                ui_text(dc, (RECT){ in_l, dy, in_r, dy + sd(20) }, dv.ssid_error, body, g_th.bad,
                        DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                dy += sd(20);
            } else dy += sd(2);

            /* 口令 + 显示/隐藏 */
            ui_text(dc, (RECT){ in_l, dy, in_l + sd(80), dy + sd(22) }, L"口令", body, g_th.ink_2,
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            ui_text(dc, (RECT){ in_l, dy, in_r, dy + sd(22) }, L"手机建组时显示", cap, g_th.ink_3,
                    DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
            dy += sd(22);
            draw_input_box(dc, g_lo.ed_pass, has_focus(g_ui.edit_pass));
            {
                int hov = g_ui.hover == ID_PASS_TOGGLE;
                ui_fill_round(dc, g_lo.btn_pass, sd(5), hov ? g_th.paper_low : g_th.paper_hi, 255);
                ui_stroke_round(dc, g_lo.btn_pass, sd(5), g_th.line_2, 255, 1);
                ui_text(dc, g_lo.btn_pass, g_ui.direct_show_pass ? L"隐藏" : L"显示",
                        ui_font(14, FW_NORMAL, 0), g_th.ink_2,
                        DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }
            dy += sd(38) + sd(4);
            if (dv.pass_error[0]) {
                ui_text(dc, (RECT){ in_l, dy, in_r, dy + sd(20) }, dv.pass_error, body, g_th.bad,
                        DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                dy += sd(20);
            } else dy += sd(2);

            /* 本机无线网卡候选（不可选的行也列出并写明原因） */
            ui_text(dc, (RECT){ in_l, dy, in_r, dy + sd(22) }, L"用哪块无线网卡加入", body, g_th.ink_2,
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            dy += sd(22);
            if (cnt == 0) {
                const wchar_t *msg = L"没有检测到可列出的无线或有线网卡；请确认网卡已启用。";
                int h = ui_text_wrap_h(msg, inner, 14, FW_NORMAL, 0);
                ui_text(dc, (RECT){ in_l, dy, in_r, dy + sd(44) }, msg, body, g_th.ink_3,
                        DT_LEFT | DT_TOP | DT_WORDBREAK);
                (void)h;
                dy += sd(44) + sd(4);
            }
            for (i = 0; i < cnt; i++) {
                UiDirectAdapter a;
                RECT row = g_lo.adapter_rows[i];
                wchar_t status[220];
                int selectable, selected, hov;
                ui_direct_adapter_get(i, &a);
                selectable = ui_direct_adapter_selectable(&a);
                selected = (i == selidx) && selectable;
                hov = (g_ui.hover == ID_ADAPTER0 + i) && selectable;
                if (selected) {
                    ui_fill_round(dc, row, sd(5), g_th.paper_hi, 255);
                    ui_stroke_round(dc, row, sd(5), g_th.clay, 255, 1);
                } else if (hov) {
                    ui_fill_round(dc, row, sd(5), g_th.paper_low, 255);
                }
                {
                    RECT radio = { row.left + sd(10), row.top + sd(8),
                                   row.left + sd(24), row.top + sd(22) };
                    ui_stroke_round(dc, radio, sd(7),
                                    selected ? g_th.clay : g_th.line_2, 255, 1);
                    if (selected) {
                        RECT dot = { radio.left + sd(4), radio.top + sd(4),
                                     radio.right - sd(4), radio.bottom - sd(4) };
                        ui_fill_round(dc, dot, sd(3), g_th.clay, 255);
                    }
                }
                ui_text(dc, (RECT){ row.left + sd(30), row.top + sd(3),
                                    row.right - sd(8), row.top + sd(25) }, a.name,
                        ui_font(14, selected ? FW_SEMIBOLD : FW_NORMAL, 0),
                        selectable ? g_th.ink : g_th.ink_3,
                        DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                ui_direct_adapter_status(&a, status, 220);
                ui_text(dc, (RECT){ row.left + sd(30), row.top + sd(23),
                                    row.right - sd(8), row.top + sd(43) }, status,
                        ui_font(12, FW_NORMAL, 0),
                        !selectable ? g_th.bad
                                    : (a.band == UI_DIRECT_BAND_24_ONLY ? g_th.clay_ink : g_th.ink_3),
                        DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                dy += sd(46) + sd(4);
            }
            /* 选中网卡的频段说明 + 固定提示 */
            {
                wchar_t note[320];
                int h;
                note[0] = 0;
                if (selidx >= 0) {
                    UiDirectAdapter sel;
                    ui_direct_adapter_get(selidx, &sel);
                    ui_direct_adapter_note(&sel, note, 320);
                }
                if (note[0]) {
                    h = ui_text_wrap_h(note, inner, 14, FW_NORMAL, 0);
                    ui_text(dc, (RECT){ in_l, dy, in_r, dy + h }, note, body, g_th.ink_2,
                            DT_LEFT | DT_TOP | DT_WORDBREAK);
                    dy += h + sd(4);
                }
                h = ui_text_wrap_h(ui_direct_hint_text(), inner, 14, FW_NORMAL, 0);
                ui_text(dc, (RECT){ in_l, dy, in_r, dy + h }, ui_direct_hint_text(), body, g_th.ink_3,
                        DT_LEFT | DT_TOP | DT_WORDBREAK);
                dy += h + sd(6);
            }
        }
    } else if (ui_session_locked()) {
        if (g_ui.transport == TRANSPORT_MODE_WIFI) {
            draw_lock_summary(dc, in_l, in_r, dy);
            dy += sd(150) + sd(6);
            ui_text(dc, (RECT){ in_l, dy, in_r, dy + sd(22) }, L"输入已锁定，断开或取消后可以修改。",
                    body, g_th.ink_3, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            dy += sd(22) + sd(4);
        } else {
            draw_compact_lock_summary(dc);
            ui_text(dc, (RECT){ in_l, g_lo.lock_box.bottom + sd(6), in_r,
                                g_lo.lock_box.bottom + sd(6) + sd(22) },
                    L"输入已锁定，断开或取消后可以修改。",
                    body, g_th.ink_3, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
    } else if (g_ui.transport == TRANSPORT_MODE_WIFI) {
        /* 手机地址（主输入） */
        ui_text(dc, (RECT){ in_l, dy, in_l + sd(120), dy + sd(22) }, L"手机地址", body, g_th.ink_2,
                DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        ui_text(dc, (RECT){ in_l, dy, in_r, dy + sd(22) }, L"手机 Wi-Fi 页面显示", cap, g_th.ink_3,
                DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        dy += sd(22);
        draw_input_box(dc, g_lo.ed_host, has_focus(g_ui.edit_host));
        dy += sd(38) + sd(4);
        if (v.host_error[0]) {
            ui_text(dc, (RECT){ in_l, dy, in_r, dy + sd(20) }, v.host_error, body, g_th.bad,
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            dy += sd(20);
        } else dy += sd(2);
        ui_text(dc, (RECT){ in_l, dy, in_r, dy + sd(22) }, L"手机先停在等待画面，两边同一网络。",
                body, g_th.ink_3, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        dy += sd(22) + sd(2);

        /* 更多连接设置 */
        if (g_ui.hover == ID_ADV) ui_fill_round(dc, g_lo.btn_adv, sd(4), g_th.paper_low, 255);
        ui_text(dc, (RECT){ in_l, dy, in_r - sd(24), dy + sd(28) }, L"更多连接设置",
                ui_font(14, FW_SEMIBOLD, 0), g_th.ink_2, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        ui_text(dc, (RECT){ in_r - sd(20), dy, in_r, dy + sd(28) }, g_ui.advanced_open ? L"−" : L"+",
                ui_font(16, FW_NORMAL, 0), g_th.ink_2, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        dy += sd(28) + sd(4);

        if (g_ui.advanced_open) {
            int half = (inner - sd(8)) / 2;
            ui_text(dc, (RECT){ in_l, dy, in_l + half, dy + sd(22) }, L"控制端口", body, g_th.ink_2,
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            ui_text(dc, (RECT){ in_l + half + sd(8), dy, in_l + half + sd(8) + sd(62), dy + sd(22) },
                    L"媒体端口", body, g_th.ink_2, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            ui_text(dc, (RECT){ in_l + half + sd(8) + sd(62), dy, in_r, dy + sd(22) },
                    L"留空随机", cap, g_th.ink_3, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
            dy += sd(22);
            draw_input_box(dc, g_lo.ed_port, has_focus(g_ui.edit_port));
            draw_input_box(dc, g_lo.ed_media, has_focus(g_ui.edit_media));
            dy += sd(36) + sd(3);
            if (v.port_error[0]) {
                wchar_t e[180];
                swprintf(e, 180, L"控制端口：%ls", v.port_error);
                ui_text(dc, (RECT){ in_l, dy, in_r, dy + sd(20) }, e, body, g_th.bad,
                        DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                dy += sd(20);
            }
            if (v.media_error[0]) {
                wchar_t e[180];
                swprintf(e, 180, L"媒体端口：%ls", v.media_error);
                ui_text(dc, (RECT){ in_l, dy, in_r, dy + sd(20) }, e, body, g_th.bad,
                        DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                dy += sd(20);
            }
            if (v.port_error[0] || v.media_error[0]) dy += sd(3);

            /* 采样率 / 缓冲：三选一分段（在「更多连接设置」内） */
            {
                static const wchar_t *rl[3] = { L"48 kHz", L"16 kHz", L"8 kHz" };
                static const wchar_t *bl[3] = { L"26 ms", L"60 ms", L"120 ms" };
                int i, row;
                for (row = 0; row < 2; row++) {
                    RECT *rs = row == 0 ? g_lo.seg_rate : g_lo.seg_buf;
                    const wchar_t *const *lb = row == 0 ? rl : bl;
                    int active = row == 0 ? g_ui.seg_rate : g_ui.buf_idx;
                    int base_id = row == 0 ? ID_RATE0 : ID_BUF0;
                    RECT frame = { rs[0].left, rs[0].top, rs[2].right, rs[0].bottom };
                    ui_text(dc, (RECT){ in_l, frame.top, rs[0].left - sd(6), frame.bottom },
                            row == 0 ? L"采样率" : L"缓冲", body, g_th.ink_2,
                            DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                    ui_fill_round(dc, frame, sd(5), g_th.paper_hi, 255);
                    for (i = 0; i < 3; i++) {
                        RECT cell = rs[i];
                        int on = (i == active);
                        if (on) ui_fill_round(dc, cell, sd(5), g_th.clay, 255);
                        else if (g_ui.hover == base_id + i) ui_fill_round(dc, cell, sd(4), g_th.paper_low, 255);
                        ui_text(dc, cell, lb[i], ui_font(14, on ? FW_SEMIBOLD : FW_NORMAL, 1),
                                on ? RGB(0xFF, 0xF8, 0xEF) : g_th.ink_2,
                                DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                    }
                    for (i = 1; i < 3; i++)
                        ui_fill_round(dc, (RECT){ rs[i].left, frame.top + 1, rs[i].left + 1, frame.bottom - 1 }, 0, g_th.line, 255);
                    ui_stroke_round(dc, frame, sd(5), g_th.line_2, 255, 1);
                    dy += sd(30) + sd(6);
                }
            }
            ui_text(dc, (RECT){ in_l, dy, in_r, dy + sd(20) }, L"启动条件：改动在下一次连接时生效。",
                    body, g_th.ink_3, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            dy += sd(20) + sd(4);
        }
    } else if (g_ui.transport == TRANSPORT_MODE_BLUETOOTH) {
        draw_bt_access(dc, &bt, in_l, in_r, inner);
    } else if (g_ui.transport == TRANSPORT_MODE_USB) {
        draw_usb_access(dc, &usv, in_l, in_r, inner);
    } else {
        const wchar_t *msg = L"这个连接方式的 04 接入将在后续步骤提供。当前版本先完成 Wi-Fi 主链路，请切回 Wi-Fi 继续。";
        int h = ui_text_wrap_h(msg, inner, 14, FW_NORMAL, 0);
        ui_text(dc, (RECT){ in_l, dy, in_r, dy + h }, msg, body, g_th.ink_2,
                DT_LEFT | DT_TOP | DT_WORDBREAK);
    }

    /* 就地错误（事实 / 可能原因 / 下一步；原始码只在排查里） */
    if (!g_ui.running && st.has_error) {
        int tx = in_l + sd(12);
        if (g_ui.transport == TRANSPORT_MODE_DIRECT) {
            UiErrorCopy ec;
            RECT box = { in_l, dy, in_r, dy + sd(150) };
            wchar_t nextline[320];
            if (g_ui.error_kind) {
                UiErrorView evx;
                ui_current_error_view(&evx);
                wcsncpy(ec.fact, evx.fact, 191); ec.fact[191] = 0;
                wcsncpy(ec.cause, evx.cause, 191); ec.cause[191] = 0;
                wcsncpy(ec.next, evx.next, 223); ec.next[223] = 0;
            } else {
                ui_direct_error_view(g_ui.direct_error, &ec);
            }
            ui_fill_round(dc, box, sd(4), g_th.bad_bg, 255);
            ui_fill_round(dc, (RECT){ in_l, dy, in_l + sd(2), dy + sd(150) }, 0, g_th.bad, 255);
            ui_text(dc, (RECT){ tx, dy + sd(6), in_r - sd(8), dy + sd(28) }, ec.fact,
                    ui_font(14, FW_SEMIBOLD, 0), g_th.ink,
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            ui_text(dc, (RECT){ tx, dy + sd(28), in_r - sd(8), dy + sd(72) }, ec.cause,
                    body, g_th.ink_2, DT_LEFT | DT_TOP | DT_WORDBREAK);
            swprintf(nextline, 320, L"下一步：%ls", ec.next);
            ui_text(dc, (RECT){ tx, dy + sd(72), in_r - sd(8), dy + sd(116) }, nextline,
                    body, g_th.ink_2, DT_LEFT | DT_TOP | DT_WORDBREAK);
            ui_text(dc, g_lo.btn_error_diag, L"查看排查", ui_font(14, FW_SEMIBOLD, 0),
                    g_ui.hover == ID_ERROR_DIAG ? g_th.ink : g_th.clay_ink,
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            dy += sd(150) + sd(8);
        } else {
            RECT box = g_lo.err_box;
            int ew = inner - sd(24);
            int y;
            ui_current_error_view(&ev);
            ui_fill_round(dc, box, sd(4), g_th.bad_bg, 255);
            ui_fill_round(dc, (RECT){ in_l, box.top, in_l + sd(2), box.bottom }, 0, g_th.bad, 255);
            ui_text(dc, (RECT){ tx, box.top + sd(8), in_r - sd(8), box.top + sd(30) }, L"这里没有成功",
                    ui_font(14, FW_SEMIBOLD, 0), g_th.ink, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            y = box.top + sd(30);
            {
                int h = ui_text_wrap_h(ev.fact, ew, 14, FW_NORMAL, 0);
                ui_text(dc, (RECT){ tx, y, in_r - sd(12), y + h }, ev.fact, body, g_th.ink_2,
                        DT_LEFT | DT_TOP | DT_WORDBREAK);
                y += h + sd(2);
            }
            {
                int h = ui_text_wrap_h(ev.cause, ew, 14, FW_NORMAL, 0);
                ui_text(dc, (RECT){ tx, y, in_r - sd(12), y + h }, ev.cause, body, g_th.ink_2,
                        DT_LEFT | DT_TOP | DT_WORDBREAK);
                y += h + sd(2);
            }
            {
                int h = ui_text_wrap_h(ev.next, ew, 14, FW_NORMAL, 0);
                ui_text(dc, (RECT){ tx, y, in_r - sd(12), y + h }, ev.next, body, g_th.ink_2,
                        DT_LEFT | DT_TOP | DT_WORDBREAK);
            }
            ui_text(dc, g_lo.btn_error_diag, L"查看排查", ui_font(14, FW_SEMIBOLD, 0),
                    g_ui.hover == ID_ERROR_DIAG ? g_th.ink : g_th.clay_ink,
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }
    }

    /* 唯一主操作 + 门控/辅助句 */
    if (!IsRectEmpty(&g_lo.btn_conn)) {
        draw_button04(dc, g_lo.btn_conn, pv.label,
                      (pv.action == UI_ACT_DISCONNECT || pv.action == UI_ACT_CANCEL)
                          ? BTN04_SECONDARY : BTN04_PRIMARY,
                      pv.enabled, g_ui.hover == ID_CONN, 16);
        {
            const wchar_t *line = pv.guard[0] ? pv.guard : pv.helper;
            if (line[0]) {
                int gy = g_lo.btn_conn.bottom + sd(6);
                int h = ui_text_wrap_h(line, inner, 14, FW_NORMAL, 0);
                ui_text(dc, (RECT){ in_l, gy, in_r, gy + h }, line, body,
                        pv.guard[0] ? g_th.clay_ink : g_th.ink_3,
                        DT_LEFT | DT_TOP | DT_WORDBREAK);
            }
        }
    }
}

/* ---------------------------------------------------------------- 02 通道 */
static void draw_seg_fill(HDC dc, RECT area, int pm, COLORREF c)
{
    int w = area.right - area.left;
    RECT fr = area;
    if (pm < 0) pm = 0;
    if (pm > 1000) pm = 1000;
    fr.right = area.left + w * pm / 1000;
    if (fr.right > fr.left) ui_fill_round(dc, fr, 0, c, 255);
}

void ui_draw_channel(HDC dc)
{
    RECT col = g_lo.col_channel;
    int in_l = col.left + sd(UI_COL_PAD), in_r = col.right - sd(UI_COL_PAD);
    int inner = in_r - in_l;
    int dy;
    UiStateInput st;
    UiChannelView cv;
    wchar_t gv[48];
    HFONT body = ui_font(14, FW_NORMAL, 0);
    HFONT cap = ui_font(12, FW_NORMAL, 0);

    ui_state_input(&st);
    ui_channel_view(&st, ui_meter_phone_db(), ui_meter_signal_db(), ui_meter_peak_db(), &cv);

    /* 通道栏淡底 */
    {
        RECT well = { col.left, g_lo.console_clip.top, col.right, g_lo.console_clip.bottom };
        ui_fill_round(dc, well, 0, g_th.well, 255);
    }
    dy = draw_panel_head(dc, col, L"02", L"通道", L"主表在本地静音之前");

    /* 来自手机 */
    {
        HFONT namef = ui_font(14, FW_NORMAL, 0);
        HFONT valf = ui_font(14, FW_NORMAL, 1);
        int nw = ui_measure_text(L"来自手机", namef);
        int tw = ui_measure_text(L"本地增益前", cap);
        int vw = ui_measure_text(cv.from_text, valf);
        int bx0, bx1;
        ui_text(dc, (RECT){ in_l, dy, in_l + nw + sd(2), dy + sd(28) }, L"来自手机", namef, g_th.ink_2,
                DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        ui_text(dc, (RECT){ in_l + nw + sd(7), dy, in_l + nw + sd(7) + tw + sd(2), dy + sd(28) },
                L"本地增益前", cap, g_th.ink_3, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        ui_text(dc, (RECT){ in_r - vw - sd(2), dy, in_r, dy + sd(28) }, cv.from_text, valf,
                cv.from_known ? g_th.ink_2 : g_th.ink_3, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        bx0 = in_l + nw + sd(7) + tw + sd(8);
        bx1 = in_r - vw - sd(8);
        if (bx1 > bx0 + sd(8)) {
            RECT track = { bx0, dy + sd(12), bx1, dy + sd(16) };
            ui_fill_round(dc, track, sd(2), g_th.paper_low, 255);
            draw_seg_fill(dc, track, cv.from_bar_pm, g_th.moss);
        }
        ui_fill_round(dc, (RECT){ in_l, dy + sd(30), in_r, dy + sd(31) }, 0, g_th.line, 255);
    }
    dy += sd(34);

    /* 44px 主读数 + unit + flag */
    {
        HFONT big = ui_font(44, FW_SEMIBOLD, 1);
        int sw = ui_measure_text(cv.signal_text, big);
        int uw = ui_measure_text(L"dBFS", cap);
        int ux;
        ui_text(dc, (RECT){ in_l, dy, in_l + sw + sd(8), dy + sd(50) }, cv.signal_text, big,
                cv.signal_known ? g_th.ink : g_th.ink_3, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        ux = in_l + sw + sd(8);
        ui_text(dc, (RECT){ ux, dy + sd(23), ux + uw + sd(2), dy + sd(42) }, L"dBFS", cap,
                g_th.ink_3, DT_LEFT | DT_BOTTOM | DT_SINGLELINE);
        if (cv.flag_on) {
            HFONT ff = ui_font(12, FW_SEMIBOLD, 0);
            int fw = ui_measure_text(cv.signal_flag, ff) + sd(12);
            RECT fr = { ux + uw + sd(12), dy + sd(22), ux + uw + sd(12) + fw, dy + sd(42) };
            if (fr.right > in_r) { fr.left = in_r - fw; fr.right = in_r; }
            ui_fill_round(dc, fr, sd(3), g_th.clay_bg, 255);
            ui_text(dc, fr, cv.signal_flag, ff, g_th.clay_ink, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
    }
    dy += sd(50);

    /* 刻度尺 -60…0 dBFS，目标带 −18…−6 */
    {
        RECT ruler = { in_l, dy, in_r, dy + sd(14) };
        int w = ruler.right - ruler.left;
        RECT zone = { in_l + w * 70 / 100, ruler.top, in_l + w * 90 / 100, ruler.bottom };
        RECT inner_r = { ruler.left + 1, ruler.top + 1, ruler.right - 1, ruler.bottom - 1 };
        ui_fill_round(dc, ruler, sd(2), g_th.paper_low, 255);
        ui_fill_round(dc, zone, 0, g_th.moss_bg, 255);
        draw_seg_fill(dc, inner_r, cv.signal_bar_pm, g_th.ink);
        if (cv.peak_bar_pm > 0) {
            int px = ruler.left + w * cv.peak_bar_pm / 1000;
            ui_line(dc, px, ruler.top, px, ruler.bottom, g_th.ink_2, 2.0, 255);
        }
        {
            int k;
            for (k = 1; k < 5; k++) {
                int tx = ruler.left + w * k * 20 / 100;
                ui_line(dc, tx, ruler.top, tx, ruler.bottom, g_th.line_2, 1.0, 255);
            }
        }
        ui_stroke_round(dc, ruler, sd(2), g_th.line, 255, 1);
        dy += sd(14) + sd(2);
        {
            static const wchar_t *ax[6] = { L"-60", L"-48", L"-36", L"-24", L"-12", L"0" };
            HFONT af = ui_font(12, FW_NORMAL, 1);
            int k;
            for (k = 0; k < 6; k++) {
                int cx = in_l + w * k * 20 / 100;
                UINT fmt = k == 0 ? DT_LEFT : (k == 5 ? DT_RIGHT : DT_CENTER);
                RECT ar = { cx - sd(24), dy, cx + sd(24), dy + sd(18) };
                if (k == 0) ar.left = in_l;
                if (k == 5) ar.right = in_r;
                ui_text(dc, ar, ax[k], af, g_th.ink_3, fmt | DT_VCENTER | DT_SINGLELINE);
            }
        }
        dy += sd(18);
    }

    /* 读数说明行：信号电平 · 本地静音前 / 峰值 */
    ui_text(dc, (RECT){ in_l, dy, in_l + sd(190), dy + sd(22) }, L"信号电平 · 本地静音前", body,
            g_th.ink_2, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    ui_text(dc, (RECT){ in_l, dy, in_r, dy + sd(22) }, cv.peak_text, ui_font(12, FW_NORMAL, 1),
            g_th.ink_2, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    dy += sd(22);

    /* 随状态换句的说明 */
    {
        int nh = ui_text_wrap_h(cv.note, inner, 14, FW_NORMAL, 0);
        ui_text(dc, (RECT){ in_l, dy, in_r, dy + nh }, cv.note, body,
                cv.note_strong ? g_th.clay_ink : g_th.ink_2, DT_LEFT | DT_TOP | DT_WORDBREAK);
        dy += nh + sd(8);
    }

    /* 本地增益（实时生效） */
    ui_gain_value_text(gv, 48, g_ui.gain_db10);
    ui_text(dc, (RECT){ in_l, dy, in_l + sd(100), dy + sd(22) }, L"本地增益", body, g_th.ink_2,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    ui_text(dc, (RECT){ in_l, dy, in_r, dy + sd(22) }, gv, ui_font(14, FW_NORMAL, 1), g_th.ink,
            DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    dy += sd(22);
    {
        RECT sr = g_lo.slider;
        int pos = ui_gain_pos(g_ui.gain_db10);
        int w = sr.right - sr.left;
        int cx = sr.left + w * pos / 1000;
        RECT track = { sr.left, sr.top + sd(6), sr.right, sr.top + sd(12) };
        RECT fillr = { sr.left, track.top, cx, track.bottom };
        RECT thumb = { cx - sd(8), sr.top + sd(1), cx + sd(8), sr.top + sd(17) };
        ui_fill_round(dc, track, sd(3), g_th.paper_low, 255);
        if (fillr.right > fillr.left) ui_fill_round(dc, fillr, sd(3), g_th.clay, 255);
        ui_fill_round(dc, thumb, sd(8), g_th.paper_hi, 255);
        ui_stroke_round(dc, thumb, sd(8), g_th.ink_2, 255, 1);
        if (g_ui.drag_slider) draw_focus(dc, thumb);
    }
    dy += sd(18) + sd(6);

    /* 扩展增益 + 量程提示 */
    {
        int bx = in_l, by = dy + sd(4), bsz = sd(16);
        RECT cb = { bx, by, bx + bsz, by + bsz };
        ui_fill_round(dc, cb, sd(3), g_ui.gain_ext ? g_th.clay : g_th.paper_hi, 255);
        ui_stroke_round(dc, cb, sd(3), g_ui.gain_ext ? g_th.clay : g_th.line_2, 255, 1);
        if (g_ui.gain_ext) ui_icon(dc, cb, IC_CHECK, RGB(0xFF, 0xF8, 0xEF), 1);
        ui_text(dc, (RECT){ bx + bsz + sd(6), dy, in_r, dy + sd(24) }, L"扩展增益",
                body, g_th.ink, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        {
            wchar_t note[64];
            int hot = g_ui.gain_db10 > 30;
            if (hot) swprintf(note, 64, L"上限 +%d.0 dB · 输入大时会削波", g_ui.gain_ext ? 14 : 6);
            else swprintf(note, 64, L"上限 +%d.0 dB（%d%%）", g_ui.gain_ext ? 14 : 6, g_ui.gain_ext ? 501 : 200);
            ui_text(dc, (RECT){ in_l, dy, in_r, dy + sd(24) }, note, ui_font(12, FW_NORMAL, 0),
                    hot ? g_th.clay_ink : g_th.ink_3,
                    DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
    }
    dy += sd(24) + sd(6);

    /* 本地静音（只截输出，不清主表） */
    {
        int en = cv.can_mute;
        int on = g_ui.mute;
        int hov = g_ui.hover == ID_MUTE && en;
        RECT br = g_lo.sw_mute;
        COLORREF bg = on ? g_th.clay_bg : (hov ? g_th.paper_low : g_th.paper_hi);
        COLORREF bd = on ? g_th.clay : (en ? (hov ? g_th.ink_2 : g_th.line_2) : g_th.line);
        COLORREF fg = !en ? g_th.ink_3 : (on ? g_th.clay_ink : g_th.ink);
        ui_fill_round(dc, br, sd(6), bg, 255);
        ui_stroke_round(dc, br, sd(6), bd, 255, 1);
        ui_text(dc, (RECT){ br.left + sd(14), br.top, br.right - sd(90), br.bottom }, L"本地静音",
                ui_font(14, FW_SEMIBOLD, 0), fg, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        ui_text(dc, (RECT){ br.left, br.top, br.right - sd(12), br.bottom },
                !en ? L"连上后可用" : (on ? L"已开启 · 只拦输出" : L"未开启"),
                cap, en ? (on ? g_th.clay_ink : g_th.ink_2) : g_th.ink_3,
                DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }
    dy += sd(36) + sd(10);

    /* 手机推流：只读 */
    {
        wchar_t vol[32];
        int vw;
        {
            int pvol = (g_ui.running && g_ui.st.state == ST_STREAMING && g_ui.st.vol >= 0)
                       ? g_ui.st.vol : -1;
            ui_phone_vol_text(pvol, vol, 32);
        }
        ui_text(dc, (RECT){ in_l, dy, in_l + sd(60), dy + sd(22) }, L"手机推流", cap, g_th.ink_2,
                DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        vw = ui_measure_text(vol, ui_font(14, FW_NORMAL, 1));
        ui_text(dc, (RECT){ in_l + sd(62), dy, in_l + sd(62) + vw + sd(4), dy + sd(22) }, vol,
                ui_font(14, FW_NORMAL, 1), g_th.ink, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        ui_text(dc, (RECT){ in_l, dy, in_r, dy + sd(22) }, L"只读 · 在手机上调整", cap, g_th.ink_3,
                DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }
}

/* ---------------------------------------------------------------- 03 输出与监听 */
void ui_draw_output(HDC dc)
{
    RECT col = g_lo.col_output;
    int in_l = col.left + sd(UI_COL_PAD), in_r = col.right - sd(UI_COL_PAD);
    int inner = in_r - in_l;
    int dy;
    UiStateInput st;
    UiOutputView ov;
    UiMonitorView mv;
    HFONT body = ui_font(14, FW_NORMAL, 0);
    DrvStatus *d = &g_ui.drv;

    ui_state_input(&st);
    ui_output_view(&st, &ov);
    ui_monitor_view(&st, &g_ui.mon, &mv);
    dy = draw_panel_head(dc, col, L"03", L"输出与监听", L"驱动先就绪，才有输出");

    /* 虚拟麦克风驱动 */
    ui_text(dc, (RECT){ in_l, dy, in_l + sd(120), dy + sd(24) }, L"虚拟麦克风", body, g_th.ink_2,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    {
        COLORREF fg = g_th.ink_3, bg = g_th.paper_low;
        if (d->state == DRV_READY) { fg = g_th.moss; bg = g_th.moss_bg; }
        else if (d->state == DRV_NEED_REBOOT || d->state == DRV_INSTALLING
                 || d->state == DRV_WAIT_UAC || d->state == DRV_WRITING) {
            fg = g_th.amber; bg = g_th.amber_bg;
        } else if (d->state == DRV_NOT_INSTALLED || d->state == DRV_ERROR) {
            fg = g_th.bad; bg = g_th.bad_bg;
        }
        draw_badge(dc, in_r, dy + sd(1), ui_driver_badge(d->state), fg, bg, NULL);
    }
    dy += sd(24);
    {
        const wchar_t *desc = ui_driver_description(d->state);
        int h = ui_text_wrap_h(desc, inner, 14, FW_NORMAL, 0);
        ui_text(dc, (RECT){ in_l, dy, in_r, dy + h }, desc, body, g_th.ink_2,
                DT_LEFT | DT_TOP | DT_WORDBREAK);
        dy += h + sd(6);
    }
    {
        int den = ui_driver_action_enabled(d->state);
        draw_button04(dc, g_lo.out_driver_act, ui_driver_action_label(d->state),
                      d->state == DRV_READY ? BTN04_SECONDARY : BTN04_PRIMARY,
                      den, den && g_ui.hover == ID_DRVACT, 14);
    }
    dy += sd(36) + sd(6);
    {
        const wchar_t *alt = ui_driver_alt_label(d->state);
        if (alt[0]) {
            int hov_a = g_ui.hover == ID_DRVRECHECK;
            ui_text(dc, g_lo.out_driver_alt, alt, body, hov_a ? g_th.ink : g_th.ink_2,
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }
        {
            int hov_h = g_ui.hover == ID_HELP;
            ui_text(dc, g_lo.btn_help, L"命令行说明书", body, hov_h ? g_th.ink : g_th.ink_3,
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }
        if (ui_driver_can_uninstall(d->state)) {
            int hov_u = g_ui.hover == ID_UNINSTALL;
            ui_text(dc, g_lo.btn_uninstall, L"卸载驱动", body, hov_u ? g_th.ink : g_th.ink_3,
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }
    }
    dy += sd(24) + sd(10);
    ui_fill_round(dc, (RECT){ in_l, dy, in_r, dy + 1 }, 0, g_th.line, 255);
    dy += sd(10);

    /* 输出状态（来自真实输出状态，不靠连接状态猜测） */
    ui_text(dc, (RECT){ in_l, dy, in_l + sd(100), dy + sd(24) }, L"输出状态", body, g_th.ink_2,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    {
        COLORREF fg = g_th.ink_2, bg = g_th.paper_low;
        if (ov.state == UI_OUT_WRITING) { fg = g_th.moss; bg = g_th.moss_bg; }
        else if (ov.state == UI_OUT_MUTED) { fg = g_th.clay_ink; bg = g_th.clay_bg; }
        else if (ov.state == UI_OUT_NONE) { fg = g_th.bad; bg = g_th.bad_bg; }
        draw_badge(dc, in_r, dy + sd(1), ov.label, fg, bg, NULL);
    }
    dy += sd(24);
    {
        int h = ui_text_wrap_h(ov.note, inner, 14, FW_NORMAL, 0);
        ui_text(dc, (RECT){ in_l, dy, in_r, dy + h }, ov.note, body, g_th.ink_3,
                DT_LEFT | DT_TOP | DT_WORDBREAK);
        dy += h + sd(10);
    }
    ui_fill_round(dc, (RECT){ in_l, dy, in_r, dy + 1 }, 0, g_th.line, 255);
    dy += sd(10);

    /* 本机监听：独立旁路（默认关闭），开关/快速音量/设备都在主栏；
     * Ring Out / SpeexDSP AEC / 延迟 / 重置在监听实验室。 */
    {
        COLORREF bfg = g_th.ink_2, bbg = g_th.paper_low;
        int h, eh;
        wchar_t fxline[320];
        switch (mv.state) {
        case UI_MON_PLAYING: bfg = g_th.moss; bbg = g_th.moss_bg; break;
        case UI_MON_MUTED: bfg = g_th.clay_ink; bbg = g_th.clay_bg; break;
        case UI_MON_OPENING: bfg = g_th.amber; bbg = g_th.amber_bg; break;
        case UI_MON_UNAVAILABLE: bfg = g_th.bad; bbg = g_th.bad_bg; break;
        default: break;
        }
        ui_text(dc, (RECT){ in_l, dy, in_l + sd(100), dy + sd(28) }, L"本机监听", body,
                g_th.ink_2, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        draw_badge(dc, g_lo.sw_monitor.left - sd(8), dy + sd(2), mv.badge, bfg, bbg, NULL);
        draw_toggle04(dc, g_lo.sw_monitor, mv.on, g_ui.hover == ID_MON_SW);
        dy += sd(28) + sd(2);

        /* 监听音量（独立于本地增益；关闭时也可先调） */
        ui_text(dc, (RECT){ in_l, dy, in_l + sd(120), dy + sd(22) }, L"监听音量", body,
                g_th.ink_2, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        ui_text(dc, (RECT){ in_l, dy, in_r, dy + sd(22) }, mv.volume,
                ui_font(14, FW_NORMAL, 1), g_th.ink, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        dy += sd(22);
        {
            RECT sr = g_lo.slider_mon;
            int pct = g_ui.mon.volume;
            int cx;
            RECT track, fillr, thumb;
            if (pct < 0) pct = 0;
            if (pct > 100) pct = 100;
            cx = sr.left + (sr.right - sr.left) * pct / 100;
            track = (RECT){ sr.left, sr.top + sd(6), sr.right, sr.top + sd(12) };
            fillr = (RECT){ sr.left, track.top, cx, track.bottom };
            thumb = (RECT){ cx - sd(8), sr.top + sd(1), cx + sd(8), sr.top + sd(17) };
            ui_fill_round(dc, track, sd(3), g_th.paper_low, 255);
            if (fillr.right > fillr.left) ui_fill_round(dc, fillr, sd(3), g_th.moss, 255);
            ui_fill_round(dc, thumb, sd(8), g_th.paper_hi, 255);
            ui_stroke_round(dc, thumb, sd(8), g_th.ink_2, 255, 1);
            if (g_ui.drag_monvol) draw_focus(dc, thumb);
        }
        dy += sd(18) + sd(6);

        /* 输出设备：组合框是真实子控件（place_edits 摆放），这里只画标签。 */
        ui_text(dc, (RECT){ in_l, dy, g_lo.cb_mon_device.left - sd(8), dy + sd(24) },
                L"输出设备", body, g_th.ink_2, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        dy += sd(24) + sd(4);

        h = ui_text_wrap_h(mv.note, inner, 14, FW_NORMAL, 0);
        ui_text(dc, (RECT){ in_l, dy, in_r, dy + h }, mv.note, body,
                mv.state == UI_MON_UNAVAILABLE ? g_th.bad
                : (mv.warning ? g_th.clay_ink : g_th.ink_2),
                DT_LEFT | DT_TOP | DT_WORDBREAK);
        dy += h + sd(2);
        if (mv.mute_note[0]) {
            int mh = ui_text_wrap_h(mv.mute_note, inner, 14, FW_NORMAL, 0);
            ui_text(dc, (RECT){ in_l, dy, in_r, dy + mh }, mv.mute_note, body, g_th.clay_ink,
                    DT_LEFT | DT_TOP | DT_WORDBREAK);
            dy += mh + sd(2);
        }
        swprintf(fxline, 320, L"处理：%ls", mv.effect);
        eh = ui_text_wrap_h(fxline, inner, 12, FW_NORMAL, 0);
        ui_text(dc, (RECT){ in_l, dy, in_r, dy + eh }, fxline, ui_font(12, FW_NORMAL, 0),
                g_th.ink_3, DT_LEFT | DT_TOP | DT_WORDBREAK);
        dy += eh + sd(6);
        draw_button04(dc, g_lo.btn_monitor, L"打开监听实验室", BTN04_SECONDARY, 1,
                      g_ui.hover == ID_MONITOR, 14);
    }
}

/* ---------------------------------------------------------------- 底部会话条 */
void ui_draw_footer(HDC dc)
{
    RECT f = g_lo.footer;
    const EngineStats *s = &g_ui.st_disp;
    int live = g_ui.running && s->state == ST_STREAMING;
    int x = sd(UI_PAD_X), cy = f.top + (f.bottom - f.top) / 2;
    HFONT cap = ui_font(12, FW_NORMAL, 0);
    HFONT capb = ui_font(12, FW_SEMIBOLD, 0);
    HFONT mono = ui_font(12, FW_NORMAL, 1);
    wchar_t buf[64];

    ui_fill_round(dc, f, 0, g_th.paper_low, 255);
    ui_fill_round(dc, (RECT){ f.left, f.top, f.right, f.top + 1 }, 0, g_th.line, 255);

    ui_text(dc, (RECT){ x, f.top, x + sd(56), f.bottom }, L"本次连接", capb, g_th.ink_3,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    x += ui_measure_text(L"本次连接", capb) + sd(12);

    /* 会话 */
    ui_text(dc, (RECT){ x, f.top, x + sd(30), f.bottom }, L"会话", cap, g_th.ink_2,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    x += ui_measure_text(L"会话", cap) + sd(4);
    if (live && s->started_at) {
        int dur = (int)((GetTickCount() - s->started_at) / 1000);
        swprintf(buf, 64, L"%02d:%02d", dur / 60, dur % 60);
    } else swprintf(buf, 64, L"—");
    ui_text(dc, (RECT){ x, f.top, x + sd(48), f.bottom }, buf, mono, g_th.ink,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    x += ui_measure_text(buf, mono) + sd(14);

    ui_text(dc, (RECT){ x, f.top, x + sd(30), f.bottom }, L"抖动", cap, g_th.ink_2,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    x += ui_measure_text(L"抖动", cap) + sd(4);
    if (live && s->jitter_ms > 0) swprintf(buf, 64, L"%d ms", s->jitter_ms);
    else swprintf(buf, 64, L"—");
    ui_text(dc, (RECT){ x, f.top, x + sd(64), f.bottom }, buf, mono, g_th.ink,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    x += ui_measure_text(buf, mono) + sd(14);

    ui_text(dc, (RECT){ x, f.top, x + sd(30), f.bottom }, L"丢包", cap, g_th.ink_2,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    x += ui_measure_text(L"丢包", cap) + sd(4);
    if (live && s->expected) {
        swprintf(buf, 64, L"%.1f%%", (double)s->lost * 100.0 / (double)s->expected);
    } else swprintf(buf, 64, L"—");
    ui_text(dc, (RECT){ x, f.top, x + sd(64), f.bottom }, buf, mono, g_th.ink,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    x += ui_measure_text(buf, mono) + sd(14);

    /* 右：排查 / 复制诊断（复制诊断始终可用） */
    if (g_ui.hover == ID_DIAG)
        ui_fill_round(dc, g_lo.btn_diag, sd(4), g_th.paper_hi, 255);
    if (g_ui.hover == ID_COPYDIAG)
        ui_fill_round(dc, g_lo.btn_copy_diag, sd(4), g_th.paper_hi, 255);
    ui_text(dc, g_lo.btn_diag, L"排查", ui_font(14, FW_SEMIBOLD, 0), g_th.ink_2,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    ui_text(dc, g_lo.btn_copy_diag, L"复制诊断", ui_font(14, FW_SEMIBOLD, 0), g_th.ink_2,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    (void)cy;
}

/* ---------------------------------------------------------------- 滚动条 */
void ui_draw_scrollbars(HDC dc)
{
    if (g_lo.max_scroll_x > 0 && g_lo.scroll_h_track.right > g_lo.scroll_h_track.left) {
        RECT t = g_lo.scroll_h_track;
        int tw = t.right - t.left;
        int w = g_ui.content_w ? g_ui.content_w : 1;
        int thumb_w = tw * g_ui.w / w;
        int tx;
        RECT th;
        if (thumb_w < sd(40)) thumb_w = sd(40);
        if (thumb_w > tw) thumb_w = tw;
        tx = t.left + (tw - thumb_w) * g_ui.scroll_x / (g_lo.max_scroll_x ? g_lo.max_scroll_x : 1);
        ui_fill_round(dc, t, sd(2), g_th.line, 255);
        SetRect(&th, tx, t.top, tx + thumb_w, t.bottom);
        ui_fill_round(dc, th, sd(2), g_th.ink_3, 255);
    }
    if (g_lo.max_scroll_y > 0 && g_lo.scroll_v_track.bottom > g_lo.scroll_v_track.top) {
        RECT t = g_lo.scroll_v_track;
        int tht = t.bottom - t.top;
        int view = g_lo.console_clip.bottom - g_lo.console_clip.top;
        int thumb_h = tht * view / (g_lo.content_h ? g_lo.content_h : 1);
        int ty;
        RECT th;
        if (thumb_h < sd(30)) thumb_h = sd(30);
        if (thumb_h > tht) thumb_h = tht;
        ty = t.top + (tht - thumb_h) * g_ui.scroll_y / (g_lo.max_scroll_y ? g_lo.max_scroll_y : 1);
        ui_fill_round(dc, t, sd(2), g_th.line, 255);
        SetRect(&th, t.left, ty, t.right, ty + thumb_h);
        ui_fill_round(dc, th, sd(2), g_th.ink_3, 255);
    }
}

/* ---------------------------------------------------------------- 排查抽屉 */
static int log_message_width(void)
{
    RECT body = g_lo.log_body;
    int w = body.right - (body.left + sd(148));
    return w > 0 ? w : 1;
}

static int log_entry_height(const LogLine *L, int msg_width)
{
    wchar_t msg[LOG_LEN];
    int h;
    if (!L) return sd(22);
    MultiByteToWideChar(CP_UTF8, 0, L->text, -1, msg, LOG_LEN);
    msg[LOG_LEN - 1] = 0;
    h = ui_text_wrap_h(msg, msg_width, 14, FW_NORMAL, 0) + sd(4);
    return h < sd(22) ? sd(22) : h;
}

static int ui_log_total_rows(void)
{
    int i, total = 0, row_h = sd(22), msg_width = log_message_width();
    for (i = 0; i < ui_log_count(); i++) {
        int h = log_entry_height(ui_log_get(i), msg_width);
        total += (h + row_h - 1) / row_h;
    }
    return total > 0 ? total : 1;
}

void ui_draw_diag(HDC dc)
{
    RECT p = g_lo.diag_panel;
    if (!g_ui.diag_open) return;
    ui_fill_round(dc, p, sd(8), g_th.paper_hi, 255);
    ui_stroke_round(dc, p, sd(8), g_th.line_2, 255, 1);

    ui_text(dc, (RECT){ p.left + sd(16), p.top + sd(10), p.right - sd(76), p.top + sd(34) },
            L"排查 · 事件记录", ui_font(16, FW_SEMIBOLD, 0), g_th.ink,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    if (g_ui.hover == ID_DIAG_CLOSE) ui_fill_round(dc, g_lo.diag_close, sd(4), g_th.paper_low, 255);
    ui_text(dc, g_lo.diag_close, L"关闭", ui_font(14, FW_NORMAL, 0), g_th.ink_2,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    draw_button04(dc, g_lo.diag_clear, L"清空", BTN04_SECONDARY, 1, g_ui.hover == ID_CLEARLOG, 14);
    draw_button04(dc, g_lo.diag_pause, ui_log_paused() ? L"继续更新" : L"暂停更新", BTN04_SECONDARY,
                  1, g_ui.hover == ID_PAUSELOG, 14);
    draw_button04(dc, g_lo.diag_copy, L"复制当前记录", BTN04_SECONDARY, ui_log_count() > 0,
                  g_ui.hover == ID_COPYLOG, 14);
    {
        wchar_t count[96];
        swprintf(count, 96, L"%d 条 · 最新在上%ls", ui_log_count(),
                 ui_log_paused() ? L" · 已暂停（后台仍记录）" : L"");
        ui_text(dc, (RECT){ g_lo.diag_copy.right + sd(8), g_lo.diag_copy.top, p.right - sd(14), g_lo.diag_copy.bottom },
                count, ui_font(12, FW_NORMAL, 0), g_th.ink_3,
                DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }

    /* 日志列表：最新在上；暂停时显示冻结快照，后台仍记录 */
    {
        COLORREF lc[4];
        RECT body = g_lo.log_body;
        int row_h = sd(22);
        int y0 = body.top + sd(2), i;
        int msg_width = log_message_width();
        int remaining;
        int saved;
        lc[0] = g_th.ink_3; lc[1] = g_th.bad; lc[2] = g_th.moss; lc[3] = g_th.amber;
        ui_fill_round(dc, (RECT){ body.left, body.top, body.right + sd(12), body.bottom }, sd(4), g_th.paper, 255);
        ui_log_scroll(0);
        remaining = ui_log_offset();
        saved = SaveDC(dc);
        IntersectClipRect(dc, body.left, body.top, body.right + sd(12), body.bottom);
        for (i = 0; i < ui_log_count(); i++) {
            const LogLine *L = ui_log_get(i);
            wchar_t msg[LOG_LEN];
            int k, h, rows, draw_y;
            if (!L) break;
            h = log_entry_height(L, msg_width);
            rows = (h + row_h - 1) / row_h;
            if (remaining >= rows) { remaining -= rows; continue; }
            draw_y = y0 - remaining * row_h;
            remaining = 0;
            if (draw_y + h > body.bottom) break;
            k = (L->kind < 0 || L->kind > 3) ? 0 : L->kind;
            MultiByteToWideChar(CP_UTF8, 0, L->text, -1, msg, LOG_LEN);
            msg[LOG_LEN - 1] = 0;
            ui_text(dc, (RECT){ body.left + sd(6), draw_y + sd(2), body.left + sd(88), draw_y + sd(22) }, L->ts,
                    ui_font(12, FW_NORMAL, 1), g_th.ink_3, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            ui_text(dc, (RECT){ body.left + sd(92), draw_y + sd(2), body.left + sd(142), draw_y + sd(22) },
                    ui_log_level_label(L->kind),
                    ui_font(12, FW_SEMIBOLD, 1), lc[k], DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            ui_text(dc, (RECT){ body.left + sd(148), draw_y + sd(2), body.right, draw_y + h }, msg,
                    ui_font(14, FW_NORMAL, 0), g_th.ink, DT_LEFT | DT_TOP | DT_WORDBREAK | DT_NOPREFIX);
            y0 = draw_y + h;
        }
        if (!ui_log_count())
            ui_text(dc, (RECT){ body.left + sd(8), y0, body.right, y0 + row_h },
                    L"还没有事件。连接、驱动安装或出错时，这里会记下来。",
                    ui_font(14, FW_NORMAL, 0), g_th.ink_3, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        RestoreDC(dc, saved);
        if (ui_log_total_rows() > ui_log_visible_rows()) {
            RECT thumb = ui_log_thumb();
            ui_fill_round(dc, g_lo.log_track, sd(3), g_th.paper_low, 255);
            ui_fill_round(dc, thumb, sd(3), g_th.ink_3, 255);
        }
    }
    ui_text(dc, (RECT){ p.left + sd(14), p.bottom - sd(28), p.right - sd(14), p.bottom - sd(10) },
            L"只保留最近 200 条，仅本次运行有效；不含音频内容和口令。原始错误码只在这一页出现。",
            ui_font(12, FW_NORMAL, 0), g_th.ink_3,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
}

/* ---------------------------------------------------------------- 操作反馈 */
void ui_toast(const wchar_t *msg)
{
    if (!msg) msg = L"";
    wcsncpy(g_ui.toast, msg, 255);
    g_ui.toast[255] = 0;
    g_ui.toast_until = GetTickCount() + 3000;
    if (g_ui.hwnd) InvalidateRect(g_ui.hwnd, NULL, FALSE);
}

void ui_draw_toast(HDC dc)
{
    HFONT f = ui_font(14, FW_NORMAL, 0);
    int tw, w, x, y, h = sd(34);
    RECT r;
    if (!g_ui.toast[0] || !g_ui.toast_until) return;
    if ((long)(GetTickCount() - g_ui.toast_until) >= 0) return;
    tw = ui_measure_text(g_ui.toast, f);
    w = tw + sd(36);
    if (w > g_ui.w - sd(24)) w = g_ui.w - sd(24);
    x = (g_ui.w - w) / 2;
    y = g_lo.footer.top - h - sd(12);
    if (y < g_lo.console_clip.top + sd(4)) y = g_lo.console_clip.top + sd(4);
    r = (RECT){ x, y, x + w, y + h };
    ui_fill_round(dc, r, sd(6), g_th.bar_bg, 255);
    ui_stroke_round(dc, r, sd(6), g_th.bar_line, 255, 1);
    ui_text(dc, (RECT){ r.left + sd(14), r.top, r.right - sd(14), r.bottom }, g_ui.toast, f,
            g_th.bar_fg, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
}

/* ---------------------------------------------------------------- 设置抽屉 */
void ui_draw_settings(HDC dc)
{
    RECT p = g_lo.set_panel;
    UiSettingsView sv;
    HFONT body, body_b, head, cap;
    int saved;
    int i;
    if (!g_ui.settings_open) return;
    body = ui_font(14, FW_NORMAL, 0);
    body_b = ui_font(14, FW_SEMIBOLD, 0);
    head = ui_font(16, FW_SEMIBOLD, 0);
    cap = ui_font(12, FW_NORMAL, 0);
    ui_settings_view(&g_ui.prefs, ui_session_locked(), &sv);

    /* 抽屉背后压一层墨色薄幕，背景仍可辨认但明确不可操作。 */
    {
        RECT full = { 0, 0, g_ui.w, g_ui.h };
        ui_fill_round(dc, full, 0, RGB(0, 0, 0), 70);
    }
    ui_fill_round(dc, p, sd(8), g_th.paper_hi, 255);
    ui_stroke_round(dc, p, sd(8), g_th.line_2, 255, 1);

    ui_text(dc, (RECT){ p.left + sd(22), p.top + sd(8), p.right - sd(84), p.top + sd(24) },
            L"设置", cap, g_th.ink_3, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    ui_text(dc, (RECT){ p.left + sd(22), p.top + sd(22), p.right - sd(84), p.top + sd(48) },
            L"让它记住该记住的", ui_font(20, FW_SEMIBOLD, 0), g_th.ink,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    if (g_ui.hover == ID_SETTINGS_CLOSE)
        ui_fill_round(dc, g_lo.set_close, sd(4), g_th.paper_low, 255);
    ui_text(dc, g_lo.set_close, L"关闭", body, g_th.ink_2,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    ui_fill_round(dc, (RECT){ p.left, g_lo.set_body.top - sd(4), p.right, g_lo.set_body.top - sd(3) },
                  0, g_th.line, 255);

    saved = SaveDC(dc);
    IntersectClipRect(dc, g_lo.set_body.left, g_lo.set_body.top,
                      g_lo.set_body.right, g_lo.set_body.bottom);

    /* 1. 记住的配置 */
    ui_text(dc, g_lo.set_h_remember, L"记住的配置", head, g_th.ink,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    ui_text(dc, g_lo.set_h_remember, L"只恢复填写，不会自动开始", cap, g_th.ink_3,
            DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    {
        const wchar_t *labels[4] = { L"上次的连接方式", L"地址 / 设备", L"本地增益", L"监听音量" };
        const wchar_t *values[4] = { sv.remembered_method, sv.remembered_target,
                                     sv.remembered_gain, sv.remembered_volume };
        for (i = 0; i < 4; i++) {
            RECT r = g_lo.set_rows[i];
            ui_text(dc, (RECT){ r.left, r.top, r.left + sd(150), r.bottom }, labels[i],
                    body, g_th.ink_2, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            ui_text(dc, (RECT){ r.left + sd(150), r.top, r.right, r.bottom }, values[i],
                    body_b, g_th.ink, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            ui_fill_round(dc, (RECT){ r.left, r.bottom - 1, r.right, r.bottom }, 0, g_th.line, 255);
        }
    }
    ui_text(dc, g_lo.set_memory_note, sv.memory_note, body, g_th.ink_2,
            DT_LEFT | DT_TOP | DT_WORDBREAK);
    ui_text(dc, g_lo.set_pass_note, sv.pass_note, body, g_th.ink_3,
            DT_LEFT | DT_TOP | DT_WORDBREAK);
    draw_button04(dc, g_lo.set_clear, sv.clear_label, BTN04_SECONDARY, sv.clear_enabled,
                  g_ui.hover == ID_SET_CLEAR, 14);
    if (sv.clear_guard[0])
        ui_text(dc, g_lo.set_clear_guard, sv.clear_guard, body, g_th.clay_ink,
                DT_LEFT | DT_TOP | DT_WORDBREAK);

    /* 2. 两个独立的选择 */
    ui_text(dc, g_lo.set_h_choices, L"两个独立的选择", head, g_th.ink,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    ui_text(dc, g_lo.set_h_choices, L"默认都关", cap, g_th.ink_3,
            DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    draw_toggle04(dc, g_lo.set_sw1, sv.auto_reconnect, g_ui.hover == ID_SET_AUTORECONNECT);
    ui_text(dc, (RECT){ g_lo.set_txt1.left, g_lo.set_txt1.top,
                        g_lo.set_txt1.right, g_lo.set_txt1.top + sd(24) },
            sv.choice1_title, body_b, g_th.ink, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    ui_text(dc, (RECT){ g_lo.set_txt1.left, g_lo.set_txt1.top + sd(24),
                        g_lo.set_txt1.right, g_lo.set_txt1.bottom },
            sv.choice1_desc, body, g_th.ink_2, DT_LEFT | DT_TOP | DT_WORDBREAK);
    draw_toggle04(dc, g_lo.set_sw2, sv.auto_connect_start, g_ui.hover == ID_SET_AUTOCONNECT);
    ui_text(dc, (RECT){ g_lo.set_txt2.left, g_lo.set_txt2.top,
                        g_lo.set_txt2.right, g_lo.set_txt2.top + sd(24) },
            sv.choice2_title, body_b, g_th.ink, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    ui_text(dc, (RECT){ g_lo.set_txt2.left, g_lo.set_txt2.top + sd(24),
                        g_lo.set_txt2.right, g_lo.set_txt2.bottom },
            sv.choice2_desc, body, g_th.ink_2, DT_LEFT | DT_TOP | DT_WORDBREAK);

    /* 3. 启动的时候 */
    ui_text(dc, g_lo.set_h_startup, sv.startup_title, head, g_th.ink,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    ui_text(dc, g_lo.set_startup_note, sv.startup_note, body, g_th.ink_3,
            DT_LEFT | DT_TOP | DT_WORDBREAK);

    RestoreDC(dc, saved);

    if (g_lo.set_max_scroll > 0 && !IsRectEmpty(&g_lo.set_scroll_track)) {
        RECT t = g_lo.set_scroll_track;
        int tht = t.bottom - t.top;
        int body_h = g_lo.set_body.bottom - g_lo.set_body.top;
        int thumb_h = tht * body_h / (g_lo.set_content_h ? g_lo.set_content_h : 1);
        int ty;
        RECT th;
        if (thumb_h < sd(30)) thumb_h = sd(30);
        if (thumb_h > tht) thumb_h = tht;
        ty = t.top + (tht - thumb_h) * g_lo.set_scroll_pos / (g_lo.set_max_scroll ? g_lo.set_max_scroll : 1);
        ui_fill_round(dc, t, sd(2), g_th.line, 255);
        SetRect(&th, t.left, ty, t.right, ty + thumb_h);
        ui_fill_round(dc, th, sd(2), g_th.ink_3, 255);
    }
}

/* ---------------------------------------------------------------- 整窗 */
void ui_draw_all(HDC dc)
{
    RECT full = { 0, 0, g_ui.w, g_ui.h };
    int saved;
    int i;

    ui_bg(dc, full);
    ui_draw_titlebar(dc);
    ui_draw_relay(dc);

    saved = SaveDC(dc);
    IntersectClipRect(dc, g_lo.console_clip.left, g_lo.console_clip.top,
                      g_lo.console_clip.right, g_lo.console_clip.bottom);

    /* 栏间竖线 + 三栏（职责始终存在） */
    {
        int xs[2];
        xs[0] = g_lo.col_access.right + sd(8);
        xs[1] = g_lo.col_channel.right + sd(8);
        for (i = 0; i < 2; i++) {
            RECT ln = { xs[i], g_lo.console_clip.top + sd(14), xs[i] + 1, g_lo.console_clip.bottom - sd(14) };
            ui_fill_round(dc, ln, 0, g_th.line, 255);
        }
    }
    ui_draw_access(dc);
    ui_draw_channel(dc);
    ui_draw_output(dc);
    RestoreDC(dc, saved);

    ui_draw_scrollbars(dc);
    ui_draw_footer(dc);
    ui_draw_diag(dc);
    ui_draw_settings(dc);
    ui_draw_toast(dc);

    /* 键盘焦点框：用与控件同源的矩形画在最上层；鼠标焦点不显示，避免和悬停混淆。 */
    if (g_ui.kbd_focus && g_ui.focus_id) {
        RECT fr;
        if (ui_a11y_rect(g_ui.focus_id, &fr) && !IsRectEmpty(&fr)) {
            COLORREF fc = (g_th.dark || !(g_ui.focus_id == ID_SETTINGS
                                         || g_ui.focus_id == ID_THEME
                                         || g_ui.focus_id == ID_MIN
                                         || g_ui.focus_id == ID_MAX
                                         || g_ui.focus_id == ID_CLOSE))
                          ? g_th.focus : RGB(0xF2, 0xB6, 0x8F);
            int saved = 0, clipped = 0;
            if (g_ui.settings_open && g_ui.focus_id != ID_SETTINGS_CLOSE) {
                saved = SaveDC(dc);
                IntersectClipRect(dc, g_lo.set_body.left, g_lo.set_body.top,
                                  g_lo.set_body.right, g_lo.set_body.bottom);
                clipped = 1;
            }
            draw_focus_color(dc, fr, fc);
            if (clipped) RestoreDC(dc, saved);
        }
    }
}

/* ------------------------------------------------------- 增益 dB 刻度（与 CLI 共用） */
static const int g_snap_db10[6]   = { 0, -120, -240, -360, -480, -600 };
static const int g_snap_radius[6] = { 15, 8, 8, 8, 8, 8 };

int ui_gain_db10_max(void)
{
    return g_ui.gain_ext ? GAIN_DB10_MAX_EXT : GAIN_DB10_MAX;
}

static int gain_span(void)
{
    return g_ui.gain_ext ? GAIN_SPAN_EXT : GAIN_SPAN_NORMAL;
}

int ui_pos_to_db10(int pos)
{
    int db10, i;
    if (pos < 0) pos = 0;
    if (pos > 1000) pos = 1000;
    db10 = GAIN_DB10_MIN + (gain_span() * pos) / 1000;
    for (i = 0; i < 6; i++)
        if (db10 - g_snap_db10[i] <= g_snap_radius[i] &&
            g_snap_db10[i] - db10 <= g_snap_radius[i])
            return g_snap_db10[i];
    if (!g_ui.gain_ext && db10 >= GAIN_DB10_MAX - 8) return GAIN_DB10_MAX;
    if (g_ui.gain_ext && db10 >= GAIN_DB10_MAX_EXT - 15) return GAIN_DB10_MAX_EXT;
    return db10;
}

int ui_gain_pos(int db10)
{
    int p;
    if (db10 < GAIN_DB10_MIN) db10 = GAIN_DB10_MIN;
    if (db10 > ui_gain_db10_max()) db10 = ui_gain_db10_max();
    p = ((db10 - GAIN_DB10_MIN) * 1000) / gain_span();
    if (p < 0) p = 0;
    if (p > 1000) p = 1000;
    return p;
}

int ui_gain_snap_target(int db10)
{
    int i;
    for (i = 0; i < 6; i++)
        if (db10 == g_snap_db10[i]) return g_snap_db10[i];
    if (!g_ui.gain_ext && db10 == GAIN_DB10_MAX) return GAIN_DB10_MAX;
    if (g_ui.gain_ext && db10 == GAIN_DB10_MAX_EXT) return GAIN_DB10_MAX_EXT;
    return 1000;
}

void ui_gain_value_text(wchar_t *out, int cap, int db10)
{
    double db = (double)db10 / 10.0;
    double pct = pow(10.0, db / 20.0) * 100.0;
    if (!out || cap <= 0) return;
    if (db10 == 0) swprintf(out, cap, L"100%% · 0.0 dB");
    else if (pct < 10.0) swprintf(out, cap, L"%.1f%% · %+.1f dB", pct, db);
    else swprintf(out, cap, L"%d%% · %+.1f dB", (int)(pct + 0.5), db);
}

void ui_gain_reading(wchar_t *out, int cap, int db10)
{
    wchar_t v[40];
    if (!out || cap <= 0) return;
    ui_gain_value_text(v, 40, db10);
    swprintf(out, cap, L"增益 %ls", v);
}

/* ---------------------------------------------------------------- 日志视图 */
int ui_log_visible_rows(void)
{
    int rows = (g_lo.log_body.bottom - g_lo.log_body.top - sd(4)) / sd(22);
    return rows > 0 ? rows : 1;
}

void ui_log_scroll(int lines)
{
    int rows = ui_log_visible_rows(), max, off;
    int total = ui_log_total_rows();
    max = total - rows;
    if (max < 0) max = 0;
    off = ui_log_offset() + lines;
    if (off < 0) off = 0;
    if (off > max) off = max;
    ui_log_set_offset(off);
}

RECT ui_log_thumb(void)
{
    RECT r = g_lo.log_track;
    int height = r.bottom - r.top, count = ui_log_total_rows(), rows = ui_log_visible_rows();
    int size = count > rows ? height * rows / count : height;
    if (size < sd(20)) size = sd(20);
    if (size > height) size = height;
    r.top += count > rows ? (height - size) * ui_log_offset() / (count - rows) : 0;
    r.bottom = r.top + size;
    return r;
}

void ui_log_scroll_to(int y)
{
    RECT thumb = ui_log_thumb();
    int size = thumb.bottom - thumb.top;
    int travel = g_lo.log_track.bottom - g_lo.log_track.top - size;
    int max = ui_log_total_rows() - ui_log_visible_rows();
    if (travel <= 0 || max <= 0) return;
    ui_log_set_offset((y - g_lo.log_track.top - size / 2) * max / travel);
    ui_log_scroll(0);
}

int ui_clipboard_put_text(const wchar_t *buf)
{
    HGLOBAL hgl;
    int ok = 0;
    if (!buf) return 0;
    if (!OpenClipboard(g_ui.hwnd)) return 0;
    {
        size_t bytes = (wcslen(buf) + 1) * sizeof(wchar_t);
        hgl = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (hgl) {
            void *dst = GlobalLock(hgl);
            if (dst) {
                memcpy(dst, buf, bytes);
                GlobalUnlock(hgl);
                if (EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, hgl)) ok = 1;
            }
            if (!ok) GlobalFree(hgl);
        }
    }
    CloseClipboard();
    return ok;
}

int ui_log_copy_all(void)
{
    int n = ui_log_count();
    size_t cap = (size_t)(n > 0 ? n : 1) * (LOG_LEN + 64) + 64;
    wchar_t *buf;
    int ok;
    if (n <= 0) return 0;
    buf = (wchar_t *)malloc(cap * sizeof(wchar_t));
    if (!buf) return 0;
    ui_log_format_snapshot(buf, cap);
    ok = ui_clipboard_put_text(buf);
    free(buf);
    return ok;
}
