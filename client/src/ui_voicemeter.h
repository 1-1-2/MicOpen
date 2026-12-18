/* ui_voicemeter.h — 04 通道主表的读数平滑与峰值保持
 *
 * 引擎已经通过 eng_frame_process 给出两种口径的即时电平：
 *   来自手机 = level_phone/db_phone（协议推流音量之后、本地增益之前）
 *   信号电平 = level/peak/db（本地增益之后、本地静音之前）
 * 这里只做 UI 展示平滑与峰值保持（1.2s），不改变任何真实音频状态。
 */
#ifndef MICLINK_UI_VOICEMETER_H
#define MICLINK_UI_VOICEMETER_H

#include "app.h"

/* 0 = 无信号，1 = 正常，2 = 过载（主循环据此决定是否高频重绘） */
int   ui_meter_state(void);

/* 每帧调用：读取引擎电平并按 04 口径给出显示用 dBFS（-96 = 无信号）。 */
void  ui_meter_update(const EngineStats *st, int running);
void  ui_meter_reset(void);

float ui_meter_phone_db(void);    /* 来自手机 dBFS */
float ui_meter_signal_db(void);   /* 信号电平 dBFS（增益后、静音前） */
float ui_meter_peak_db(void);     /* 主表峰值保持 dBFS */
float ui_meter_cur_db(void);      /* 兼容旧调用：= 信号电平 */

#endif /* MICLINK_UI_VOICEMETER_H */
