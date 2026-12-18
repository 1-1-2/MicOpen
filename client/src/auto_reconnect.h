/* auto_reconnect.h — 会话意外中断后的有限自动重连状态机
 *
 * 纯状态 + 注入时钟（毫秒）：不睡眠、不访问网络、不启动会话。调用方负责在
 * ar_poll() 说「开始第 n 次尝试」时真正发起连接；尝试失败/成功回报给这里。
 * 规则：默认关闭；只在已建立的会话意外中断后开始；最多 3 次；等待递增
 * 1.6s → 2.4s → 3.6s；用户主动断开/取消或关闭开关立即停止，绝不自动重启。
 */
#ifndef MICLINK_AUTO_RECONNECT_H
#define MICLINK_AUTO_RECONNECT_H

#include <stdint.h>

enum {
    AR_MAX_ATTEMPTS = 3,
    AR_WAIT_MS_FIRST = 1600,
    AR_WAIT_MS_SECOND = 2400,
    AR_WAIT_MS_THIRD = 3600
};

typedef enum {
    AR_ST_IDLE = 0,        /* 没在重连（可能上次完成了或从未开始） */
    AR_ST_WAITING,         /* 等倒计时到点再发起下一次尝试 */
    AR_ST_TRYING,          /* 正在尝试（调用方已发起一次连接） */
    AR_ST_EXHAUSTED,       /* 3 次都失败，已停止 */
    AR_ST_CANCELED,        /* 用户取消 */
    AR_ST_DISABLED         /* 设置里关闭了自动重连，停止 */
} ArState;

typedef enum {
    AR_CANCEL_NONE = 0,
    AR_CANCEL_USER = 1,
    AR_CANCEL_SETTING = 2
} ArCancelReason;

typedef enum {
    AR_END_MANUAL = 0,          /* 用户主动断开/取消：永不触发自动重连 */
    AR_END_UNEXPECTED = 1,      /* 会话意外中断；仅 established 且开关开启才试 */
    AR_END_CONNECT_FAILED = 2,  /* 首次连接没建立：不是意外断线 */
    AR_END_STARTUP_FAILED = 3   /* 启动自动连接的一次尝试失败：停止，交还手动 */
} ArEndReason;

typedef struct {
    int enabled;                /* 设置开关的镜像 */
    int state;                  /* ArState */
    int attempt;                /* 当前/下一次尝试序号 1..3；空闲为 0 */
    uint64_t wait_start_ms;     /* 本次等待开始时间 */
    uint64_t wait_ms;           /* 本次等待时长 1600/2400/3600 */
    int cancel_reason;          /* ArCancelReason */
} AutoReconnect;

void ar_init(AutoReconnect *ar, int enabled);
int  ar_is_active(const AutoReconnect *ar);   /* WAITING 或 TRYING */
int  ar_is_trying(const AutoReconnect *ar);
int  ar_backoff_ms(int attempt);              /* 1→1600, 2→2400, 3→3600，其余 0 */

/* 开关变化：关闭且当前活跃时立即进入 AR_ST_DISABLED 并停止。返回是否取消了活跃的重连。 */
int  ar_set_enabled(AutoReconnect *ar, int enabled, uint64_t now);

/* 会话结束事件的总入口：手动断线/取消永不触发；只有已建立会话的意外中断且开关开启
 * 才开始第 1 次等待。返回 1 表示已开始自动重连，0 表示没有。 */
int  ar_on_session_end(AutoReconnect *ar, ArEndReason reason, int established,
                       uint64_t now);

/* 等待到点返回 1 并进入 AR_ST_TRYING；调用方据此发起对应次数的连接尝试。 */
int  ar_poll(AutoReconnect *ar, uint64_t now);
/* 一次尝试失败：未到 3 次则安排下一次等待并返回 1；第 3 次失败进入 AR_ST_EXHAUSTED 并返回 0。 */
int  ar_attempt_failed(AutoReconnect *ar, uint64_t now);
/* 一次尝试建连成功：回到 AR_ST_IDLE（开关保持；下一次意外断线从第 1 次重新开始）。 */
void ar_attempt_succeeded(AutoReconnect *ar);
/* 取消活跃重连；返回 1 表示确实取消了一次活跃重连。 */
int  ar_cancel(AutoReconnect *ar, ArCancelReason reason);
/* 距离下一次尝试还差的毫秒数（只在 AR_ST_WAITING 时非 0）。 */
int  ar_remaining_ms(const AutoReconnect *ar, uint64_t now);
/* 手动开始新连接/重试前清掉上一次的终态（EXHAUSTED/CANCELED/DISABLED），保留 enabled。 */
void ar_reset_outcome(AutoReconnect *ar);

#endif /* MICLINK_AUTO_RECONNECT_H */
