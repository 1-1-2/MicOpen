/* ui_app_diag.h — 应用级诊断现场与复制入口
 *
 * 现场摘要只从现有显示派生（接力句、驱动、增益、监听与错误）；复制内容由
 * ui_diag 记录层格式化并遮盖口令。不保存第二套连接事实。
 */
#ifndef MICLINK_UI_APP_DIAG_H
#define MICLINK_UI_APP_DIAG_H

#include "ui_diag.h"

void ui_app_build_diag_scene(UiDiagScene *sc);
void ui_app_copy_log_snapshot(void);
void ui_app_copy_diagnostic(void);

#endif /* MICLINK_UI_APP_DIAG_H */
