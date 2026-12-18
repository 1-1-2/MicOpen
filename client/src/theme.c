/* theme.c — 04「安静助手」日间/夜间两套色板
 *
 * 全部取自 04 原型 windows.html 的 CSS 令牌：
 *   day:   paper #F6F1E7 / paper-hi #FBF8F1 / paper-low #ECE5D8 / ink #1F2A24
 *          clay #B6522D / moss #3D6B54 / amber #8B6826 / bad #9C3B25
 *   night: paper #171D19 / paper-hi #1E2621 / paper-low #121713 / ink #EAE6D9
 *          clay #DF8157 / moss #97C0A8 / amber #D5B477 / bad #EE9D88
 * 半透明边线按原 alpha 混成实色（GDI 纯色刷）；旧字段名保留为同值别名。
 */
#include "theme.h"

Theme g_th;

void theme_apply(int dark)
{
    if (dark) {
        g_th.paper       = RGB(0x17, 0x1D, 0x19);
        g_th.paper_hi    = RGB(0x1E, 0x26, 0x21);
        g_th.paper_low   = RGB(0x12, 0x17, 0x13);
        g_th.ink         = RGB(0xEA, 0xE6, 0xD9);
        g_th.ink_2       = RGB(0xAC, 0xB4, 0xAA);
        g_th.ink_3       = RGB(0x7E, 0x89, 0x7F);
        g_th.line        = RGB(0x35, 0x39, 0x34);
        g_th.line_2      = RGB(0x50, 0x53, 0x4D);
        g_th.well        = RGB(0x1E, 0x24, 0x20);
        g_th.clay        = RGB(0xDF, 0x81, 0x57);
        g_th.clay_ink    = RGB(0xF1, 0xAE, 0x8D);
        g_th.clay_bg     = RGB(0x3A, 0x27, 0x1E);
        g_th.moss        = RGB(0x97, 0xC0, 0xA8);
        g_th.moss_bg     = RGB(0x22, 0x34, 0x2A);
        g_th.amber       = RGB(0xD5, 0xB4, 0x77);
        g_th.amber_bg    = RGB(0x2E, 0x2A, 0x1D);
        g_th.bad         = RGB(0xEE, 0x9D, 0x88);
        g_th.bad_bg      = RGB(0x3D, 0x23, 0x1D);
        g_th.focus       = RGB(0xF2, 0xB6, 0x8F);
        g_th.bar_bg      = RGB(0x0B, 0x10, 0x0D);
        g_th.bar_fg      = RGB(0xEA, 0xE6, 0xD9);
        g_th.bar_muted   = RGB(0x87, 0x92, 0x87);
        g_th.bar_line    = RGB(0x2A, 0x2E, 0x2A);
        g_th.title_fg    = g_th.bar_fg;
        g_th.title_dim   = g_th.bar_muted;
        g_th.dark        = 1;
    } else {
        g_th.paper       = RGB(0xF6, 0xF1, 0xE7);
        g_th.paper_hi    = RGB(0xFB, 0xF8, 0xF1);
        g_th.paper_low   = RGB(0xEC, 0xE5, 0xD8);
        g_th.ink         = RGB(0x1F, 0x2A, 0x24);
        g_th.ink_2       = RGB(0x58, 0x63, 0x5A);
        g_th.ink_3       = RGB(0x8A, 0x92, 0x88);
        g_th.line        = RGB(0xD9, 0xD7, 0xCE);
        g_th.line_2      = RGB(0xC0, 0xBF, 0xB6);
        g_th.well        = RGB(0xEF, 0xEA, 0xE0);
        g_th.clay        = RGB(0xB6, 0x52, 0x2D);
        g_th.clay_ink    = RGB(0x8D, 0x3D, 0x20);
        g_th.clay_bg     = RGB(0xF3, 0xE0, 0xD4);
        g_th.moss        = RGB(0x3D, 0x6B, 0x54);
        g_th.moss_bg     = RGB(0xE1, 0xEB, 0xE1);
        g_th.amber       = RGB(0x8B, 0x68, 0x26);
        g_th.amber_bg    = RGB(0xF2, 0xE9, 0xD5);
        g_th.bad         = RGB(0x9C, 0x3B, 0x25);
        g_th.bad_bg      = RGB(0xF4, 0xDF, 0xD7);
        g_th.focus       = RGB(0xA8, 0x49, 0x25);
        g_th.bar_bg      = RGB(0x1F, 0x2A, 0x24);
        g_th.bar_fg      = RGB(0xF1, 0xEB, 0xDE);
        g_th.bar_muted   = RGB(0x9A, 0xA5, 0x98);
        g_th.bar_line    = RGB(0x41, 0x49, 0x42);
        g_th.title_fg    = g_th.bar_fg;
        g_th.title_dim   = g_th.bar_muted;
        g_th.dark        = 0;
    }

    /* 旧字段兼容映射（monitor_ui / ui_help / ui_switch 等） */
    g_th.bg         = g_th.paper;
    g_th.bg2        = g_th.paper;
    g_th.card       = g_th.paper_hi;
    g_th.card_hi    = g_th.paper_low;
    g_th.sunken     = g_th.paper_low;
    g_th.stroke     = g_th.line;
    g_th.text       = g_th.ink;
    g_th.text_dim   = g_th.ink_2;
    g_th.text_mute  = g_th.ink_3;
    g_th.accent     = g_th.clay;
    g_th.accent_dim = g_th.clay_bg;
    g_th.on_accent  = RGB(0xFF, 0xF8, 0xEF);
    g_th.ok         = g_th.moss;
    g_th.warn       = g_th.amber;
    g_th.err        = g_th.bad;
    g_th.ok_12      = g_th.moss_bg;
    g_th.warn_12    = g_th.amber_bg;
    g_th.acc_12     = g_th.clay_bg;
    g_th.err_12     = g_th.bad_bg;
    g_th.pill       = g_th.paper_low;
    g_th.meter_off  = g_th.paper_low;
}
