/* startup.h — 「启动时自动连接上次设备」的一次性计划
 *
 * 默认关闭；开启后也只尝试一次：失败即停止并交还手动，成功也不自动开启
 * 监听。口令不属于持久化偏好，因此无线直连永远不在启动时自动加入；
 * USB 只记住上次设备提示，也绝不自动连接。真正的连接动作由调用方执行。
 */
#ifndef MICLINK_STARTUP_H
#define MICLINK_STARTUP_H

#include "prefs.h"

typedef enum {
    STARTUP_PLAN_OFF = 0,          /* 开关关闭 */
    STARTUP_PLAN_NO_TARGET,        /* 开启了，但没有记住可连接的 Wi-Fi 地址 */
    STARTUP_PLAN_INVALID_WIFI,     /* 记住的 Wi-Fi 地址/端口不合法 */
    STARTUP_PLAN_MANUAL_DIRECT,    /* 直连口令不落盘，必须手动输入口令加入 */
    STARTUP_PLAN_MANUAL_USB,       /* USB 只恢复设备提示，必须手动连接 */
    STARTUP_PLAN_MANUAL_BLUETOOTH, /* 记住的设备当前未配对/不可用 */
    STARTUP_PLAN_WIFI,             /* 可按记住的 Wi-Fi 地址尝试一次 */
    STARTUP_PLAN_BLUETOOTH         /* 可按记住的已配对蓝牙设备尝试一次 */
} StartupPlanKind;

typedef struct {
    StartupPlanKind kind;
    int should_attempt;
    int transport;
    const wchar_t *note;           /* 短说明（用于日志/设置） */
} StartupPlan;

/* 只读计划：不启动连接、不修改偏好。bt_paired_match 表示当前探测到的
 * 已配对列表里是否存在 Prefs.bt_addr 这台设备。 */
StartupPlan startup_plan(const Prefs *prefs, int bt_paired_match);

typedef struct {
    int eligible;
    int attempts;
    int done;
    int succeeded;
    int failed;
} StartupOnce;

void startup_once_init(StartupOnce *s, const StartupPlan *plan);
/* 仅允许第一次返回 1 并记一次尝试；后续（无论前一次成功或失败）都返回 0。 */
int  startup_once_should_attempt(StartupOnce *s);
void startup_once_result(StartupOnce *s, int ok);

#endif /* MICLINK_STARTUP_H */
