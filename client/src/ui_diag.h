/* ui_diag.h — Windows 04「排查」：事件记录、快照、复制诊断与敏感值遮盖
 *
 * 纯内存的记录/显示派生层：事件来自现有错误与状态来源（引擎日志、连接动作、
 * 驱动状态），不保存连接事实，也不启动/停止任何会话。最新事件在下标 0。
 * 事件只在本进程运行期间保留；清空只影响这份记录与排查显示。
 */
#ifndef MICLINK_UI_DIAG_H
#define MICLINK_UI_DIAG_H

#include "app.h"
#include <stddef.h>

#define UI_DIAG_RECENT_MAX   20    /* 「复制诊断」附带的最近事件条数 */
#define UI_DIAG_SECRET_SLOTS 32    /* 记住最近输入过的口令，只用于遮盖 */
#define UI_DIAG_SECRET_MAX   96
#define UI_DIAG_TEXT_W       1024  /* UTF-8 事件展开为宽字符的临时缓冲上限 */

/* 复制诊断时的当前现场摘要；由现有显示派生（接力句、驱动、增益、监听、错误）
 * 填好。它只用于复制的文本，不参与任何状态判断。 */
typedef struct {
    wchar_t now[32];
    wchar_t version[48];
    wchar_t method[32];
    wchar_t state_tag[32];
    wchar_t title[96];
    wchar_t next[256];
    wchar_t driver[64];
    wchar_t gain[96];
    wchar_t mute[16];
    wchar_t monitor[128];
    wchar_t error[384];
    wchar_t error_raw[384];
} UiDiagScene;

/* 记录（最新在上；最多 LOG_LINES 条） */
void ui_log_add(const char *s, int kind);
int  ui_log_count(void);
const LogLine *ui_log_get(int i);
void ui_log_clear(void);
void ui_log_toggle_pause(void);
int  ui_log_paused(void);
const wchar_t *ui_log_level_label(int kind);

/* 滚动位置归记录层所有；视图层只提供可见行数。 */
int  ui_log_offset(void);
void ui_log_set_offset(int offset);
void ui_diag_scroll(int lines, int visible_rows);

/* 敏感值登记：只保存在内存里；登记后所有事件、快照与诊断文本里出现的值都会
 * 被替换为 ***。已记录的事件也会被重新清洗。 */
void ui_log_add_secret_w(const wchar_t *secret);
void ui_log_add_secret_utf8(const char *secret);

/* 复制文本（宽字符，调用方分配）。返回夹带的记录/事件条数。 */
int ui_log_format_snapshot(wchar_t *out, size_t cap);
int ui_diag_format(const UiDiagScene *scene, wchar_t *out, size_t cap);

/* 复制结果反馈：成功或失败都有明确文字。 */
void ui_diag_copy_log_feedback(int ok, int count, wchar_t *out, int cap);
void ui_diag_copy_diag_feedback(int ok, int count, wchar_t *out, int cap);

#endif /* MICLINK_UI_DIAG_H */
