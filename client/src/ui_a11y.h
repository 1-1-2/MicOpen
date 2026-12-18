/* ui_a11y.h — 04 Windows 主窗口的键盘焦点清单与 MSAA 读屏接缝
 *
 * 这里只从现有 UiLayout / UiModel 投影出「可读名称、角色、状态、值」，
 * 不保存连接事实，也不另造一套业务状态。屏幕阅读器（MSAA）与键盘焦点
 * 导航共用同一份控件清单，保证可见文字与读出的名称一致。
 */
#ifndef MICLINK_UI_A11Y_H
#define MICLINK_UI_A11Y_H

#include "app.h"

typedef struct {
    int    id;              /* 控件 ID_*；纯状态文字项为 0 */
    DWORD  role;            /* ROLE_SYSTEM_* */
    DWORD  state;           /* STATE_SYSTEM_* */
    int    focusable;       /* 可以成为 Tab 焦点（禁用时不参与） */
    wchar_t name[512];
    wchar_t value[256];
    wchar_t desc[320];
    wchar_t action[16];     /* 默认动作；无动作为空 */
} UiA11yItem;

/* 按当前界面派生出可访问子项（含非焦点的状态文字）。返回写入的项数。 */
int  ui_a11y_build(UiA11yItem *out, int cap);
/* 下一个 / 上一个可聚焦控件 id；找不到当前焦点时从首/尾开始。 */
int  ui_a11y_focus_step(int current_id, int dir);
/* 控件的客户区矩形；纯状态项或当前不存在的控件返回 0。 */
int  ui_a11y_rect(int control_id, RECT *out);

/* WndProc 的 WM_GETOBJECT 处理：返回 LresultFromObject 的结果（0 表示未处理）。 */
LRESULT ui_a11y_wm_getobject(HWND hwnd, WPARAM wparam, LPARAM lparam);

/* 读屏事件（挂在 UI 线程上调用）。 */
void ui_a11y_notify_focus(int control_id);
void ui_a11y_notify_state(void);
void ui_a11y_notify_value(void);
void ui_a11y_notify_live(void);

/* main.c 提供：键盘/读屏共用的焦点设置与默认动作。 */
void ui_focus_control(int control_id, int by_keyboard);
void ui_activate_control(int control_id);

#endif /* MICLINK_UI_A11Y_H */
