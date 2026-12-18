/* ui_draw.h — 04 Windows 主界面的绘制原语与入口
 *
 * 全部用 GDI / GDI+ 手绘（GDI+ 运行时 LoadLibrary，缺失退化纯 GDI）。
 * 字体全部是 Windows 系统自带：
 *   UI      Microsoft YaHei UI → Microsoft YaHei → DengXian → SimHei → …
 *   读数和数据 Consolas → Lucida Console → Courier New
 *   声音句  SimSun → NSimSun →（回退到 UI 链）
 * 字号只用 12 / 14 / 16 / 20 四档与 28（接力句）/ 44（主 dBFS 读数）例外；
 * 字重只用 400（FW_NORMAL）/ 600（FW_SEMIBOLD）。
 */
#ifndef MICLINK_UI_DRAW_H
#define MICLINK_UI_DRAW_H

#include "app.h"

/* DPI 缩放：所有尺寸都必须过一遍 sd() */
int sd(int v);

/* 字体缓存：mono：0 = 界面无衬线 / 1 = Consolas 等宽 / 2 = SimSun 宋体。
 * 尺寸单位是逻辑像素（96dpi 下 1px = 1px），内部再按 DPI 放大。 */
HFONT ui_font(int px, int weight, int mono);
void  ui_fonts_reset(void);
const wchar_t *ui_font_face_name(int mono);
int   ui_pad(void);
/* 子控件裁剪 */
int   ui_clip_push(HDC dc, RECT r);
void  ui_clip_pop(HDC dc, int saved);
int   ui_measure_text(const wchar_t *s, HFONT f);
int   ui_text_height(int px);
/* 按内宽测量 DrawTextW(DT_WORDBREAK) 后的高度（布局与绘制共用）。 */
int   ui_text_wrap_h(const wchar_t *s, int width, int px, int weight, int mono);

/* 颜色混合：a 与 b 按 pct%（b 的占比）混合。 */
COLORREF ui_mix(COLORREF a, COLORREF b, int pct);

/* GDI+：动态加载，失败自动退化 */
void  ui_gdiplus_init(void);
int   ui_gdiplus_ready(void);

/* 原语 */
void  ui_fill_round(HDC dc, RECT r, int rad, COLORREF c, int alpha);
void  ui_stroke_round(HDC dc, RECT r, int rad, COLORREF c, int alpha, int width);
void  ui_bg(HDC dc, RECT r);
void  ui_text(HDC dc, RECT r, const wchar_t *s, HFONT f, COLORREF c, UINT fmt);
void  ui_text_u8(HDC dc, RECT r, const char *s, HFONT f, COLORREF c, UINT fmt);
void  ui_line(HDC dc, int x0, int y0, int x1, int y1, COLORREF c, double width, int alpha);
void  ui_arc(HDC dc, int cx, int cy, int rad, double a0, double a1,
             COLORREF c, int width, int alpha);

enum { IC_MIN = 0, IC_MAX, IC_CLOSE, IC_CHECK };
void  ui_icon(HDC dc, RECT r, int kind, COLORREF c, int width);

/* 开关动画（ui_switch.c 保留编译，供旧窗口/测试用；04 主界面主要用自绘控件） */
enum { SWI_MUTE = 0, SWI_MON, SWI_REC, SWI_GAINEXT, SWI_COUNT };
void  ui_switch(HDC dc, RECT r, int on, int pos);
void  ui_switch_anim_set(int which, int on);
int   ui_switch_anim_step(void);
int   ui_switch_anim_pos(int which);
void  ui_switch_anim_sync(void);
void  ui_breath_glow(HDC dc, RECT r);

/* 增益（0.1 dB 精度）——cli --gain-table 也复用同一份映射 */
int   ui_gain_pos(int db10);
int   ui_gain_db10_max(void);
int   ui_pos_to_db10(int pos);
int   ui_gain_snap_target(int db10);
void  ui_gain_reading(wchar_t *out, int cap, int db10);       /* 「增益 100% · 0.0 dB」 */
void  ui_gain_value_text(wchar_t *out, int cap, int db10);    /* 「100% · 0.0 dB」 */

/* 04 主窗口绘制入口（内部按栏分区） */
void  ui_draw_all(HDC dc);
void  ui_draw_titlebar(HDC dc);
void  ui_draw_relay(HDC dc);
void  ui_draw_access(HDC dc);
void  ui_draw_channel(HDC dc);
void  ui_draw_output(HDC dc);
void  ui_draw_footer(HDC dc);
void  ui_draw_scrollbars(HDC dc);
void  ui_draw_diag(HDC dc);
void  ui_draw_settings(HDC dc);
void  ui_draw_toast(HDC dc);

/* 操作反馈（复制成功/失败、清空等）：短暂显示在底部会话条上方。 */
void  ui_toast(const wchar_t *msg);
int   ui_clipboard_put_text(const wchar_t *text);

/* 日志环形缓冲（引擎线程 → UI 线程的字符串都先进这里） */
void  ui_log_add(const char *s, int kind);
int   ui_log_count(void);
const LogLine *ui_log_get(int i);
int   ui_log_copy_all(void);
void  ui_log_clear(void);
void  ui_log_toggle_pause(void);
int   ui_log_paused(void);
int   ui_log_offset(void);
int   ui_log_visible_rows(void);
void  ui_log_scroll(int lines);
void  ui_log_scroll_to(int y);
RECT  ui_log_thumb(void);

#endif /* MICLINK_UI_DRAW_H */
