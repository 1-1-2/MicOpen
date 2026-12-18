/* auto_reconnect.c — 有限、可取消的自动重连状态机（纯状态 + 注入时钟） */
#include "auto_reconnect.h"
#include <limits.h>
#include <string.h>

int ar_backoff_ms(int attempt)
{
    switch (attempt) {
    case 1: return AR_WAIT_MS_FIRST;
    case 2: return AR_WAIT_MS_SECOND;
    case 3: return AR_WAIT_MS_THIRD;
    default: return 0;
    }
}

void ar_init(AutoReconnect *ar, int enabled)
{
    if (!ar) return;
    memset(ar, 0, sizeof(*ar));
    ar->enabled = enabled ? 1 : 0;
    ar->state = AR_ST_IDLE;
}

int ar_is_active(const AutoReconnect *ar)
{
    return ar && (ar->state == AR_ST_WAITING || ar->state == AR_ST_TRYING);
}

int ar_is_trying(const AutoReconnect *ar)
{
    return ar && ar->state == AR_ST_TRYING;
}

int ar_cancel(AutoReconnect *ar, ArCancelReason reason)
{
    if (!ar || !ar_is_active(ar)) return 0;
    ar->state = (reason == AR_CANCEL_SETTING) ? AR_ST_DISABLED : AR_ST_CANCELED;
    ar->cancel_reason = (int)reason;
    ar->wait_start_ms = 0;
    ar->wait_ms = 0;
    return 1;
}

int ar_set_enabled(AutoReconnect *ar, int enabled, uint64_t now)
{
    int was_active;
    (void)now;
    if (!ar) return 0;
    was_active = ar_is_active(ar);
    if (!enabled && was_active && ar->enabled)
        ar_cancel(ar, AR_CANCEL_SETTING);
    ar->enabled = enabled ? 1 : 0;
    return (was_active && !enabled) ? 1 : 0;
}

int ar_on_session_end(AutoReconnect *ar, ArEndReason reason, int established,
                      uint64_t now)
{
    if (!ar) return 0;
    if (reason == AR_END_MANUAL) {
        if (ar_is_active(ar)) ar_cancel(ar, AR_CANCEL_USER);
        return 0;
    }
    if (reason != AR_END_UNEXPECTED || !established || !ar->enabled) return 0;
    if (ar_is_active(ar)) return 0;
    ar->state = AR_ST_WAITING;
    ar->attempt = 1;
    ar->wait_start_ms = now;
    ar->wait_ms = (uint64_t)ar_backoff_ms(1);
    ar->cancel_reason = AR_CANCEL_NONE;
    return 1;
}

int ar_poll(AutoReconnect *ar, uint64_t now)
{
    if (!ar || ar->state != AR_ST_WAITING) return 0;
    if (now < ar->wait_start_ms) return 0;
    if (now - ar->wait_start_ms < ar->wait_ms) return 0;
    ar->state = AR_ST_TRYING;
    ar->wait_start_ms = 0;
    return 1;
}

int ar_attempt_failed(AutoReconnect *ar, uint64_t now)
{
    if (!ar || ar->state != AR_ST_TRYING) return 0;
    if (ar->attempt >= AR_MAX_ATTEMPTS) {
        ar->state = AR_ST_EXHAUSTED;
        ar->wait_start_ms = 0;
        ar->wait_ms = 0;
        return 0;
    }
    ar->attempt++;
    ar->wait_start_ms = now;
    ar->wait_ms = (uint64_t)ar_backoff_ms(ar->attempt);
    ar->state = AR_ST_WAITING;
    return 1;
}

void ar_attempt_succeeded(AutoReconnect *ar)
{
    if (!ar) return;
    if (ar->state != AR_ST_TRYING && ar->state != AR_ST_WAITING) return;
    ar->state = AR_ST_IDLE;
    ar->attempt = 0;
    ar->wait_start_ms = 0;
    ar->wait_ms = 0;
    ar->cancel_reason = AR_CANCEL_NONE;
}

int ar_remaining_ms(const AutoReconnect *ar, uint64_t now)
{
    uint64_t deadline, left;
    if (!ar || ar->state != AR_ST_WAITING) return 0;
    deadline = ar->wait_start_ms + ar->wait_ms;
    if (now >= deadline) return 0;
    left = deadline - now;
    if (left > (uint64_t)INT_MAX) return INT_MAX;
    return (int)left;
}

void ar_reset_outcome(AutoReconnect *ar)
{
    if (!ar || ar_is_active(ar)) return;
    ar->state = AR_ST_IDLE;
    ar->attempt = 0;
    ar->wait_start_ms = 0;
    ar->wait_ms = 0;
    ar->cancel_reason = AR_CANCEL_NONE;
}
