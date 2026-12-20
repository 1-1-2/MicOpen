/* ui_layout.h — 04 Windows 控制台布局与命中矩形
 *
 * 固定结构：标题条 · 顶部接力横条 · 三栏（接入 / 通道 / 输出与监听）· 底部会话条。
 * 三栏职责永不消失；状态只改变内容与可用性。窗口宽于 1024 逻辑像素时三栏舒展，
 * 窄于 1024 时控制台横向滚动（虚拟画布宽 1024），不缩小中文字号。
 */
#ifndef MICLINK_UI_LAYOUT_H
#define MICLINK_UI_LAYOUT_H

#include "app.h"
#include "ui_model.h"

#define UI_PAD_X          20   /* 窗口左右页边（逻辑 px） */
#define UI_COL_PAD        18   /* 每栏左右内距 */
#define UI_RELAY_H        106  /* 顶部接力横条高度 */
#define UI_FOOTER_H       34   /* 底部会话条高度 */
#define UI_MIN_CONTENT_W  1024 /* 控制台虚拟最小宽度（逻辑 px） */

typedef struct {
    RECT title;
    RECT btn_min, btn_max, btn_close, btn_theme, btn_settings;
    RECT relay;
    RECT console_clip;          /* 控制台可视区（客户区坐标） */
    RECT col_access, col_channel, col_output;

    /* 接入栏交互区 */
    RECT seg_trans[4];
    RECT ed_host, ed_port, ed_media;
    RECT ed_bt;                  /* 蓝牙高级：手动 12 位地址输入框 */
    RECT ed_ssid, ed_pass, btn_pass;
    RECT btn_wps;
    RECT btn_wps_manual;
    RECT adapter_rows[8];
    int  adapter_row_count;
    RECT btn_adv;
    RECT seg_rate[3], seg_buf[3];
    RECT btn_conn;
    RECT btn_error_diag;
    RECT lock_box;               /* 蓝牙 / USB 连接期间只读摘要框 */
    RECT err_box;                /* 蓝牙 / USB / Wi-Fi 就地错误块 */

    /* 蓝牙 / USB 接入字段（仅空闲且当前方式时有效） */
    RECT btn_bt_manual;          /* 高级：「改用手动输入 12 位蓝牙地址」 */
    RECT btn_bt_recheck;
    RECT btn_bt_settings;
    RECT bt_dev[UI_BT_MAX_PAIRED];
    int  bt_dev_count;
    RECT bt_notice;              /* 未配对提示块 */
    RECT bt_list_hint;
    RECT bt_adv_hint;
    RECT usb_notice;             /* USB 状态块（标题 + 说明 + 操作） */
    RECT btn_usb_recheck;
    RECT btn_usb_help;
    RECT usb_dev[UI_USB_MAX_DEVICES];
    int  usb_dev_count;
    RECT usb_hint;
    RECT usb_help_body;          /* 「准备 ADB（只需一次）」 */

    /* 通道栏交互区 */
    RECT slider;
    RECT sw_mute;
    RECT sw_gainext;

    /* 输出与监听栏交互区 */
    RECT out_driver_act;
    RECT out_driver_alt;
    RECT btn_uninstall, btn_help;
    RECT btn_monitor;
    RECT sw_monitor, slider_mon, cb_mon_device;

    /* 底部与滚动 */
    RECT footer, btn_diag, btn_copy_diag;
    RECT scroll_h_track, scroll_v_track;
    int  max_scroll_x, max_scroll_y;
    int  content_h;

    /* 排查抽屉（仅 diag_open 时有效） */
    RECT diag_panel, diag_close, diag_pause, diag_copy, diag_clear;
    RECT log_body, log_track;

    /* 设置抽屉（仅 settings_open 时有效；覆盖标题条下方到会话条上方） */
    RECT set_panel, set_body, set_close;
    RECT set_h_remember, set_rows[4], set_memory_note, set_pass_note;
    RECT set_clear, set_clear_guard;
    RECT set_h_choices, set_choice1, set_sw1, set_txt1, set_choice2, set_sw2, set_txt2;
    RECT set_h_startup, set_startup_note;
    RECT set_scroll_track;
    int  set_content_h, set_max_scroll, set_scroll_pos;
} UiLayout;

extern UiLayout g_lo;

int ui_title_h(void);
int ui_relay_h(void);
int ui_footer_h(void);

void ui_layout_compute(void);
int  ui_hit_test(int x, int y);

/* 应用级适配（ui_app_state.c 实现）：把现有引擎快照/UI 状态投影为纯显示输入；
 * 从当前表单快照构造 Wi-Fi 校验。它们只读当前状态，不保存第二套事实。 */
void ui_state_input(UiStateInput *out);
void ui_current_wifi_validation(UiWifiValidation *out);
void ui_current_direct_validation(UiDirectValidation *out);
int  ui_direct_adapter_count(void);
int  ui_direct_selected_index(void);
void ui_direct_adapter_get(int index, UiDirectAdapter *out);
void ui_current_direct_summary(UiDirectSummary *out, const char *local_ipv4);
void ui_current_bt_view(UiBluetoothView *out);
void ui_current_usb_view(UiUsbView *out);
void ui_current_error_view(UiErrorView *out);
int  ui_current_lock_summary(UiSummaryRow *rows, int capacity);
/* 清空记忆 / 自动重连设置是否被进行中的会话或重连锁住（ui_app_state.c 实现）。 */
int  ui_session_locked(void);

#endif /* MICLINK_UI_LAYOUT_H */
