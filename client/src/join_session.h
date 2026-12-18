#ifndef MICLINK_JOIN_SESSION_H
#define MICLINK_JOIN_SESSION_H

#include "app.h"
#include "join.h"

/* Formal “phone creates the group, PC joins” connection kernel.
 *
 * One session owns exactly one join attempt (per-attempt WLAN profile, metric
 * change, optional firewall rule) plus the engine session bound to the P2P
 * IPv4.  The session worker performs the join, starts the engine, monitors
 * the session, and on stop/failure stops the engine and rolls back only what
 * that attempt changed.  No user-facing entry point is added here (ticket 03
 * wires the UI to this kernel). */

enum {
    MIC_JOIN_SESSION_IDLE = 0,
    MIC_JOIN_SESSION_JOINING = 1,
    MIC_JOIN_SESSION_ACTIVE = 2,
    MIC_JOIN_SESSION_ERROR = 3
};

typedef struct {
    char interface_name[256];  /* selected wireless NIC friendly name (required) */
    char ssid[33];             /* phone-displayed group name (required) */
    char passphrase[64];       /* phone-displayed passphrase; never logged/stored */
    char host[64];             /* optional phone P2P IPv4; empty = joined interface gateway */
    int port;                  /* control port 1..65535 */
    int media_port;            /* UDP media port 0=random / 1..65535=fixed */
    int rate;                  /* 8000 / 16000 / 48000 */
    int buffer_ms;             /* 26 / 60 / 120 */
    int gain_db10;             /* -600..140 in 0.1 dB */
    DevFeedMode feed;          /* DEV_FEED_IOCTL / DEV_FEED_WRITE */
    int non_broadcast;         /* default 1: phone GO SSID is not broadcast */
} MicJoinSessionConfig;

typedef struct {
    int phase;                 /* MIC_JOIN_SESSION_* */
    int engine_started;        /* engine worker currently owns the session */
    int canceled;              /* an in-progress join was cancelled */
    char local_ipv4[16];       /* P2P address bound to control/media/receipt sockets */
    char host[64];             /* phone P2P address used for control connection */
    char error[256];           /* last failure/rollback reason (empty when none) */
} MicJoinSessionStatus;

/* Sensible defaults: control port 8125, random media port, 48 kHz, 60 ms,
 * 0 dB, IOCTL feed, non-broadcast phone GO, host derived from the gateway. */
void mic_join_session_config_init(MicJoinSessionConfig *cfg);

/* Start an asynchronous join+engine session.  Returns 1 when the worker was
 * created (status becomes JOINING), 0 on invalid config or an already active
 * session.  `error` explains a synchronous rejection.  On join/handshake
 * failure the worker stops the engine and rolls back automatically and the
 * phase becomes ERROR; starting again is allowed. */
int mic_join_session_start(const MicJoinSessionConfig *cfg, char *error, int cap);

/* Request cancellation of an in-progress session (non-blocking).  The worker
 * stops the engine and rolls back; use mic_join_session_status() to observe
 * the terminal phase. */
void mic_join_session_cancel(void);

/* Cancel (if needed), stop the engine, wait for the session worker to finish
 * its rollback, and return to IDLE.  Safe to call repeatedly. */
void mic_join_session_stop(void);
/* Same as mic_join_session_stop, but copies the terminal worker status
 * (phase/error/canceled) before the slot is reset.  Used by the UI to keep a
 * targeted rollback failure visible even when the user cancelled. */
void mic_join_session_stop_with_status(MicJoinSessionStatus *terminal);

/* Copy a thread-safe snapshot of the current phase/P2P address/last error. */
void mic_join_session_status(MicJoinSessionStatus *out);

#endif
