/* ui_app_state.h — 应用状态适配（g_ui 与纯显示模型之间的只读投影）
 *
 * 把窗口壳持有的会话/驱动/表单快照折成 UiStateInput 与各显示派生输入；
 * 不保存第二套连接事实，也不修改会话或网络。实现见 ui_app_state.c。
 */
#ifndef MICLINK_UI_APP_STATE_H
#define MICLINK_UI_APP_STATE_H

#include "app.h"
#include "ui_layout.h"

/* 重新枚举本机无线/有线网卡候选；只读 WLAN 信息，不连接或修改网络。 */
void ui_app_refresh_direct_adapters(void);
/* 启动表单里的采样率/缓冲档位换算（窗口壳与显示适配共用）。 */
int ui_rate_from_seg(int seg);
int ui_buf_ms_from_idx(int idx);

#endif /* MICLINK_UI_APP_STATE_H */
