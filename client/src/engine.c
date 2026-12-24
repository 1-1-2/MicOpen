/* engine.c — 协议引擎
 *
 * 实现 WO Mic Wi-Fi 协议 v1 的 PC 侧（连接发起方）：
 *   TCP 8125 控制面：101 hello → 102 音频参数 → 103 开始 → 105 心跳(1s) → 104 停止
 *   UDP 媒体面：手机单向下发，头格式 C（variant=4）
 *       [04 00][len:u16BE][seq:u16BE][ts:u32BE][vol:u8][payload]
 *   收到 Opus 包 → 解码 → 重采样到 48 kHz/16bit/mono → 入用户态抖动队列 →
 *   独立灌音线程按 QPC 匀速（微重采样吸收晶振差）写给监听与 WO Mic 驱动。
 *
 * 与上一版的三处关键差异（都是 P0）：
 *   1. 灌音改成 devio 的完整握手序列（0x222000 在 2022 驱动上 51/51 失败）；
 *   2. **全进程只开一次 \\.\WOMic**：eng_device_available() 不再自己 CreateFile
 *      （每次 CreateFile 都会把驱动的门控清零，实测会让另一个句柄立刻静音）；
 *   3. 输出固定 48 kHz / 16 bit / 单声道：驱动只搬运字节不做重采样，
 *      喂 44.1k 会变调且不报错（E3 实测：1000Hz → 1088Hz），所以 8k/16k 协商时
 *      由本文件做整数倍上采样（48000/16000=3、48000/8000=6）。
 *
 * 依赖：ws2_32（系统自带）。Opus 静态优先（见 opusdec.c）。
 */
#include "app.h"
#include "transport.h"
#include "monitor.h"
#include "devio.h"
#include "opusdec.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mmsystem.h>          /* R-39 监听：waveOut（winmm） */
#include <process.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

#define MAX_PKT          2048
#define DEV_RATE         48000          /* 驱动硬要求：不设成别的值 */
#define DEV_SAMPLES_20MS (DEV_RATE / 50)   /* 960 */
#define DEV_FRAME_BYTES  (DEV_SAMPLES_20MS * 2)  /* 1920 */

static volatile LONG g_run;
/* 当前会话的不可变启动单副本：由 eng_start 校验后一次写入，worker 只读。 */
static EngLaunch     g_launch;
/* worker 结束事件：worker 自己完成资源回收后置位；eng_stop 等它而不再轮询。 */
static HANDLE        g_done;
static int           g_done_inited;
static SOCKET        g_tcp = INVALID_SOCKET, g_udp = INVALID_SOCKET;
/* R-38w 对账通道：旁路 UDP（media_port+1）。只在收到探针时回 report，
 * 绝不主动发 —— 对官方客户端零影响。 */
static SOCKET        g_side = INVALID_SOCKET;
static int           g_echo_state;      /* 0 未启用 / 1 正常 / 2 对端未回执 */
static int           g_echo_probes;
static DWORD         g_echo_warned;
static CRITICAL_SECTION g_cs;
static int           g_cs_inited;
static EngineStats   g_st;
static LogFn         g_log;

static volatile LONG g_gain_db10 = 0;      /* 本地增益，0.1 dB（eng_set_gain_db） */
/* R-47 扩展增益范围：0 = 上限 +6 dB（常态）；1 = +14 dB（501%，过载档）。
 * 与 UI 共用 ui_draw.h 的 GAIN_DB10_MAX / GAIN_DB10_MAX_EXT，不另留一份常量。 */
static int g_gain_ext = 0;
static volatile LONG g_mute;               /* D-06：静音（灌音前零填充） */

/* 协议音量字节 vol（格式 C 头第 10 字节，0..9）。只在变化时打一次日志，
 * 免得每 20 ms 刷一行把事件面板冲掉。 */
static int           g_vol      = 5;       /* 当前生效的 vol（5 = 原样） */
static int           g_vol_seen;           /* 本会话是否已经见过 vol 字节 */
static int           g_vol_warn;           /* vol 越界只提示一次 */

/* 丢包统计：seq 是 16 位循环计数，只认「向前跳号」。
 * 直接拿 (seq - last - 1) 会在乱序/重连时下溢成 65535，丢包率瞬间爆表。 */
static int           g_seq_valid;
static uint16_t      g_next_seq;

/* R-01：无音频超时提示（防火墙引导）。
 * 场景：TCP 三步全绿但 UDP 入站被防火墙拦 → 一个媒体包都收不到，统计全 0，
 * 界面毫无提示，用户只能靠猜。条件卡得很死：START 发出后 5 秒零包才提示
 * （协议里 START 后手机立即发包），一次性不刷屏；收到首个媒体包即清理。 */
static DWORD  g_start_at;         /* 103 START 发出时刻 */
static int    g_got_media;        /* 本会话是否收到过媒体包 */
static int    g_fw_hint_shown;    /* 防火墙提示是否已显示 */

/* 抖动估计：UDP 帧间隔的 EMA（D-14 状态栏/会话统计的「抖动」读数）。
 * 手机端固定 20 ms 一帧，到达间隔的抖动就是网络抖动的直接体现；
 * 旧的硬编码 20 会让读数永远是 20 ms，是个假读数。
 * 口径：只反映到达间隔的抖动，不是端到端延迟。 */
static DWORD         g_last_frame_at;
static double        g_lat_ema;

static int16_t       g_decbuf[DEV_SAMPLES_20MS];
static int16_t       g_feedbuf[DEV_SAMPLES_20MS];
static int16_t       g_meterbuf[DEV_SAMPLES_20MS];

/* ------------------------------------------------------------ 日志 */
static void elog_lvl(int kind, const char *fmt, ...)
{
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    _vsnprintf(buf, sizeof(buf) - 1, fmt, ap);
    va_end(ap);
    buf[sizeof(buf) - 1] = 0;
    if (g_log) g_log(buf, kind);
}

static void elog(const char *fmt, ...)
{
    va_list ap;
    char buf[512];
    va_start(ap, fmt);
    _vsnprintf(buf, sizeof(buf) - 1, fmt, ap);
    va_end(ap);
    buf[sizeof(buf) - 1] = 0;
    elog_lvl(0, "%s", buf);
}

/* WARN 级（事件面板橙色）：可疑但没坏，例如"对端未回执""监听打不开" */
static void elog_warn(const char *fmt, ...)
{
    va_list ap;
    char buf[512];
    va_start(ap, fmt);
    _vsnprintf(buf, sizeof(buf) - 1, fmt, ap);
    va_end(ap);
    buf[sizeof(buf) - 1] = 0;
    elog_lvl(3, "%s", buf);
}

/* ERROR 级（事件面板红色；「复制全部」同样收入） */
static void elog_err(const char *fmt, ...)
{
    va_list ap;
    char buf[512];
    va_start(ap, fmt);
    _vsnprintf(buf, sizeof(buf) - 1, fmt, ap);
    va_end(ap);
    buf[sizeof(buf) - 1] = 0;
    elog_lvl(1, "%s", buf);
}

/* ------------------------------------------------------- 采样率转换 */
/* 48000 / {48000,16000,80000} 都是整数倍：{1,3,6}。线性插值足够（人耳不敏感，
 * 且驱动侧本来就是「只搬字节」的简单环形缓冲，没必要上 soxr）。 */
static void upsample_int(const int16_t *in, int n, int16_t *out, int factor)
{
    int i, k;
    if (factor <= 1 || n <= 0) { memcpy(out, in, (size_t)n * sizeof(int16_t)); return; }
    for (i = 0; i < n; i++) {
        int a = in[i];
        int b = (i + 1 < n) ? in[i + 1] : in[i];
        for (k = 0; k < factor; k++) {
            int v = a + ((b - a) * k) / factor;
            if (v > 32767) v = 32767;
            if (v < -32768) v = -32768;
            out[i * factor + k] = (int16_t)v;
        }
    }
}

/* 本地增益（R-31）：按 dB 算倍率 pow(10, dB/20)，-60 dB = 0.001 倍（不是 0）。
 * 旧实现存百分比并在 pos→gain 里做 `v<=1 → 0`，-38 dB 就掉成静音，
 * 而且 -60…-36 dB 整段被压进 0.1%…1.6% 的窄区间，半条轨道不可用。 */
static void apply_gain_db(int16_t *p, int n, int gain_db10)
{
    double m = pow(10.0, (double)gain_db10 / 200.0);
    int i;
    if (n <= 0) return;
    if (gain_db10 == 0) return;                /* 0.0 dB = 原样，省一次乘 */
    for (i = 0; i < n; i++) {
        int v = (int)((double)p[i] * m + (m >= 0 ? 0.5 : -0.5));
        if (v > 32767) v = 32767;
        if (v < -32768) v = -32768;
        p[i] = (int16_t)v;
    }
}

/* 协议音量字节 vol（0..9，5 = 原样，每档 6 dB）—— 必须在灌入驱动前对 PCM 生效。
 * 老实现把 vol 从包头里读出来就丢掉了，于是手机上调推流音量，PC 这边的听感
 * 毫无变化（CI 的 C08 只验"包里字节对不对"，没验"PC 有没有按它处理"）。
 *
 *   0     → 静音：零填充，**推流继续**（不中断会话、不停止写驱动）
 *   1..4  → 算术右移 (5 - vol) 位：−24/−18/−12/−6 dB
 *   5     → 原样
 *   6..9  → 左移 (vol - 5) 位：+6/+12/+18/+24 dB，**int16 饱和钳制**
 *           （左移溢出若回绕就是一耳朵爆音，必须钳在 ±32767）
 *
 * 顺序固定：先 vol 位移，再 apply_gain() 叠加本地增益。 */
static void apply_vol(int16_t *p, int n, int vol)
{
    int i, s;
    if (n <= 0 || vol == 5) return;
    if (vol == 0) {
        memset(p, 0, (size_t)n * sizeof(int16_t));
        return;
    }
    if (vol < 5) {
        s = 5 - vol;                                  /* 1..4 */
        for (i = 0; i < n; i++)
            p[i] = (int16_t)((int)p[i] >> s);         /* 算术右移：负数高位补 1 */
        return;
    }
    s = vol - 5;                                      /* 1..4 */
    for (i = 0; i < n; i++) {
        int v = (int)p[i] << s;
        if (v > 32767) v = 32767;                     /* 饱和，不回绕 */
        if (v < -32768) v = -32768;
        p[i] = (int16_t)v;
    }
}

/* 单帧 PCM 的 04 通道后处理（公开接缝，test_architecture 用确定性 PCM 验证）：
 *   来自手机（phone_rms）在本地增益之前测；信号电平（signal_rms）在本地增益之后、
 *   本地静音之前测；本地静音只清零输出样本，不改写两个读数。 */
static float pcm_rms(const int16_t *p, int n)
{
    double acc = 0.0;
    int i;
    if (!p || n <= 0) return 0.0f;
    for (i = 0; i < n; i++) {
        double v = (double)p[i] / 32768.0;
        acc += v * v;
    }
    return (float)sqrt(acc / (double)n);
}

void eng_frame_process(int16_t *pcm, int samples, int vol, int gain_db10,
                       int mute, EngFrameMeter *out)
{
    float phone = 0.0f, signal = 0.0f;
    if (vol < 0) vol = 0;
    if (vol > 9) vol = 9;
    if (pcm && samples > 0) {
        apply_vol(pcm, samples, vol);
        phone = pcm_rms(pcm, samples);
        apply_gain_db(pcm, samples, gain_db10);
        signal = pcm_rms(pcm, samples);
        if (mute) memset(pcm, 0, (size_t)samples * sizeof(int16_t));
    }
    if (out) {
        out->phone_rms = phone;
        out->signal_rms = signal;
    }
}

/* ------------------------------------------------ 灌音抖动队列与节奏写线程
 * 为什么不能“收到一包就立刻写一包”：
 *   1) 网络到达是突发的（实测同 tick 连到多包、间隔可达 140ms），驱动环容量上限只有
 *      120ms，小于最坏网络空窗；
 *   2) 驱动 RingWrite 在环满时只写 min(len, free) 字节并悄悄丢弃余量，IOCTL 0x222001
 *      恒返回未实现把截断完全藏起来，造成一帧中间缺一段的相位破音（不是静音）；
 *   3) 驱动 RingRead 欠载时会重复上一段（不推进读指针）或补零，同样产生破音。
 * 这里把收包与输出解耦：收包线程只把解码 PCM 推入用户态环形队列；灌音线程用 QPC
 * 绝对时钟匀速产出，预置驱动环安全水位，WriteFile 返回多少字节就只消费多少字节，
 * 未写完的余量留在 pend 下一拍继续写，绝不半帧丢弃。时钟差由用户态队列上的
 * 分数游标线性插值微重采样（±0.1% 以内）吸收，不丢整块。 */

#define FEED_Q_BITS 17
#define FEED_Q_CAP  (1u << FEED_Q_BITS)   /* 131072 样本 ≈ 2.73 s（纯 BSS，不占 exe 体积） */
#define FEED_Q_MASK (FEED_Q_CAP - 1u)

static int16_t       g_feed_q[FEED_Q_CAP];
static unsigned int  g_fq_head, g_fq_tail;    /* 单调计数，差值即未读样本数 */
static CRITICAL_SECTION g_feed_cs;
static int           g_feed_cs_inited;
static HANDLE        g_feed_wake, g_feed_thread;
static volatile LONG g_feed_run;

void eng_feed_pacer_config(int buffer_ms, EngFeedProfile *out)
{
    if (!out) return;
    /* 档位预置/块长参数经无声白噪声本地驱动回环逐档实测：18s 真实突发与
     * 200/400ms 大突发下 lag 恒定、0 短写。用户态队列另存 200ms 预缓冲。 */
    out->target_q_ms = 180;
    if (buffer_ms <= 26) {
        /* 26 低延迟档：驱动原生 0x0A00(26.7ms) 环容不下 RingRead 单批拉取随定时器抖动
         * 到 16ms+ 的余量（真机与多轮白噪声均实测会欠载重复），改用 4096B（约 42.7ms）
         * 最小安全容量 + 20ms 预置；端到端延迟主要由用户态抖动队列决定，差异仅数毫秒。 */
        out->cap_bytes = 0x1000;
        out->ring_prime_ms = 20;
        out->max_chunk_ms = 6;
    } else if (buffer_ms <= 60) {
        out->cap_bytes = DEV_CAP_60MS;
        out->ring_prime_ms = 25;
        out->max_chunk_ms = 3;
    } else {
        out->cap_bytes = DEV_CAP_120MS;
        out->ring_prime_ms = 50;
        out->max_chunk_ms = 5;
    }
    /* 预置驱动环的 ring_prime_ms 来自用户态预缓冲：预缓冲 = 目标净储备 + 驱动预置量，
     * 预置结束后用户态队列正好落在目标水位上（净储备 180ms > 实测最坏间隔 141ms）。 */
    out->user_prebuffer_ms = out->target_q_ms + out->ring_prime_ms;
}

int eng_feed_pacer_plan(int primed, int64_t target_bytes, int64_t fed_bytes,
                        int max_chunk_bytes, int pending_bytes, int *out_pull_samples)
{
    int64_t want, pull;
    if (out_pull_samples) *out_pull_samples = 0;
    if (!primed || max_chunk_bytes <= 0) return 0;
    if (max_chunk_bytes > 960) max_chunk_bytes = 960;   /* 单次最多写 10ms，预置分批进环 */
    want = target_bytes - fed_bytes;
    if (want <= 0) return 0;
    if (want > (int64_t)max_chunk_bytes) want = max_chunk_bytes;
    want = (want / 96) * 96;                            /* 目标写量按 1ms 对齐 */
    if (want < 2) return 0;
    if (pending_bytes < 0) pending_bytes = 0;
    pull = want - (int64_t)(pending_bytes & ~1);        /* pending 按整样本（2 B）计 */
    if (pull < 0) pull = 0;
    pull = (pull / 2) * 2;                              /* 拉取只需整样本对齐，不卡零头 */
    if (out_pull_samples) *out_pull_samples = (int)(pull / 2);
    return (int)want;
}

double eng_feed_resample_step(int used_samples, int target_samples)
{
    double err_ms, adj;
    if (target_samples <= 0) return 1.0;
    err_ms = (double)(used_samples - target_samples) / 48.0;
    /* 目标附近 ±15ms 死区严格按 1:1 原速读取：稳态零音高偏移、样本级精确连续 */
    if (err_ms > -15.0 && err_ms < 15.0) return 1.0;
    adj = (err_ms > 0 ? (err_ms - 15.0) : (err_ms + 15.0)) / 50.0 * 0.001;
    if (adj > 0.0015) adj = 0.0015;
    if (adj < -0.0015) adj = -0.0015;   /* 最大 ±0.15%（约 0.026 半音）不可闻，替代硬丢块 */
    return 1.0 + adj;
}

static void ensure_feed_sync(void)
{
    if (!g_feed_cs_inited) {
        InitializeCriticalSection(&g_feed_cs);
        g_feed_cs_inited = 1;
    }
    if (!g_feed_wake)
        g_feed_wake = CreateEventW(NULL, FALSE, FALSE, NULL);
}

static void feed_enqueue(const int16_t *pcm, int n)
{
    unsigned int tail, used;
    int i;
    if (!pcm || n <= 0 || !g_feed_cs_inited) return;
    EnterCriticalSection(&g_feed_cs);
    tail = g_fq_tail;
    used = tail - g_fq_head;
    /* 队列容量 2.73s，仅在极端病态长积压下才丢最旧样本腾位（正常路径到不了这里） */
    if (used + (unsigned int)n > FEED_Q_CAP)
        g_fq_head += (used + (unsigned int)n - FEED_Q_CAP);
    for (i = 0; i < n; i++)
        g_feed_q[(tail + (unsigned int)i) & FEED_Q_MASK] = pcm[i];
    g_fq_tail = tail + (unsigned int)n;
    LeaveCriticalSection(&g_feed_cs);
    if (g_feed_wake) SetEvent(g_feed_wake);
}

static unsigned __stdcall feed_worker(void *arg)
{
    EngFeedProfile prof;
    LARGE_INTEGER freq, t_prime;
    int64_t fed_bytes = 0;
    double rd_frac = 0.0;
    int primed = 0, need_reprime = 0, fade_in_pos = 0, write_err_streak = 0, broken = 0;
    static int16_t pend[16384];
    int pend_off = 0, pend_len = 0;
    int16_t chunk[512];
    float last_out = 0.0f;
    (void)arg;

    eng_feed_pacer_config(g_launch.buffer_ms, &prof);
    QueryPerformanceFrequency(&freq);
    timeBeginPeriod(1);

    while (InterlockedCompareExchange(&g_feed_run, 0, 0) != 0) {
        LARGE_INTEGER now;
        unsigned int q_used;
        int pull_samples = 0, want = 0, req_bytes, w, i;
        QueryPerformanceCounter(&now);
        EnterCriticalSection(&g_feed_cs);
        q_used = g_fq_tail - g_fq_head;
        LeaveCriticalSection(&g_feed_cs);

        if (!primed) {
            if (q_used >= (unsigned int)(prof.user_prebuffer_ms * 48)) {
                primed = 1;
                need_reprime = 0;
                t_prime = now;
                fed_bytes = 0;
                rd_frac = 0.0;
                fade_in_pos = 0;
                pend_off = pend_len = 0;
            }
        }

        if (primed) {
            int64_t target_bytes = (int64_t)(prof.ring_prime_ms * 96) +
                (int64_t)((double)(now.QuadPart - t_prime.QuadPart) * 96000.0 /
                          (double)freq.QuadPart);
            want = eng_feed_pacer_plan(1, target_bytes, fed_bytes,
                                       prof.max_chunk_ms * 96, pend_len * 2,
                                       &pull_samples);
            if (need_reprime) pull_samples = 0;
        }

        if (pull_samples > 0) {
            int got_n = 0, j, use_pull;
            double step = eng_feed_resample_step((int)q_used, prof.target_q_ms * 48);
            int gain_now = (int)g_gain_db10;
            int mute_now = g_mute ? 1 : 0;
            if (pull_samples > (int)(sizeof(chunk) / sizeof(chunk[0])))
                pull_samples = (int)(sizeof(chunk) / sizeof(chunk[0]));
            if (pend_off > 0) {
                memmove(pend, pend + pend_off, (size_t)pend_len * sizeof(int16_t));
                pend_off = 0;
            }
            EnterCriticalSection(&g_feed_cs);
            while (got_n < pull_samples) {
                unsigned int avail = g_fq_tail - g_fq_head;
                int16_t s0, s1, v;
                int adv;
                if (avail < 2) break;
                s0 = g_feed_q[g_fq_head & FEED_Q_MASK];
                s1 = g_feed_q[(g_fq_head + 1u) & FEED_Q_MASK];
                v = (int16_t)((float)s0 + ((float)s1 - (float)s0) * (float)rd_frac);
                chunk[got_n++] = v;
                rd_frac += step;
                adv = (int)rd_frac;         /* rd_frac ∈ [0,1)，adv 只会是 0/1/2 */
                rd_frac -= (double)adv;
                g_fq_head += (unsigned int)adv;
            }
            LeaveCriticalSection(&g_feed_cs);

            if (got_n < pull_samples) {
                /* 真实断流超过用户态缓冲：5ms 淡出到静音并稍后重新预缓冲，
                 * 不把相位突变或驱动“重复上一段”暴露给听众。 */
                for (j = got_n; j < pull_samples; j++) {
                    float t = (float)(j - got_n + 1) / 240.0f;
                    if (t > 1.0f) t = 1.0f;
                    chunk[j] = (int16_t)(last_out * (1.0f - t));
                }
                need_reprime = 1;
            }
            use_pull = pull_samples;
            eng_frame_process(chunk, use_pull, 5, gain_now, mute_now, NULL);
            if (fade_in_pos < 960) {
                for (i = 0; i < use_pull && fade_in_pos < 960; i++, fade_in_pos++) {
                    float fg = (float)fade_in_pos / 960.0f;
                    chunk[i] = (int16_t)((float)chunk[i] * fg);
                }
            }
            last_out = chunk[use_pull - 1];
            if (pend_len + use_pull <= (int)(sizeof(pend) / sizeof(pend[0]))) {
                memcpy(pend + pend_len, chunk, (size_t)use_pull * sizeof(int16_t));
                pend_len += use_pull;
            }
        }

        req_bytes = want;
        if (req_bytes > pend_len * 2) req_bytes = pend_len * 2;
        req_bytes = req_bytes & ~1;   /* 整样本对齐即可，绝不能把不足 1ms 的尾部余量取整成 0 */
        if (req_bytes > 0) {
            int write_ok_path = devio_is_open() && !broken;
            w = write_ok_path ? devio_write(pend + pend_off, req_bytes) : req_bytes;
            if (w > 0) {
                int w_samp = w / 2;
                write_err_streak = 0;
                if (w_samp > pend_len) w_samp = pend_len;
                pend_off += w_samp;
                pend_len -= w_samp;
                fed_bytes += (int64_t)w_samp * 2;
                if (write_ok_path && w_samp > 0) {
                    EnterCriticalSection(&g_cs);
                    g_st.injected += (uint64_t)w_samp * 2;
                    g_st.last_inject_ms = GetTickCount64();
                    LeaveCriticalSection(&g_cs);
                }
            } else if (w < 0) {
                /* WriteFile 真失败（不是背压 got=0）：未写数据保留重试；连续硬失败
                 * 约 1s 后降级为只喂监听，避免对失效设备死循环发 IRP。 */
                write_err_streak++;
                if (write_err_streak == 1 || write_err_streak == 500) {
                    elog_warn("虚拟麦克风写入异常：%s（未写数据保留重试）", devio_last_error());
                }
                if (write_err_streak >= 500) broken = 1;
            }
        }
        if (need_reprime && pend_len == 0) {
            primed = 0;
            need_reprime = 0;
        }
        if (g_feed_wake) WaitForSingleObject(g_feed_wake, 2);
        else Sleep(2);
    }
    timeEndPeriod(1);
    return 0;
}

static int feed_start(int buffer_ms)
{
    (void)buffer_ms;
    ensure_feed_sync();
    EnterCriticalSection(&g_feed_cs);
    g_fq_head = g_fq_tail = 0;
    LeaveCriticalSection(&g_feed_cs);
    InterlockedExchange(&g_feed_run, 1);
    g_feed_thread = (HANDLE)_beginthreadex(NULL, 0, feed_worker, NULL, 0, NULL);
    if (!g_feed_thread) InterlockedExchange(&g_feed_run, 0);
    return g_feed_thread != NULL;
}

static void feed_stop_join(void)
{
    if (!g_feed_thread) return;
    InterlockedExchange(&g_feed_run, 0);
    if (g_feed_wake) SetEvent(g_feed_wake);
    WaitForSingleObject(g_feed_thread, 3000);
    CloseHandle(g_feed_thread);
    g_feed_thread = NULL;
}

/* vol 的档位说明（给事件日志用的可读文案） */
static const char *vol_desc(int vol)
{
    static const char *d[10] = {
        "静音", "−24 dB", "−18 dB", "−12 dB", "−6 dB",
        "原样 0 dB", "+6 dB", "+12 dB", "+18 dB", "+24 dB"
    };
    return (vol >= 0 && vol <= 9) ? d[vol] : "越界";
}

/* ------------------------------------------------------- TCP 小工具 */
static int tcp_send_all(const unsigned char *b, int n)
{
    int off = 0;
    while (off < n) {
        int r = send(g_tcp, (const char *)b + off, n - off, 0);
        if (r <= 0) return 0;
        off += r;
    }
    return 1;
}

/* 发一帧：[type][len BE u32][payload] */
static int msg_send(unsigned char type, const unsigned char *pl, uint32_t len)
{
    unsigned char head[5 + 64];
    head[0] = type;
    head[1] = (unsigned char)(len >> 24);
    head[2] = (unsigned char)(len >> 16);
    head[3] = (unsigned char)(len >> 8);
    head[4] = (unsigned char)(len);
    if (len) memcpy(head + 5, pl, len);          /* 头 5B + 负载，一次 send 降低小包开销 */
    return tcp_send_all(head, 5 + (int)len);
}

/* 收满 n 字节（带超时） */
static char g_receive_detail[128];
static int recv_exact(unsigned char *b, int n, int timeout_ms)
{
    int got = 0;
    DWORD t0 = GetTickCount();
    while (got < n) {
        fd_set rf;
        struct timeval tv;
        int remain = timeout_ms - (int)(GetTickCount() - t0), slice, ready, r;
        /* Windows 的 shutdown() 不会唤醒正在 select() 的线程。切小 select 的
         * 等待片，定期看会话是否已被 eng_stop 取消；否则停止会一直等到握手超时。 */
        if (!g_run) {
            snprintf(g_receive_detail, sizeof(g_receive_detail), "会话已停止");
            return 0;
        }
        if (remain <= 0) {
            snprintf(g_receive_detail, sizeof(g_receive_detail), "接收超时（%d/%d B）", got, n);
            return 0;
        }
        slice = remain > 100 ? 100 : remain;
        FD_ZERO(&rf); FD_SET(g_tcp, &rf);
        tv.tv_sec = slice / 1000; tv.tv_usec = (slice % 1000) * 1000;
        ready = select(0, &rf, NULL, NULL, &tv);
        if (ready < 0) {
            snprintf(g_receive_detail, sizeof(g_receive_detail), "等待接收失败 WSA=%d", WSAGetLastError());
            return 0;
        }
        if (!ready) continue;
        r = recv(g_tcp, (char *)b + got, n - got, 0);
        if (r <= 0) {
            if (!r) snprintf(g_receive_detail, sizeof(g_receive_detail), "对端已关闭连接（%d/%d B）", got, n);
            else snprintf(g_receive_detail, sizeof(g_receive_detail), "接收失败 WSA=%d（%d/%d B）", WSAGetLastError(), got, n);
            return 0;
        }
        got += r;
    }
    return 1;
}

/* 读一帧：type + len + payload。返回 0 表示超时/断链。 */
static int msg_recv(unsigned char *type, unsigned char *pl, int cap, int *len, int timeout_ms)
{
    unsigned char h[5];
    DWORD started = GetTickCount();
    if (!recv_exact(h, 5, timeout_ms)) return 0;
    *type = h[0];
    uint32_t l = ((uint32_t)h[1] << 24) | ((uint32_t)h[2] << 16) |
                 ((uint32_t)h[3] << 8) | h[4];
    if (l > (uint32_t)cap) { snprintf(g_receive_detail, sizeof(g_receive_detail), "应答长度异常：%u B", (unsigned)l); return 0; }
    *len = (int)l;
    if (l) {
        int remaining = timeout_ms - (int)(GetTickCount() - started);
        if (remaining <= 0) { snprintf(g_receive_detail, sizeof(g_receive_detail), "应答帧接收超时"); return 0; }
        if (!recv_exact(pl, (int)l, remaining)) return 0;
    }
    return 1;
}

/* ------------------------------------------------------------ 握手
 * 顺序很关键：UDP 必须先 bind，102 才能上报真实媒体端口。
 * 否则手机端会把音频发到端口 0，表现为"握手全成功但永远收不到包"。
 */
/* 把会话能力里的可选本地绑定地址填进 sockaddr。空串 = 所有本地地址；
 * 指定了地址却解析失败必须明确报错，绝不静默退回所有地址。 */
static int fill_bind_addr(const char *text, SOCKADDR_IN *addr, char *error, int cap,
                          const char *what)
{
    memset(addr, 0, sizeof(*addr));
    addr->sin_family = AF_INET;
    if (!text || !text[0]) {
        addr->sin_addr.s_addr = htonl(INADDR_ANY);
        return 1;
    }
    if (InetPtonA(AF_INET, text, &addr->sin_addr) != 1) {
        if (error && cap > 0)
            snprintf(error, cap, "%s本地绑定地址非法：%s（须为 IPv4 字面量；留空表示所有地址）",
                     what, text);
        return 0;
    }
    return 1;
}

static int do_handshake(int rate_idx, const TransportCapabilities *caps)
{
    unsigned char pl[64], type, rsp[256];
    int len, mport;
    SOCKADDR_IN ua;
    int ual = sizeof(ua);

    if (getsockname(g_udp, (SOCKADDR *)&ua, &ual) != 0) {
        strcpy(g_st.last_error, "读取本地媒体端口失败");
        return 0;
    }
    mport = ntohs(ua.sin_port);

    EnterCriticalSection(&g_cs);
    g_st.media_port = mport;
    g_st.media_fixed = (g_launch.media_port != 0);
    LeaveCriticalSection(&g_cs);

    /* 101：payload[0]=4 表示 UDP 头格式 C；其余 5 字节原样复刻官方 6.3 */
    unsigned char hello[6] = { 0x04, 0x06, 0x03, 0x00, 0x00, 0x00 };
    if (caps->stream_extension) hello[5] = 0x53;
    if (!msg_send(101, hello, 6)) { strcpy(g_st.last_error, "101 发送失败"); return 0; }
    if (!msg_recv(&type, rsp, sizeof(rsp), &len, 6000)) { snprintf(g_st.last_error, sizeof(g_st.last_error), "101 握手失败：%s", g_receive_detail); return 0; }
    if (type != 101 || len < 2) { sprintf(g_st.last_error, "101 应答异常 type=%u len=%d", type, len); return 0; }
    if (rsp[0] != 0) { sprintf(g_st.last_error, "对端拒绝 hello，status=%u", rsp[0]); return 0; }
    /* R-38w：bit0 现在兼作"支持回执"标志（官方端恒为 0，不影响兼容）。
     * 头格式本体仍然必须是 4，只是允许最低位带上能力位。 */
    if ((rsp[1] & (unsigned char)~1u) != 4) {
        sprintf(g_st.last_error, "对端头格式=%u（预期 4）", rsp[1]);
        return 0;
    }
    if (caps->stream_extension && (len < 3 || !(rsp[2] & 2))) {
        strcpy(g_st.last_error, "手机端不支持流式音频，请更新 Android 应用"); return 0;
    }
    if (len >= 2 && (rsp[1] & 1)) elog("对端支持回执（cap=1），旁路对账通道可用");
    elog("101 hello 成功：头格式 C（variant=4）");

    /* 102：codec=2(Opus) / rateIdx / 媒体端口（大端） */
    pl[0] = 2;
    pl[1] = (unsigned char)rate_idx;
    pl[2] = (unsigned char)(mport >> 24);
    pl[3] = (unsigned char)(mport >> 16);
    pl[4] = (unsigned char)(mport >> 8);
    pl[5] = (unsigned char)(mport);
    if (!msg_send(102, pl, 6)) { strcpy(g_st.last_error, "102 发送失败"); return 0; }
    if (!msg_recv(&type, rsp, sizeof(rsp), &len, 6000)) { strcpy(g_st.last_error, "102 无应答"); return 0; }
    if (type != 102 || len < 1) { strcpy(g_st.last_error, "102 应答异常"); return 0; }
    if (rsp[0] != 0) { sprintf(g_st.last_error, "音频参数被拒 status=%u（12=codec 非法 13=采样率非法）", rsp[0]); return 0; }
    elog("102 参数接受：Opus / %d Hz / 媒体端口 %d",
         rate_idx == 0 ? 8000 : rate_idx == 1 ? 16000 : 48000, mport);

    /* 103：开始推流 */
    if (!msg_send(103, NULL, 0)) { strcpy(g_st.last_error, "103 发送失败"); return 0; }
    if (!msg_recv(&type, rsp, sizeof(rsp), &len, 6000)) { strcpy(g_st.last_error, "103 无应答"); return 0; }
    if (len < 1 || rsp[0] != 0) { strcpy(g_st.last_error, "103 被拒"); return 0; }
    elog("103 推流已启动，等待 UDP 音频…");
    return 1;
}

/* Monitoring owns its output and DSP on a separate worker (monitor.cpp). */
/* ------------------------------------------------ UDP 帧解析（格式 C） */
static void on_udp_frame(const unsigned char *buf, int n)
{
    float rms, db;
    int samples = 0, factor;

    if (n < 11 || buf[0] != 0x04 || buf[1] != 0x00) return;
    int plen = (buf[2] << 8) | buf[3];
    uint16_t seq = (uint16_t)((buf[4] << 8) | buf[5]);
    const unsigned char *payload = buf + 11;
    int paylen = plen - 7;                 /* 去掉 seq2 + ts4 + vol1 */
    if (paylen <= 0 || 11 + paylen > n) return;

    /* vol：格式 C 头部第 10 字节（payload 前一字节）。老代码只是把它从 paylen
     * 里减掉，从未使用 —— 手机上调音量 PC 端毫无变化就是这么来的。 */
    int vol = buf[10];
    if (vol > 9) {
        if (!g_vol_warn) {
            g_vol_warn = 1;
            elog("协议音量字节异常 vol=%d（合法 0..9），本会话按 9 处理", vol);
        }
        vol = 9;
    }
    if (!g_vol_seen || vol != g_vol) {
        elog("手机端音量 vol=%d（%s）", vol, vol_desc(vol));
        g_vol = vol;
        g_vol_seen = 1;
    }

    /* R-01：第一个媒体包到了。若防火墙提示已显示，补一条收尾，把状态清干净 */
    if (!g_got_media) {
        g_got_media = 1;
        if (g_fw_hint_shown) elog("已开始接收音频");
    }

    EnterCriticalSection(&g_cs);
    /* 丢包 = seq 跳号数 / 期望总数。seq 是 16 位循环计数，只统计「向前跳号」：
     * 重复包与乱序包不记丢失 —— 否则 seq 回退（手机端重启推流、网络乱序）会
     * 让 (seq - last - 1) 下溢成 65535，丢包率一夜之间变成天文数字。 */
    if (g_seq_valid) {
        uint16_t ahead = (uint16_t)(seq - g_next_seq);
        if (ahead && ahead < 0x8000) {
            g_st.lost += ahead;           /* 跳过的号 = 丢包 */
            g_st.expected += ahead;
        }
    } else {
        g_seq_valid = 1;
    }
    g_next_seq = (uint16_t)(seq + 1);
    g_st.last_seq = seq;
    g_st.frames++;
    g_st.last_frame_ms = GetTickCount64();
    g_st.expected++;
    g_st.bytes += (uint64_t)n;
    g_st.vol = vol;
    LeaveCriticalSection(&g_cs);

    /* 抖动 = 帧间隔 EMA（α=0.1）。间隔 >1s 视为进程刚被唤醒/卡顿，不采样，
     * 避免一次调度抖动把读数拉到几百 ms。 */
    {
        DWORD now = GetTickCount();
        if (g_last_frame_at) {
            int d = (int)(now - g_last_frame_at);
            if (d > 0 && d < 1000) {
                double ema = g_lat_ema ? g_lat_ema : (double)d;
                ema = ema * 0.9 + (double)d * 0.1;
                g_lat_ema = ema;
                EnterCriticalSection(&g_cs);
                g_st.jitter_ms = (int)(ema + 0.5);
                LeaveCriticalSection(&g_cs);
            }
        }
        g_last_frame_at = now;
    }

    if (!opusdec_ready()) {
        /* 无解码器：用包大小作为活动度代理，界面仍有反馈 */
        float act = paylen / 400.0f; if (act > 1) act = 1;
        EnterCriticalSection(&g_cs);
        g_st.level += (act - g_st.level) * 0.2f;
        g_st.level_phone += (act - g_st.level_phone) * 0.2f;
        if (act > g_st.peak) g_st.peak = act;
        g_st.db = (act > 1e-6f) ? 20.0f * (float)log10((double)act) : -96.0f;
        g_st.db_phone = g_st.db;
        if (act < 0.01f) g_st.silent_frames++; else g_st.silent_frames = 0;
        LeaveCriticalSection(&g_cs);
        return;
    }

    samples = opusdec_decode(payload, paylen, g_decbuf, DEV_SAMPLES_20MS, 0);
    if (samples <= 0) return;
    if (samples > DEV_SAMPLES_20MS) samples = DEV_SAMPLES_20MS;

    /* 解码出来的采样率 = 协商速率；驱动只认 48k，这里做整数倍上采样 */
    factor = DEV_RATE / (g_st.rate ? g_st.rate : DEV_RATE);
    if (factor < 1) factor = 1;
    upsample_int(g_decbuf, samples, g_feedbuf, factor);
    samples *= factor;                       /* 正好 960（20 ms @48k） */
    /* 后处理与计量走同一个纯函数接缝（eng_frame_process）：
     *   来自手机 = 协议推流音量之后、本地增益之前；
     *   信号电平 = 本地增益之后、本地静音之前；
     *   本地静音只清零送往驱动/监听的输出样本，两个读数照常更新。 */
    {
        EngFrameMeter meter;
        int gain_now = (int)g_gain_db10;
        int mute_now = g_mute ? 1 : 0;
        /* 电平表口径保持原样（协议 vol + 当前本地增益、本地静音前测 signal_rms）；
         * 队列里只放协议 vol 之后的 PCM，本地增益与静音在灌音出队时施加，
         * 这样点“静音”不用等整个网络缓冲队列播完才生效，监听与虚拟麦仍同源。 */
        memcpy(g_meterbuf, g_feedbuf, (size_t)samples * sizeof(int16_t));
        eng_frame_process(g_meterbuf, samples, vol, gain_now, mute_now, &meter);
        apply_vol(g_feedbuf, samples, vol);
        rms = meter.signal_rms;
        db = (rms > 1e-6f) ? 20.0f * (float)log10((double)rms) : -96.0f;

        EnterCriticalSection(&g_cs);
        g_st.level_phone += (meter.phone_rms - g_st.level_phone) * 0.35f;
        g_st.db_phone = (meter.phone_rms > 1e-6f)
                        ? 20.0f * (float)log10((double)meter.phone_rms) : -96.0f;
        g_st.level += (rms - g_st.level) * 0.35f;     /* attack 快 */
        if (rms > g_st.peak) g_st.peak = rms;
        g_st.db = db;
        /* 「无信号」按来自手机判定：本地增益再低也不能把手机有声说成没声。 */
        if (meter.phone_rms < 0.004f) g_st.silent_frames++; else g_st.silent_frames = 0;
        LeaveCriticalSection(&g_cs);
    }

    /* 虚拟麦驱动灌音由 feed_worker 经用户态抖动队列匀速背压写入，不在收包线程直接写驱动。
     * 监听走独立支路（monitor.cpp 自带无锁平滑队列与微变速）：g_meterbuf 已是协议 vol、
     * 本地 gain 与本地 mute 处理后的同口径 PCM，在此直接喂入。
     * 不能把 monitor_feed 放在 feed_worker 的 pull_samples>0 分支里：当没有软件读取虚拟麦、
     * 驱动环满返回 got=0 时，pend 余量攒够后 pull_samples 会恒为 0，导致监听永远拿不到新样本而静音。 */
    monitor_feed(g_meterbuf, samples);
    feed_enqueue(g_feedbuf, samples);
}

/* --------------------------------------------------------- 工作线程 */
static unsigned __stdcall worker(void *arg)
{
    WSADATA wsa;
    SOCKADDR_IN local;
    DWORD last_hb = 0, last_stat = 0;
    uint64_t prev_bytes = 0;
    unsigned char type, pl[MAX_PKT];
    int len;
    const char *host = g_launch.host;
    int port = g_launch.port;
    TransportCapabilities caps = g_launch.connection.caps;
    int failed = 0;
    int wsa_ready = 0;
    (void)arg;

    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        strcpy(g_st.last_error, "WSAStartup 失败");
        failed = 1;
        goto out;
    }
    wsa_ready = 1;

    /* 1) 先建 UDP 并 bind，拿到真实端口
     * media_port == 0 → 端口 0，由系统随机分配（默认行为，向后兼容）；
     * 否则绑到 --media-port 指定的固定端口（跨网络/过防火墙时必须固定）。 */
    g_udp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (g_udp == INVALID_SOCKET) { strcpy(g_st.last_error, "UDP socket 失败"); failed = 1; goto out; }
    if (!fill_bind_addr(caps.media_bind, &local, g_st.last_error,
                        sizeof(g_st.last_error), "媒体")) {
        failed = 1;
        goto out;
    }
    local.sin_port = htons((u_short)g_launch.media_port);
    /* Windows 对通配地址（0.0.0.0）的默认 bind 语义允许与已有“具体地址 +
     * 同端口”的 socket 共存，导致 --media-port 指定的端口被占用却悄悄绑定
     * 成功。显式独占地址使用让占用按既有约定明确失败（WSAEADDRINUSE=10048），
     * 不静默回退到随机端口。 */
    {
        BOOL exclusive = TRUE;
        setsockopt(g_udp, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
                   (char *)&exclusive, sizeof(exclusive));
    }
    if (bind(g_udp, (SOCKADDR *)&local, sizeof(local)) != 0) {
        int e = WSAGetLastError();
        if (caps.media_bind[0]) {
            snprintf(g_st.last_error, sizeof(g_st.last_error),
                     "UDP 无法绑定本地地址 %s（端口 %d），WSA=%d（不会回退到其他地址）",
                     caps.media_bind, g_launch.media_port, e);
        } else if (g_launch.media_port > 0) {
            /* 固定端口绑不上：绝大多数是端口被占用（WSAEADDRINUSE=10048）。
             * 明确带出端口与 WSA 错误码，且不静默回退到随机端口 —— 回退会让
             * "已放行防火墙"的假设悄悄失效，排查成本极高。 */
            sprintf(g_st.last_error,
                    "UDP 无法绑定固定媒体端口 %d，WSA=%d（10048=端口被占用，"
                    "10013=权限不足）；换一个 --media-port 或先释放该端口",
                    g_launch.media_port, e);
        } else {
            sprintf(g_st.last_error, "UDP bind 失败 WSA=%d", e);
        }
        failed = 1;
        goto out;
    }
    {
        SOCKADDR_IN ba;
        int bal = sizeof(ba);
        int bound = 0;
        if (getsockname(g_udp, (SOCKADDR *)&ba, &bal) == 0) bound = ntohs(ba.sin_port);
        g_st.media_port = bound;
        g_st.media_fixed = (g_launch.media_port > 0);
        if (caps.media_bind[0]) {
            elog("UDP 已绑定媒体地址 %s 端口 %d（%s）", caps.media_bind, bound,
                 g_launch.media_port > 0 ? "--media-port 指定" : "系统随机分配");
        } else {
            elog("UDP 已绑定媒体端口 %d（%s）", bound,
                 g_launch.media_port > 0 ? "--media-port 指定" : "系统随机分配");
        }
    }

    /* R-38w：旁路对账端口 = media_port+1。bind 失败只降级（不启用回执），
     * 绝不影响主链路 —— 这个通道纯属附加观测。正式无线直连加入显式绑定
     * P2P 地址时例外：回执 socket 绑定失败必须明确失败，不能静默降级或
     * 退回所有本地地址。 */
    g_echo_state = 0;
    g_echo_probes = 0;
    g_echo_warned = 0;
    if (caps.echo_bypass) {
        int require_bound = caps.echo_bind[0] != 0;
        if (g_st.media_port <= 0 || g_st.media_port >= 65535) {
            if (require_bound) {
                snprintf(g_st.last_error, sizeof(g_st.last_error),
                         "回执端口不可用（媒体端口 %d 超出范围；显式绑定 %s，不会回退到其他地址）",
                         g_st.media_port, caps.echo_bind);
                failed = 1;
                goto out;
            }
        } else {
            SOCKADDR_IN sa2;
            char bind_error[160] = {0};
            int bind_ok = 1;
            g_side = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
            if (g_side == INVALID_SOCKET) {
                snprintf(bind_error, sizeof(bind_error), "WSA=%d", WSAGetLastError());
                bind_ok = 0;
            } else {
                BOOL exclusive = TRUE;
                setsockopt(g_side, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
                           (char *)&exclusive, sizeof(exclusive));
                bind_ok = fill_bind_addr(caps.echo_bind, &sa2, bind_error,
                                         sizeof(bind_error), "回执");
                if (bind_ok) {
                    sa2.sin_port = htons((u_short)(g_st.media_port + 1));
                    if (bind(g_side, (SOCKADDR *)&sa2, sizeof(sa2)) != 0) {
                        snprintf(bind_error, sizeof(bind_error), "WSA=%d", WSAGetLastError());
                        bind_ok = 0;
                    }
                }
            }
            if (bind_ok) {
                elog("对账通道已就绪（UDP %d，仅回执不主动发包）", g_st.media_port + 1);
            } else {
                if (g_side != INVALID_SOCKET) {
                    closesocket(g_side);
                    g_side = INVALID_SOCKET;
                }
                if (require_bound) {
                    snprintf(g_st.last_error, sizeof(g_st.last_error),
                             "UDP 无法绑定回执本地地址 %s（端口 %d）：%s（不会回退到其他地址）",
                             caps.echo_bind, g_st.media_port + 1, bind_error);
                    failed = 1;
                    goto out;
                }
                elog_warn("对账通道不可用（UDP %d 绑定失败，%s）：不影响录音",
                          g_st.media_port + 1, bind_error);
            }
        }
    }

    /* 2) 再连 TCP（port 已在上面校验过 1..65535，这里的 u_short 转换是恒等映射，
     *    不再是截断兜底） */
    {
        TransportConnection connection;
        if (!transport_connect_choice(&g_launch.connection, host, port, &connection,
                                      g_st.last_error, sizeof(g_st.last_error))) {
            failed = 1;
            goto out;
        }
        g_tcp = connection.sock;
        /* 会话建立时连接层同时交回能力说明；后续协议行为只按它执行。 */
        caps = connection.caps;
        if (caps.link_label[0]) {
            if (caps.refresh_peer_from_socket) {
                SOCKADDR_IN peer; int length = sizeof(peer); char address[16];
                if (!getpeername(g_tcp, (SOCKADDR*)&peer, &length) &&
                    InetNtopA(AF_INET, &peer.sin_addr, address, sizeof(address))) {
                    EnterCriticalSection(&g_cs);
                    snprintf(g_st.peer, sizeof(g_st.peer), "%s:%d", address, port);
                    LeaveCriticalSection(&g_cs);
                    elog("%s 已连接 %s，开始 101 握手", caps.link_label, address);
                }
            } else {
                elog("%s 已连接，开始 101 握手", caps.link_label);
            }
        }
    }

    g_st.state = ST_HANDSHAKE;
    if (!do_handshake(g_launch.rate == 8000 ? 0 : g_launch.rate == 16000 ? 1 : 2, &caps)) {
        failed = 1;
        goto out;
    }

    g_st.state = ST_STREAMING;
    g_st.started_at = GetTickCount();
    g_start_at = g_st.started_at;        /* R-01：无音频 5 秒计时从此刻起 */
    elog("已连接，进入推流状态");

    while (g_run) {
        fd_set rf;
        struct timeval tv = { 0, 200 * 1000 };
        FD_ZERO(&rf);
        FD_SET(g_tcp, &rf);
        if (caps.media == TRANSPORT_MEDIA_UDP) FD_SET(g_udp, &rf);
        if (g_side != INVALID_SOCKET) FD_SET(g_side, &rf);
        int sel = select(0, &rf, NULL, NULL, &tv);
        if (sel > 0) {
            if (g_side != INVALID_SOCKET && FD_ISSET(g_side, &rf)) {
                /* 探针：magic4 "MLK1" + type1(=1) + seq4 + packets4 + last_seq2 + rsv1
                 * 回 report：同布局，type=2，packets/last_seq 填我们这边的真实计数。 */
                unsigned char pb[64], rb[16];
                SOCKADDR_IN from;
                int fl = sizeof(from);
                int rn = recvfrom(g_side, (char *)pb, sizeof(pb), 0,
                                  (SOCKADDR *)&from, &fl);
                if (rn >= 16 && memcmp(pb, "MLK1", 4) == 0 && pb[4] == 1) {
                    uint32_t seq = ((uint32_t)pb[5] << 24) | ((uint32_t)pb[6] << 16) |
                                   ((uint32_t)pb[7] << 8) | (uint32_t)pb[8];
                    uint16_t last;
                    EnterCriticalSection(&g_cs);
                    last = (uint16_t)g_st.last_seq;
                    LeaveCriticalSection(&g_cs);
                    memcpy(rb, "MLK1", 4);
                    rb[4] = 2;
                    rb[5]  = (unsigned char)(seq >> 24); rb[6] = (unsigned char)(seq >> 16);
                    rb[7]  = (unsigned char)(seq >> 8);  rb[8] = (unsigned char)seq;
                    EnterCriticalSection(&g_cs);
                    rb[9]  = (unsigned char)(g_st.frames >> 24);
                    rb[10] = (unsigned char)(g_st.frames >> 16);
                    rb[11] = (unsigned char)(g_st.frames >> 8);
                    rb[12] = (unsigned char)(g_st.frames);
                    LeaveCriticalSection(&g_cs);
                    rb[13] = (unsigned char)(last >> 8);
                    rb[14] = (unsigned char)(last & 0xFF);
                    rb[15] = 0;
                    sendto(g_side, (const char *)rb, 16, 0, (SOCKADDR *)&from, fl);
                    g_echo_probes++;
                    if (g_echo_state != 1) {
                        g_echo_state = 1;
                        elog("对账通道收到探针（第 %d 次），已回执：对端支持回执",
                             g_echo_probes);
                    }
                    EnterCriticalSection(&g_cs);
                    g_st.echo_state = 1;
                    g_st.echo_probes = g_echo_probes;
                    LeaveCriticalSection(&g_cs);
                }
            }
            if (caps.media == TRANSPORT_MEDIA_UDP && FD_ISSET(g_udp, &rf)) {
                unsigned char buf[MAX_PKT];
                int n = recv(g_udp, (char *)buf, sizeof(buf), 0);
                if (n > 0) on_udp_frame(buf, n);
            }
            if (FD_ISSET(g_tcp, &rf)) {
                if (!msg_recv(&type, pl, sizeof(pl), &len, 2000)) {
                    elog("控制连接已断开");
                    strcpy(g_st.last_error, "对端关闭控制连接");
                    failed = 1;
                    break;
                }
                if (type == 200 && caps.media == TRANSPORT_MEDIA_CONTROL_STREAM)
                    on_udp_frame(pl, len);
                if (type == 0 && len >= 5) {      /* 手机端错误串：00 len 01 ascii */
                    char err[128] = { 0 };
                    int cp = len - 5 < 127 ? len - 5 : 127;
                    memcpy(err, pl + 5, cp);
                    elog("对端错误：%s", err);
                }
            }
        }
        DWORD now = GetTickCount();
        /* R-01：START 后 5 秒零媒体包 → 防火墙引导（ERROR，一次性）。
         * 不做自动 netsh：改防火墙要管理员，弹 UAC 的体验比一句可复制的
         * 命令差得多。命令里带本 exe 完整路径，复制即可用。 */
        /* R-38w：旁路通道开着但对方从不发探针 → 一次 WARN（不刷屏）。
         * 官方客户端不会发探针，这是预期现象，只是让用户知道"回执没开"。 */
        if (g_side != INVALID_SOCKET && g_echo_state != 1 && !g_echo_warned &&
            (int)(now - g_start_at) > 10000) {
            g_echo_warned = 1;
            g_echo_state = 2;
            EnterCriticalSection(&g_cs);
            g_st.echo_state = 2;
            LeaveCriticalSection(&g_cs);
            elog_warn("对端未回执（可能是原厂客户端或防火墙拦截）；录音不受影响，"
                      "对账通道 UDP %d 已就绪", g_st.media_port + 1);
        }
        if (!g_got_media && !g_fw_hint_shown &&
            (int)(now - g_start_at) > 5000) {
            if (caps.media == TRANSPORT_MEDIA_CONTROL_STREAM) {
                g_fw_hint_shown = 1;
                elog_err("已连接但没有音频：检查手机采集权限、后台运行及USB/蓝牙链路");
            } else {
            wchar_t exe[MAX_PATH];
            char exeA[MAX_PATH * 3];
            g_fw_hint_shown = 1;
            GetModuleFileNameW(NULL, exe, MAX_PATH);
            exe[MAX_PATH - 1] = 0;
            WideCharToMultiByte(CP_UTF8, 0, exe, -1, exeA, sizeof(exeA), NULL, NULL);
            elog_err("已连接但未收到音频数据。最常见原因：当前网络被 Windows 识别为"
                     "“公用网络”，系统会自动阻止本程序的 UDP 入站（此时单纯加 Allow "
                     "规则无效，因为自动 Block 规则优先）。");
            elog_err("请在“设置→网络和 Internet→当前网络”把该网络改为“专用网络”；"
                     "或以管理员执行下方命令（PowerShell）后重连：");
            elog("Get-NetConnectionProfile | Where-Object InterfaceAlias -eq "
                 "\"<连接网卡名>\" | Set-NetConnectionProfile -NetworkCategory Private");
            elog("（可选）netsh advfirewall firewall add rule name=\"MicLink\" dir=in "
                 "action=allow program=\"%s\" enable=yes", exeA);
            }
        }
        if (now - last_hb >= 1000) {              /* 105 心跳 1s/次；对端无应答 */
            msg_send(105, NULL, 0);
            last_hb = now;
        }
        if (now - last_stat >= 1000) {
            uint64_t b;
            EnterCriticalSection(&g_cs);
            b = g_st.bytes;
            g_st.kbps = (int)((b - prev_bytes) * 8 / 1000);
            g_st.peak *= 0.72f;                   /* release 慢 */
            if (g_st.peak < 0.002f) g_st.peak = 0;
            LeaveCriticalSection(&g_cs);
            prev_bytes = b;
            last_stat = now;
        }
    }

out:
    feed_stop_join();
    monitor_flush();
    if (g_tcp != INVALID_SOCKET) {
        msg_send(104, NULL, 0);                   /* 主动停止推流 */
        closesocket(g_tcp); g_tcp = INVALID_SOCKET;
    }
    transport_cleanup();
    if (g_udp != INVALID_SOCKET) { closesocket(g_udp); g_udp = INVALID_SOCKET; }
    if (g_side != INVALID_SOCKET) { closesocket(g_side); g_side = INVALID_SOCKET; }
    if (wsa_ready) WSACleanup();
    devio_stop();
    opusdec_close();
    /* 终态与运行标志在同一临界区里收尾：窗口程序看到 ST_ERROR/ST_IDLE 时，
     * 资源和线程句柄都已由引擎回收完毕，下一次 eng_start 可直接开始。 */
    EnterCriticalSection(&g_cs);
    g_st.state = failed ? ST_ERROR : ST_IDLE;
    if (g_done) SetEvent(g_done);
    InterlockedExchange(&g_run, 0);
    LeaveCriticalSection(&g_cs);
    return 0;
}

/* 本地增益：0..200（%），运行中可随时改（滑杆拖动即时生效）。
 * 旧实现只在 eng_start() 里赋一次值，滑杆要等下次连接才起作用。 */
int eng_set_gain_db(int db10)
{
    int hi = g_gain_ext ? GAIN_DB10_MAX_EXT : GAIN_DB10_MAX;
    int g = (db10 < -600) ? -600 : (db10 > hi) ? hi : db10;
    InterlockedExchange(&g_gain_db10, g);
    return g;
}

/* R-47 扩展增益范围：1 = 上限抬到 +14.0 dB（501%，过载/炸麦档）；
 * 0 = 回到 +6.0 dB（200%）。
 *
 * 缩回时会把当前增益**钳到新上限**（否则"关掉开关却仍在 500%"是隐性不一致，
 * 而滑杆位置又是从 dB 反算的，UI 与引擎会各说一套）。
 * 上限常量与 UI 共用 ui_draw.h 的 GAIN_DB10_MAX*，不在 engine 里另留一份。 */
int eng_set_gain_ext(int on)
{
    g_gain_ext = on ? 1 : 0;
    return eng_set_gain_db(g_gain_db10);   /* 顺手按新上限钳一次，返回实际值 */
}

int eng_gain_ext(void) { return g_gain_ext; }

/* --------------------------------------------------------- 对外 API */
void eng_set_logger(LogFn fn) { g_log = fn; transport_set_logger(fn); }

/* 不再独立 CreateFile：门控是驱动全局的，任何新句柄都会把它清零。
 * “设备可用”只看本进程持有的那个长句柄。 */
int eng_device_available(void) { return devio_is_open() && devio_handshake_ok(); }

static int cap_from_ms(int ms)
{
    EngFeedProfile p;
    eng_feed_pacer_config(ms, &p);
    return p.cap_bytes;
}

static int launch_error(char *error, int cap, const char *fmt, ...)
{
    va_list ap;
    if (error && cap > 0) {
        va_start(ap, fmt);
        _vsnprintf(error, (size_t)cap - 1, fmt, ap);
        va_end(ap);
        error[cap - 1] = 0;
    }
    return 0;
}

static int fill_launch_sheet(EngLaunch *out, const TransportChoice *choice, const char *host,
                             int port, int media_port, int rate, int buffer_ms,
                             int gain_db10, DevFeedMode feed, char *error, int cap)
{
    out->connection = *choice;
    if (host) {
        if (strlen(host) >= sizeof(out->host))
            return launch_error(error, cap, "主机地址过长（最多 %u 字节）",
                                (unsigned)(sizeof(out->host) - 1));
        memcpy(out->host, host, strlen(host) + 1);
    }
    out->port = port;
    out->media_port = media_port;
    out->rate = rate;
    out->buffer_ms = buffer_ms;
    out->gain_db10 = gain_db10;
    out->feed = feed;
    return 1;
}

int eng_launch_init(EngLaunch *out, int transport_mode, const char *host,
                    int port, int media_port, int rate, int buffer_ms,
                    int gain_db10, DevFeedMode feed, char *error, int cap)
{
    TransportChoice choice;
    if (error && cap > 0) error[0] = 0;
    if (!out) return launch_error(error, cap, "启动单为空");
    memset(out, 0, sizeof(*out));
    if (transport_mode == TRANSPORT_MODE_DIRECT_JOIN)
        return launch_error(error, cap,
                            "无线直连加入必须有本机 P2P 绑定地址，请使用 eng_launch_init_direct_join");
    if (!transport_select(transport_mode, &choice))
        return launch_error(error, cap, "未知连接方式 %d", transport_mode);
    return fill_launch_sheet(out, &choice, host, port, media_port, rate, buffer_ms,
                             gain_db10, feed, error, cap);
}

int eng_launch_init_direct_join(EngLaunch *out, const char *local_ipv4, const char *host,
                                int port, int media_port, int rate, int buffer_ms,
                                int gain_db10, DevFeedMode feed, char *error, int cap)
{
    TransportChoice choice;
    if (error && cap > 0) error[0] = 0;
    if (!out) return launch_error(error, cap, "启动单为空");
    memset(out, 0, sizeof(*out));
    if (!transport_select_direct_join(local_ipv4, &choice))
        return launch_error(error, cap,
                            "无线直连加入需要有效的本机 P2P IPv4 地址（不会回退到所有本地地址）");
    return fill_launch_sheet(out, &choice, host, port, media_port, rate, buffer_ms,
                             gain_db10, feed, error, cap);
}

int eng_launch_check(const EngLaunch *launch, char *error, int cap)
{
    TransportChoice expected;
    if (error && cap > 0) error[0] = 0;
    if (!launch) return launch_error(error, cap, "启动单为空");
    if (launch->connection.mode == TRANSPORT_MODE_DIRECT_JOIN) {
        if (!transport_select_direct_join(launch->connection.caps.media_bind, &expected))
            return launch_error(error, cap,
                                "无线直连加入缺少有效的本机 P2P 绑定地址（不会回退到所有本地地址）");
    } else if (!transport_select(launch->connection.mode, &expected)) {
        return launch_error(error, cap, "未知连接方式 %d", launch->connection.mode);
    }
    if (memcmp(&expected.caps, &launch->connection.caps, sizeof(expected.caps)) != 0)
        return launch_error(error, cap, "启动单的会话能力与连接方式不匹配");
    if (!launch->host[0])
        return launch_error(error, cap, "主机地址为空");
    if (!memchr(launch->host, 0, sizeof(launch->host)))
        return launch_error(error, cap, "主机地址未终止");
    if (strchr(launch->host, ':'))
        return launch_error(error, cap, "主机地址不能包含端口（主机与端口需分开填写）");
    if (launch->port < 1 || launch->port > 65535)
        return launch_error(error, cap,
                            "控制端口 %d 非法：须为 1-65535 的整数（默认 8125）",
                            launch->port);
    if (launch->media_port < 0 || launch->media_port > 65535)
        return launch_error(error, cap,
                            "媒体端口 %d 非法：须为 0（随机）或 1-65535",
                            launch->media_port);
    if (launch->rate != 8000 && launch->rate != 16000 && launch->rate != 48000)
        return launch_error(error, cap,
                            "采样率 %d 非法：仅支持 8000/16000/48000", launch->rate);
    if (launch->buffer_ms != 26 && launch->buffer_ms != 60 && launch->buffer_ms != 120)
        return launch_error(error, cap,
                            "缓冲档位 %d 非法：仅支持 26/60/120", launch->buffer_ms);
    if (launch->gain_db10 < GAIN_DB10_MIN || launch->gain_db10 > GAIN_DB10_MAX_EXT)
        return launch_error(error, cap,
                            "增益 %d 非法：范围为 %d..%d（0.1 dB）",
                            launch->gain_db10, GAIN_DB10_MIN, GAIN_DB10_MAX_EXT);
    if (launch->feed != DEV_FEED_IOCTL && launch->feed != DEV_FEED_WRITE)
        return launch_error(error, cap,
                            "灌音方式 %d 非法：仅支持 ioctl(0) / write(1)",
                            (int)launch->feed);
    return 1;
}

int eng_start(const EngLaunch *launch, char *error, int cap)
{
    HANDLE thread;
    int applied_gain;
    if (error && cap > 0) error[0] = 0;
    if (!g_cs_inited) {
        InitializeCriticalSection(&g_cs);
        g_done = CreateEventW(NULL, TRUE, FALSE, NULL);
        g_done_inited = 1;
        g_cs_inited = 1;
    }
    if (g_run) return launch_error(error, cap, "会话正在运行");
    if (!eng_launch_check(launch, error, cap)) return 0;
    if (!g_done_inited || !g_done) {
        g_done = CreateEventW(NULL, TRUE, FALSE, NULL);
        if (!g_done) return launch_error(error, cap, "无法创建会话结束事件");
        g_done_inited = 1;
    }

    applied_gain = eng_set_gain_db(launch->gain_db10);
    g_last_frame_at = 0;                 /* 抖动 EMA 状态随会话复位 */
    g_lat_ema = 0.0;
    /* 丢包/vol/防火墙提示的会话内状态一并复位：不清的话重连后第一帧会被
     * 当成跳号、沿用上一次会话的 vol，或者因为残留标志而永远不再提示。 */
    g_seq_valid = 0;
    g_next_seq = 0;
    g_got_media = 0;
    g_fw_hint_shown = 0;
    g_vol = 5;
    g_vol_seen = 0;
    g_vol_warn = 0;
    ensure_feed_sync();

    EnterCriticalSection(&g_cs);
    ResetEvent(g_done);
    memset(&g_st, 0, sizeof(g_st));
    g_launch = *launch;                 /* 不可变启动单副本：worker 只读 */
    g_st.vol = -1;                       /* -1 = 还没收到包，UI 显示「—」 */
    g_st.db = -96.0f;
    g_st.db_phone = -96.0f;
    g_st.state = ST_CONNECTING;
    g_st.rate = launch->rate;
    g_st.rate_out = DEV_RATE;
    g_st.buffer_ms = launch->buffer_ms;
    g_st.gain_db10 = applied_gain;
    snprintf(g_st.peer, sizeof(g_st.peer), "%s:%d", launch->host, launch->port);
    snprintf(g_st.session, sizeof(g_st.session), "local-%08X", (unsigned)GetTickCount());
    strcpy(g_st.codec, "Opus");
    LeaveCriticalSection(&g_cs);

    if (!opusdec_open(launch->rate)) {
        elog("Opus 解码器不可用（%s）：仅统计与电平，不注入音频", opusdec_source());
    } else {
        elog("Opus 解码器已就绪（%s，%d Hz → 输出 48000 Hz）", opusdec_source(), launch->rate);
    }
    snprintf(g_st.opus_src, sizeof(g_st.opus_src), "%s", opusdec_source());

    /* 设备：复用全局唯一句柄。打开失败不阻塞连接（协议与统计照跑，监听仍走平滑队列）。 */
    if (devio_open()) {
        int cap_bytes = cap_from_ms(launch->buffer_ms);
        if (devio_start(cap_bytes, launch->feed)) {
            g_st.device_ok = 1;
            g_st.dev_handshake_ok = 1;
            elog("虚拟麦克风已就绪：容量 %d B（%d ms），灌音路径 %s",
                 cap_bytes, (cap_bytes + 48) / 96,
                 launch->feed == DEV_FEED_WRITE ? "WriteFile（平滑节奏）" : "IOCTL 0x222001（平滑节奏）");
        } else {
            elog("驱动握手失败：%s", devio_last_error());
            elog("提示：2022 驱动握手失败计数没有复位点，需重启电脑或重载驱动后重试");
        }
    } else {
        elog("未检测到 \\\\.\\WOMic：%s（可点“安装驱动”）", devio_last_error());
    }

    transport_prepare();
    if (!feed_start(launch->buffer_ms)) {
        devio_stop();
        opusdec_close();
        EnterCriticalSection(&g_cs);
        snprintf(g_st.last_error, sizeof(g_st.last_error), "无法创建灌音线程");
        g_st.state = ST_ERROR;
        LeaveCriticalSection(&g_cs);
        return launch_error(error, cap, "无法创建灌音线程");
    }
    InterlockedExchange(&g_run, 1);
    thread = (HANDLE)_beginthreadex(NULL, 0, worker, NULL, 0, NULL);
    if (!thread) {
        InterlockedExchange(&g_run, 0);
        feed_stop_join();
        devio_stop();
        opusdec_close();
        EnterCriticalSection(&g_cs);
        snprintf(g_st.last_error, sizeof(g_st.last_error), "无法创建会话线程");
        g_st.state = ST_ERROR;
        LeaveCriticalSection(&g_cs);
        return launch_error(error, cap, "无法创建会话线程");
    }
    /* 创建后立即关闭线程句柄；worker 自行收尾并置位 g_done，调用方无需轮询回收。 */
    CloseHandle(thread);
    return 1;
}

void eng_stop(void)
{
    if (!g_run) return;
    InterlockedExchange(&g_run, 0);
    if (g_launch.connection.caps.connect_cancel_transport) transport_cancel();
    if (g_tcp != INVALID_SOCKET) shutdown(g_tcp, SD_BOTH);
    if (g_done) WaitForSingleObject(g_done, INFINITE);
    /* worker 已按既有顺序完成清理：控制连接（104）→ 传输资源 → 媒体/回执
     * socket → 采集设备 → 解码器。显式停止只负责把状态复位为「未连接」。 */
    EnterCriticalSection(&g_cs);
    g_st.state = ST_IDLE;
    g_st.level = 0;
    g_st.level_phone = 0;
    g_st.peak = 0;
    g_st.db = -96.0f;
    g_st.db_phone = -96.0f;
    g_st.silent_frames = 0;
    LeaveCriticalSection(&g_cs);
}

void eng_snapshot(EngineStats *out)
{
    if (!g_cs_inited) { memset(out, 0, sizeof(*out)); return; }
    EnterCriticalSection(&g_cs);
    *out = g_st;
    LeaveCriticalSection(&g_cs);
}

/* R-39 监听开关：on=1 打开（失败返回 0，UI 回弹并记 WARN）；on=0 立刻停。 */
int eng_set_monitor(int on) { return monitor_enable(on); }

/* D-06 静音：只截输出（灌音前零填充），不碰电平统计，
 * 所以电平表照常显示输入电平、静音不会「变红」。 */
void eng_set_mute(int on) { InterlockedExchange(&g_mute, on ? 1 : 0); }
