/* ui_app_diag.c — 应用级诊断现场与复制动作
 *
 * 把现有显示模型（接力句、驱动、监听、错误）与事件记录层拼成可复制的诊断文本；
 * 不启动/停止会话，不保存连接事实。口令只登记给遮盖层，不进入复制文本。
 */
#define WIN32_LEAN_AND_MEAN
#include "ui_app_diag.h"
#include "app.h"
#include "ui_model.h"
#include "ui_draw.h"
#include "ui_layout.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

/* 当前现场只从现有显示派生取值（接力句、驱动、增益、监听与错误），不另存事实。 */
void ui_app_build_diag_scene(UiDiagScene *sc)
{
    UiStateInput st;
    UiRelayView rv;
    UiMonitorView mv;
    UiErrorView ev;
    UiErrorCopy ec;
    SYSTEMTIME t;
    if (!sc) return;
    memset(sc, 0, sizeof(*sc));
    ui_state_input(&st);
    ui_relay_view(&st, &rv);
    ui_monitor_view(&st, &g_ui.mon, &mv);
    GetLocalTime(&t);
    swprintf(sc->now, 32, L"%04u-%02u-%02u %02u:%02u:%02u",
             t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    swprintf(sc->version, 48, L"MicLink %hs", APP_VERSION);
    wcsncpy(sc->method, ui_method_label(st.transport), 31);
    wcsncpy(sc->state_tag, rv.tag, 31);
    wcsncpy(sc->title, rv.title, 95);
    wcsncpy(sc->next, rv.next, 255);
    wcsncpy(sc->driver, ui_driver_badge(st.driver_state), 63);
    {
        wchar_t gv[64];
        ui_gain_value_text(gv, 64, st.gain_db10);
        swprintf(sc->gain, 96, L"%ls · 扩展增益：%ls", gv, g_ui.gain_ext ? L"开" : L"关");
    }
    wcscpy(sc->mute, st.mute ? L"开" : L"关");
    swprintf(sc->monitor, 128, L"%ls · %ls", mv.badge, mv.volume);
    if (st.has_error) {
        if (st.transport == TRANSPORT_MODE_DIRECT) {
            ui_direct_error_view(g_ui.direct_error, &ec);
            swprintf(sc->error, 384, L"%ls %ls", ec.fact, ec.cause);
            if (MultiByteToWideChar(CP_UTF8, 0, g_ui.direct_error, -1,
                                    sc->error_raw, 384) <= 0)
                sc->error_raw[0] = 0;
            sc->error_raw[383] = 0;
        } else {
            ui_error_view(&st, &ev);
            swprintf(sc->error, 384, L"%ls %ls", ev.fact, ev.cause);
            if (MultiByteToWideChar(CP_UTF8, 0, g_ui.st.last_error, -1,
                                    sc->error_raw, 384) <= 0)
                sc->error_raw[0] = 0;
            sc->error_raw[383] = 0;
        }
    }
}

/* 复制当前记录（暂停时复制冻结快照）；成功/失败都给短暂可见反馈并留一条事件。 */
void ui_app_copy_log_snapshot(void)
{
    int n = ui_log_count();
    wchar_t msg[256];
    int ok;
    ui_log_add_secret_w(g_ui.form_pass);
    if (n <= 0) {
        ui_toast(L"没有可复制的记录");
        ui_mark_dirty();
        return;
    }
    ok = ui_log_copy_all();
    ui_diag_copy_log_feedback(ok, n, msg, 256);
    if (ok) {
        char line[256];
        snprintf(line, sizeof(line), "已复制当前 %d 条记录到剪贴板", n);
        ui_log_add(line, 2);
    } else {
        ui_log_add("复制失败：剪贴板被其他程序占用", 1);
    }
    ui_toast(msg);
    ui_mark_dirty();
}

/* 复制诊断：当前现场 + 最近事件（实时记录，不含口令）；成功/失败都有明确反馈。 */
void ui_app_copy_diagnostic(void)
{
    UiDiagScene sc;
    wchar_t msg[256];
    wchar_t *buf;
    size_t cap = (size_t)(UI_DIAG_RECENT_MAX + 4) * (LOG_LEN + 160) + 4096;
    int n, ok;
    ui_log_add_secret_w(g_ui.form_pass);
    buf = (wchar_t *)malloc(cap * sizeof(wchar_t));
    if (!buf) {
        ui_toast(L"复制诊断失败：内存不足");
        ui_mark_dirty();
        return;
    }
    ui_app_build_diag_scene(&sc);
    n = ui_diag_format(&sc, buf, cap);
    ok = ui_clipboard_put_text(buf);
    free(buf);
    ui_diag_copy_diag_feedback(ok, n, msg, 256);
    if (ok) {
        char line[256];
        snprintf(line, sizeof(line), "已复制诊断摘要和最近 %d 条事件", n);
        ui_log_add(line, 2);
    } else {
        ui_log_add("复制诊断失败：剪贴板被其他程序占用", 1);
    }
    ui_toast(msg);
    ui_mark_dirty();
}
