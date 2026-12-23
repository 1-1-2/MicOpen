/* app.h — MicLink 客户端公共定义
 *
 * 设计约束（来自需求）：
 *  1. 体积几十 KB 级：纯 Win32 + GDI/GDI+（系统自带 dll，动态加载），静态链接 CRT，
 *     不引入 Qt/Electron/.NET，任何第三方解码器都做成可选动态加载。
 *  2. 零额外运行库：只用 kernel32/user32/gdi32/ws2_32/shell32/dwmapi/gdiplus
 *     这类每台 Windows 都有的系统组件；不依赖 VC++ Redistributable。
 *  3. 驱动相关的硬约束见 docs/protocol/driver-whitepaper.md §9，违反任一条都会「静悄悄失败」。
 */
#ifndef WOMIC_APP_H
#define WOMIC_APP_H

#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <stdint.h>
#include "transport.h"
#include "monitor.h"
#include "prefs.h"
#include "auto_reconnect.h"

/* ------------------------------------------------------------------ 版本 */
/* 产品名统一 MicLink（D-01：截图不得出现任何参照产品名）。
 * 注意：驱动相关字符串（Root\WOMic、\\.\WOMic、WO Mic 字样）不随产品名改动，
 * 那是第三方驱动的既有身份，见 docs/protocol/driver-whitepaper.md §9。 */
#define APP_NAME        "MicLink"
#define APP_VERSION     "1.0.0"
#define APP_VERSION_Q   1, 0, 0, 0

/* 内置驱动归属声明（--help / --status 输出与 NOTICE.md 保持一致） */
#define DRV_OWNER       "Wolicheng (WO Mic)"
#define DRV_VERSION     "2.1.0.0"
#define DRV_SOURCE_URL  "https://www.wolicheng.com/womic/"

/* ------------------------------------------------------------------ 主题 */
/* 04「安静助手」令牌：暖纸 / 墨线 / 柿子色 / 苔绿色，夜墨为另一张纸。
 * 新界面代码用 04 语义字段；旧字段名保留为同值兼容映射（monitor_ui /
 * ui_help / ui_switch 等仍在用）：bg=paper、card=paper_hi、sunken=paper_low、
 * stroke=line、text=ink、text_dim=ink_2、text_mute=ink_3、accent=clay、
 * ok=moss、warn=amber、err=bad。 */
typedef struct {
    /* 04 semantics */
    COLORREF paper;       /* 暖纸 / 夜墨底 */
    COLORREF paper_hi;    /* 输入框、浮层、锁定摘要底 */
    COLORREF paper_low;   /* 轨道、按下、弱底 */
    COLORREF ink;         /* 主文字 */
    COLORREF ink_2;       /* 次文字 */
    COLORREF ink_3;       /* 弱文字 / 刻度 */
    COLORREF line;        /* 细线 */
    COLORREF line_2;      /* 较强边线（输入框、分段条） */
    COLORREF well;        /* 通道栏淡底 */
    COLORREF clay;        /* 柿子色主操作 */
    COLORREF clay_ink;    /* 暖纸上的柿子深字 */
    COLORREF clay_bg;     /* 柿子浅底 */
    COLORREF moss;        /* 苔绿（就绪/健康） */
    COLORREF moss_bg;
    COLORREF amber;       /* 琥珀提醒 */
    COLORREF amber_bg;
    COLORREF bad;         /* 错误 */
    COLORREF bad_bg;
    COLORREF focus;       /* 焦点框 */
    COLORREF bar_bg;      /* 深色标题条 */
    COLORREF bar_fg;
    COLORREF bar_muted;
    COLORREF bar_line;
    COLORREF title_fg;
    COLORREF title_dim;
    /* legacy aliases */
    COLORREF bg;          /* bg-app 窗口底色 */
    COLORREF bg2;         /* 渐变次色（定稿为纯色，= bg） */
    COLORREF card;        /* bg-card 卡片 */
    COLORREF card_hi;     /* 卡片悬停/选中提亮 */
    COLORREF sunken;      /* bg-sunken 轨道·日志底·状态栏 */
    COLORREF stroke;      /* border 1px 描边 */
    COLORREF text;        /* text-1 主文字 */
    COLORREF text_dim;    /* text-2 次文字 */
    COLORREF text_mute;   /* text-3 弱文字/禁用 */
    COLORREF accent;      /* accent primary 底、选中分段、滑杆填充 */
    COLORREF accent_dim;  /* 强调色弱化（= acc_12） */
    COLORREF on_accent;   /* accent 上的文字 */
    COLORREF ok;          /* ok 已连接、驱动就绪、健康区间 */
    COLORREF warn;        /* warn 临界（抖动 80–200ms / 丢包 1%–5% / >-3 dBFS） */
    COLORREF err;         /* err 断开、驱动未就绪、破坏性操作 */
    COLORREF ok_12;       /* 徽标底 = ok 12% 混合 bg-card */
    COLORREF warn_12;     /* 徽标底 = warn 12% 混合 bg-card（同公式派生） */
    COLORREF acc_12;      /* 徽标底 = accent 12% 混合 bg-card */
    COLORREF err_12;      /* 徽标底 = err 12% 混合 bg-card */
    COLORREF pill;        /* pill 底 = accent 8% 混合 bg-card */
    COLORREF meter_off;   /* 电平表未点亮段（= sunken） */
    int      dark;
} Theme;

extern Theme g_th;
void theme_apply(int dark);

/* ------------------------------------------------------- 架构与驱动包 */
typedef enum {
    DRVARCH_UNKNOWN = 0,
    DRVARCH_INTEL   = 1,   /* PROCESSOR_ARCHITECTURE_INTEL  → womic.* */
    DRVARCH_AMD64   = 2,   /* PROCESSOR_ARCHITECTURE_AMD64 → womic_1.* */
    DRVARCH_ARM64   = 3    /* PROCESSOR_ARCHITECTURE_ARM64 → womic_2.* */
} DrvArch;

int  drvpkg_detect_arch(void);
const wchar_t *drvpkg_arch_dir(int arch);    /* "x86" / "amd64" / "arm64" */
const wchar_t *drvpkg_arch_label(int arch);  /* 人类可读，用于 --status */
int  drvpkg_available(int arch);             /* 内置包里有没有这一档 */
int  drvpkg_extract(int arch, const wchar_t *out_dir, int force);
int  drvpkg_extract_dir(const wchar_t *src_dir, const wchar_t *out_dir, int force);
const char *drvpkg_last_error(void);

/* ------------------------------------------------------------- 驱动状态 */
typedef enum {
    DRV_UNKNOWN = 0,
    DRV_NOT_INSTALLED,
    DRV_READY,          /* L1+L2 通过 */
    DRV_NEED_REBOOT,    /* INF 已装但设备起不来 */
    /* 以下是安装流程的瞬时/失败状态：由窗口对安装器进程的真实推进设置，
     * drv_detect 只产出上面的检测结论（UNKNOWN/NOT_INSTALLED/READY/NEED_REBOOT）。 */
    DRV_INSTALLING,     /* 正在启动驱动安装器 */
    DRV_WAIT_UAC,       /* 已请求提权，等待 Windows 权限提示 */
    DRV_WRITING,        /* 安装器进程正在写入驱动 */
    DRV_ERROR           /* 最近一次安装/提权失败，尚未解决 */
} DrvState;

typedef struct {
    DrvState state;
    int      arch;
    int      handle_ok;             /* L1：CreateFile \\.\WOMic 成功 */
    int      inf_ok;                /* L2：InfPath 非空 */
    int      sys_on_disk;           /* L3：System32\drivers\womic.sys 落盘 */
    wchar_t  inf_path[MAX_PATH];    /* oemNN.inf */
    wchar_t  inf_full[MAX_PATH];    /* 系统 INF 目录中的 oemNN.inf */
    wchar_t  provider[64];
    wchar_t  version[32];
    wchar_t  friendly[64];          /* 设备描述名（DriverDesc，D-09 pill 用真实值） */
    wchar_t  sys_path[MAX_PATH];
    char     detail[256];           /* 最近一次操作的说明/错误 */
} DrvStatus;

void   drv_set_external_pack(const wchar_t *dir);   /* --driver-pack */
const wchar_t *drv_external_pack(void);
int    drv_detect(DrvStatus *out, int probe_handle);
int    drv_install(void);
int    drv_uninstall(void);
int    drv_is_elevated(void);
const char *drv_last_error(void);
const wchar_t *drv_last_error_w(void);

/* ------------------------------------------------------------- 设备 IO */
/* 全部 IOCTL 编号来自 docs/protocol/driver-whitepaper.md §4（2022 驱动 2.1.0.0）。
 * 旧的 0x222000 是 2017 驱动的编号，在 2022 驱动上 51/51 失败，已删除。 */
#define DEV_CAP_MIN     1           /* 0x222014 无下界保护，0 会永久静音 */
#define DEV_CAP_MAX     0x2D00      /* 11520 B = 120 ms @48k/16/mono */
#define DEV_CAP_26MS    0x0A00
#define DEV_CAP_60MS    0x1680
#define DEV_CAP_120MS   0x2D00

typedef enum { DEV_FEED_IOCTL = 0, DEV_FEED_WRITE = 1 } DevFeedMode;

int  devio_open(void);              /* 全进程只调用一次；句柄长期持有 */
void devio_close(void);
int  devio_is_open(void);
int  devio_probe(int *val);         /* 0x22200C，恒 3；无副作用，可做存在性探测 */
int  devio_start(int capacity, DevFeedMode mode);   /* 完整握手 + 容量 + 启动 */
int  devio_stop(void);
int  devio_write(const void *pcm, int bytes);       /* 成功返回写入字节数 */
int  devio_rehandshake(void);       /* 门控被别的进程清零时的看门狗恢复 */
int  devio_handshake_ok(void);
int  devio_capacity(void);
int  devio_written_bytes(void);
const char *devio_last_error(void);

/* ------------------------------------------------------------- Opus */
int  opusdec_open(int rate);
void opusdec_close(void);
int  opusdec_ready(void);
int  opusdec_decode(const unsigned char *pkt, int len, int16_t *out, int cap, int fec);
const char *opusdec_source(void);   /* "static" / "opus.dll" / "none" */

/* ------------------------------------------------------------- 引擎 */
typedef enum {
    ST_IDLE = 0, ST_CONNECTING, ST_HANDSHAKE, ST_STREAMING, ST_ERROR
} EngState;

typedef struct {
    EngState state;
    char     peer[64];        /* 对端地址:端口 */
    char     session[32];     /* 会话标识（对端返回/本地生成） */
    char     codec[16];
    int      rate;            /* 协商采样率（8k/16k/48k） */
    int      rate_out;        /* 灌给驱动的采样率（恒 48000） */
    int      buffer_ms;       /* 环形缓冲档位 26/60/120 */
    int      gain_db10;       /* 本地增益，单位 0.1 dB（-600..+60）；% 只在 UI 反算显示 */
    uint64_t frames;          /* 收到帧数 */
    uint64_t last_frame_ms;   /* 最近一帧媒体到达时刻（GetTickCount64）；0 = 尚未收到 */
    uint64_t bytes;           /* 收到字节 */
    int      media_port;      /* 102 里上报的 UDP 媒体端口（0 = 尚未绑定） */
    int      media_fixed;     /* 1 = --media-port 指定；0 = 系统随机分配 */
    uint32_t lost;            /* 序号缺口估算 */
    uint32_t last_seq;
    uint32_t expected;        /* 期望收到的帧总数（已收 + 跳号），丢包率的分母 */
    int      vol;             /* 协议音量字节 0..9（5=原样，0=静音）；-1 = 还没收到包 */
    float    level;           /* 0..1 平滑电平 */
    float    peak;            /* 0..1 峰值保持 */
    float    db;              /* dBFS */
    /* 04 Windows 通道主表的口径（engine.c 的 eng_frame_process 产出）：
     *   level_phone/db_phone = 来自手机：协议推流音量之后、本地增益之前；
     *   level/peak/db        = 信号电平：本地增益之后、本地静音之前。
     * 本地静音只清零送往驱动/监听的输出样本，不改写这两组读数。 */
    float    level_phone;
    float    db_phone;
    int      kbps;            /* 瞬时码率 */
    /* 注意口径：这是 UDP 帧**到达间隔**的 EMA，是网络抖动（jitter），
     * 不是端到端延迟（编码+网络+解码+驱动缓冲都算上才是延迟）。
     * 以前标成「延迟」是错名，UI 一律显示「抖动」。 */
    int      jitter_ms;
    uint64_t injected;        /* 已注入驱动的 PCM 字节 */
    uint64_t last_inject_ms;  /* 最近一次成功写入驱动的时刻（GetTickCount64）；0 = 尚未写入 */
    int      device_ok;       /* 虚拟麦克风可写（复用同一句柄，不额外 CreateFile） */
    int      dev_handshake_ok;/* 驱动握手成功 */
    int      silent_frames;   /* 连续静音帧计数（VoiceMeter 转“无信号”用） */
    char     opus_src[16];    /* static / dll / none */
    char     last_error[512];
    DWORD    started_at;
    /* R-38w 对账通道（旁路 UDP media_port+1）：
     *   0 未启用（side socket bind 失败 / 未协商）
     *   1 正常（收到过探针并已回 report）
     *   2 对端未回执（我们开着，但对方一直不发探针） */
    int      echo_state;
    int      echo_probes;     /* 收到的探针数 */
} EngineStats;

/* 不可变启动单：启动期决定的条件一次收进这里，一次校验、一次交给引擎。
 * 运行中可调项（增益、扩展增益、静音、监听）仍是会话内实时控制。 */
typedef struct {
    TransportChoice connection; /* 连接选择 + 会话能力（连接层 transport_select 生成） */
    char     host[256];         /* 主机地址，与端口分开携带 */
    int      port;              /* TCP 控制端口 1..65535 */
    int      media_port;        /* UDP 媒体端口：0 = 随机 / 1..65535 = 固定 */
    int      rate;              /* 采样率 8000 / 16000 / 48000 */
    int      buffer_ms;         /* 环形缓冲档位 26 / 60 / 120 */
    int      gain_db10;         /* 会话启动时的本地增益，0.1 dB（-600..+140） */
    DevFeedMode feed;           /* 灌音方式：DEV_FEED_IOCTL / DEV_FEED_WRITE */
} EngLaunch;

/* 启动单构造（窗口程序与命令行 no-gui 共用）：按连接方式从连接层取会话能力，
 * 填好其余启动条件。返回 1 成功；未知连接方式或主机地址过长时返回 0。 */
int  eng_launch_init(EngLaunch *out, int transport_mode, const char *host,
                     int port, int media_port, int rate, int buffer_ms,
                     int gain_db10, DevFeedMode feed, char *error, int cap);
/* “手机建组、电脑加入”的启动单：connection.mode = TRANSPORT_MODE_DIRECT_JOIN，
 * 控制/媒体/回执都显式绑定 local_ipv4（P2P 地址），host 是手机 P2P 地址。
 * 没有本地 P2P 地址时不可构造，避免静默退回所有本地地址。 */
int  eng_launch_init_direct_join(EngLaunch *out, const char *local_ipv4, const char *host,
                                 int port, int media_port, int rate, int buffer_ms,
                                 int gain_db10, DevFeedMode feed, char *error, int cap);
/* 启动单校验（纯函数，不改运行状态）：返回 1 合法；0 时 error 写明原因。 */
int  eng_launch_check(const EngLaunch *launch, char *error, int cap);
/* 校验一次并启动会话。失败返回 0 且 error 写明原因。
 * worker 自行结束（错误或对端关闭）时由引擎内部完成资源回收并保留最后终态；
 * 窗口程序、命令行与测试都不需要轮询回收，失败后可直接再次启动。 */
int  eng_start(const EngLaunch *launch, char *error, int cap);
void eng_stop(void);
void eng_snapshot(EngineStats *out);   /* 线程安全快照 */
int  eng_device_available(void);       /* 不再独立开句柄：返回 devio_is_open() */

/* 静音（D-06 静音行）：真实生效 —— 灌入驱动前把 PCM 零填充，
 * 电平表照常显示输入电平（静音只截输出，不变红）。 */
void eng_set_mute(int on);
/* ---- 增益常量（R-31/R-47）：engine 与 UI 共用，只此一份 ----
 * 本地增益：单位 0.1 dB，低限恒 -600（-60 dB = 0.001 倍，不是静音）。
 * 上限随「扩展增益」开关在 +6.0 dB（200%）与 +14.0 dB（501%）之间切换，
 * 轨道 pos(0..1000) ↔ dB 线性，低端恒为 -60 dB，只把高端拉开：
 *   常态  dB = -60 + 66*pos/1000（跨度 660）
 *   扩展  dB = -60 + 74*pos/1000（跨度 740）
 * ⚠ 跨度 = 上限 − 下限：+140 对应 **740**，写成 800 会让拉满变成 1000%
 * （20 dB），与 GAIN_DB10_MAX_EXT 对不上，钳制会悄悄吃掉最后 60。
 *
 * 扩展档是刻意留的"炸麦"档：>100% 对满量程信号必然削波，样本侧在
 * engine.c 的 apply_gain() 里做 int16 **饱和钳制**（不是回绕），
 * 所以听到的是"削平的响"，不是整数环绕的爆音。
 * 静音只由 eng_set_mute() 表达，不再用"增益 0"表示。 */
#define GAIN_DB10_MIN      (-600)
#define GAIN_DB10_MAX      (60)     /* 常态上限：+6.0 dB = 200% */
#define GAIN_DB10_MAX_EXT  (140)    /* 扩展上限：+14.0 dB = 501% */
#define GAIN_SPAN_NORMAL   (GAIN_DB10_MAX - GAIN_DB10_MIN)    /* -600 → +60  */
#define GAIN_SPAN_EXT      (GAIN_DB10_MAX_EXT - GAIN_DB10_MIN)    /* -600 → +140 */

/* 设置本地增益（0.1 dB）。按当前范围上限钳制，返回实际值。 */
int  eng_set_gain_db(int db10);
/* R-47 扩展增益范围：1 = 上限抬到 +14 dB；0 = 回到 +6 dB。
 * 缩回时会把当前增益钳到新上限，返回钳后的实际值。 */
int  eng_set_gain_ext(int on);
int  eng_gain_ext(void);
/* 异步请求监听启停；实际设备状态见 monitor_snapshot。 */
int eng_set_monitor(int on);

/* 日志回调：引擎线程调用，UI 通过 PostMessage 转投 */
/* kind：0 INFO / 1 ERROR / 2 OK（与 ui_log_add 的分级一致，「复制全部」同收） */
typedef void (*LogFn)(const char *line, int kind);
void eng_set_logger(LogFn fn);

/* 单帧已解码 PCM 的后处理（公开的纯函数接缝，便于硬件无关测试）：
 *   1) 应用协议推流音量 vol（0..9，5 = 原样）；
 *   2) 在本地增益之前测出「来自手机」RMS → out->phone_rms；
 *   3) 应用本地增益 gain_db10（0.1 dB，饱和钳制）；
 *   4) 测出主表「信号电平」RMS（本地增益之后、本地静音之前）→ out->signal_rms；
 *   5) mute != 0 时只把输出样本清零；signal_rms/phone_rms 保持不变。
 * pcm 原地作为送往驱动/监听的样本。out 允许为 NULL。 */
typedef struct {
    float phone_rms;
    float signal_rms;
} EngFrameMeter;
void  eng_frame_process(int16_t *pcm, int samples, int vol, int gain_db10,
                        int mute, EngFrameMeter *out);

/* 灌音节奏与水位控制的纯函数接缝（engine.c 实现，test_architecture 离线验证）：
 * 网络突发入用户态队列，独立线程按 QPC 匀速把 PCM 写给驱动并用 WriteFile 实际
 * 返回字节数记账，未写完的部分留在待写缓冲里下一拍重发。 */
typedef struct {
    int cap_bytes;          /* 0x222014 驱动环容量（字节） */
    int ring_prime_ms;      /* 启动时预置进驱动环的水位（毫秒，须小于容量） */
    int user_prebuffer_ms;  /* 用户态队列攒够多少毫秒才开始输出（毫秒） */
    int max_chunk_ms;       /* 单次写给驱动的最大毫秒数 */
    int target_q_ms;        /* 稳态用户态队列目标水位（毫秒） */
} EngFeedProfile;
void  eng_feed_pacer_config(int buffer_ms, EngFeedProfile *out);
int   eng_feed_pacer_plan(int primed, int64_t target_bytes, int64_t fed_bytes,
                          int max_chunk_bytes, int pending_bytes, int *out_pull_samples);
double eng_feed_resample_step(int used_samples, int target_samples);

/* 单实例回调：第二个实例的命令行被转发过来 */
typedef void (*SingleInstCb)(const wchar_t *cmdline);
typedef void (*SingleInstActivate)(void);

/* ------------------------------------------------------------- 单实例 */
/* 返回：1 = 本进程是唯一实例；0 = 已有实例在跑（命令行已转发，调用方应退出） */
int  singleinst_init(SingleInstCb cb, SingleInstActivate act);
void singleinst_shutdown(void);

/* ------------------------------------------------------------- CLI */
typedef struct {
    const wchar_t *host_pos;  /* --host 的原始（宽字符）值 */
    int         transport;
    int         transport_set; /* 1 = 命令行显式给出了连接方式（或旧的 Wi-Fi 地址简写） */
    int         port;         /* --port，默认 8125 */
    int         media_port;   /* --media-port，0 = 随机分配（默认） */
    int         rate;         /* --rate 48000/16000/8000 → rate_idx 2/1/0 */
    int         rate_idx;
    int         buffer_ms;    /* --buffer 26|60|120 */
    int         gain;         /* --gain 0..200 */
    int         connect;      /* --connect */
    int         status;       /* --status */
    int         install;      /* --install-driver */
    int         uninstall;    /* --uninstall-driver */
    int         no_gui;       /* --no-gui */
    int         help;         /* --help */
    int         version;      /* --version */
    int         dark;         /* --dark */
    int         light;        /* --light */
    int         theme_set;
    int         feed_write;   /* 默认 1（WriteFile）；--feed ioctl 置 0 切回旧 IOCTL */
    int         console;      /* 输出是否需要走 stdout（已挂上控制台） */
    int         gain_table;   /* --gain-table：打印增益映射表后退出（CI/回归用） */
    int         gain_ext;     /* --gain-ext：配合 --gain-table 打印扩展量程表（R-47） */
    const wchar_t *driver_pack;  /* --driver-pack <dir> */
    int         argc;
    wchar_t   **argv;
} CliArgs;

#define CLI_EXIT_OK        0
#define CLI_EXIT_PARAM     1
#define CLI_EXIT_CONNECT   2
#define CLI_EXIT_DEVUNAVA  3
#define CLI_EXIT_DEVINST   4

int  cli_parse(CliArgs *a, int argc, wchar_t **argv);
const char *cli_parse_error(void);    /* cli_parse 返回 0 时的具体原因（不是 NULL） */
void cli_attach_console(void);        /* -mwindows 下的输出方案 */
void cli_detach_console(void);
int  cli_run(CliArgs *a);             /* 返回 1 表示需要退出进程（code 见 cli_exit_code） */
int  cli_exit_code(void);
void cli_print_help(void);
const char *cli_help_text(void);      /* GUI 说明书窗口复用同一份文本 */
void cli_set_defaults(CliArgs *a);

/* ------------------------------------------------------------- 界面 */
#define LOG_LINES 200
#define LOG_LEN   1024
#define UI_BT_MAX_PAIRED   32   /* 蓝牙已配对设备快照上限（与旧菜单一致） */
#define UI_USB_MAX_DEVICES TRANSPORT_USB_MAX_DEVICES
#define UI_USB_SERIAL_MAX  TRANSPORT_USB_SERIAL_MAX

typedef struct { char text[LOG_LEN]; wchar_t ts[16]; int kind; } LogLine;

typedef struct {
    HWND  hwnd;
    HWND  edit_host, edit_port, edit_media;
    HWND  cb_mon_device;       /* 监听输出设备下拉（主栏快捷控制） */
    HWND  edit_ssid, edit_pass;
    HWND  edit_bt;             /* 蓝牙高级：手动 12 位地址（id 105） */
    HBRUSH br_card;
    HBRUSH br_sunken;           /* 输入框底色刷（= paper_hi，随主题重建） */
    UINT  dpi;
    int   w, h;                /* 客户区设备像素尺寸 */
    int   scroll_x, scroll_y;  /* 控制台横向 / 纵向滚动偏移（设备像素） */
    int   content_w, content_h;/* 虚拟内容尺寸（布局后得出） */
    int   hover, pressed;
    int   drag_slider, drag_log, drag_scroll_h, drag_scroll_v, drag_monvol;
    int   monitor;             /* 监听期望态（镜像 monitor_snapshot.wanted） */
    int   seg_rate;            /* 0 48k 1 16k 2 8k */
    int   buf_idx;             /* 0 26ms 1 60ms 2 120ms */
    int   gain_db10;           /* 本地增益，0.1 dB（低限 -600；上限随 gain_ext 切换） */
    int   gain_ext;            /* 扩展增益范围：1 = 上限 +14 dB（501%） */
    int   dark;
    int   running;
    int   transport;           /* 0 Wi-Fi (LAN/hotspot) /1 Wi-Fi Direct /2 RFCOMM /3 USB ADB */
    int   mute;                /* 本地静音（eng_set_mute 真实生效） */
    int   advanced_open;       /* Wi-Fi「更多连接设置」展开 */
    int   error;               /* 1 = 最近一次连接失败，尚未被修改/重试清除 */
    int   error_kind;          /* UiErrorKind（0 = 普通错误） */
    int   diag_open;           /* 底部「排查」抽屉打开 */
    int   settings_open;       /* 标题栏「设置」抽屉打开 */
    int   settings_scroll;     /* 设置抽屉滚动偏移（设备像素） */
    int   drag_set_scroll;     /* 正在拖动设置抽屉滚动条 */
    wchar_t form_host[256];    /* Wi-Fi 表单值（EDIT 控件的同源快照） */
    wchar_t form_port[32];
    wchar_t form_media[32];
    wchar_t form_ssid[96];     /* 无线直连表单值（EDIT 控件的同源快照） */
    wchar_t form_pass[96];
    int   direct_show_pass;    /* 口令输入框当前是否明文显示 */
    int   direct_manual_open;  /* 直连页：默认隐藏的组名/口令备用加入表单是否展开 */
    int   direct_sel;          /* 当前选中的网卡下标（main.c 的候选缓存） */
    char  direct_error[1024];  /* 最近一次加入失败的原始原因（只给映射/排查，无口令）；容纳完整 WPS 诊断尾 */
    /* 04 蓝牙 / USB 接入：表单快照 + 最近一次只读探测结果（不是连接事实） */
    wchar_t form_bt_addr[16];      /* 选中的已配对设备地址（12 位大写十六进制） */
    int   bt_manual;               /* 高级：改用手动 12 位蓝牙地址 */
    wchar_t form_bt_manual[64];    /* 手动蓝牙地址原始输入 */
    TransportDevice bt_devices[UI_BT_MAX_PAIRED];
    int   bt_count;
    int   bt_probed;
    TransportUsbProbe usb_probe;   /* 最近一次 transport_usb_probe 的结果 */
    int   usb_probed;
    int   usb_probe_busy;          /* 后台探测线程正在运行 */
    wchar_t form_usb_serial[UI_USB_SERIAL_MAX]; /* 多台时选中的序列号 */
    int   usb_help_open;           /* USB「怎么准备 ADB」展开 */
    int   stat_half;           /* 500ms 节拍计数 */
    Prefs prefs;               /* 记住的非敏感偏好（地址/设备提示、增益、监听音量、两个自动开关） */
    AutoReconnect rc;          /* 会话意外中断后的有限自动重连状态机 */
    LogLine logs[LOG_LINES];
    int   log_head, log_count;
    EngineStats st;            /* 每帧快照（电平/环形/横条用） */
    EngineStats st_disp;       /* 500ms 快照（状态栏与面板摘要用，D-14） */
    MonitorStatus mon;         /* 监听期望/实际状态镜像 */
    DrvStatus drv;
    int   tick;
    wchar_t toast[256];        /* 复制/清空等操作的短暂反馈（明确成功或失败） */
    unsigned long toast_until; /* GetTickCount() 到期时间；0 = 当前没有反馈 */
    int   focus_id;            /* 当前键盘焦点控件（下方 ID_EDIT_* / ID_MON_DEVICE 等） */
    int   kbd_focus;           /* 1 = 键盘导航中，绘制清楚的焦点框 */
    int   focus_return;        /* 打开抽屉前的焦点入口；关闭后恢复到这里 */
} Ui;

extern Ui g_ui;

/* 命中 id */
enum {
    ID_NONE = 0,
    ID_MIN, ID_MAX, ID_CLOSE,
    ID_THEME,
    ID_CONN,
    ID_TRANS0, ID_TRANS1, ID_TRANS2, ID_TRANS3,
    ID_ADV,
    ID_MUTE, ID_MONITOR, ID_MON_SW, ID_MON_VOL, ID_GAINEXT,
    ID_SLIDER,
    ID_DRVACT, ID_DRVRECHECK, ID_UNINSTALL, ID_HELP,
    ID_RATE0, ID_RATE1, ID_RATE2,
    ID_BUF0, ID_BUF1, ID_BUF2,
    ID_DIAG, ID_DIAG_CLOSE, ID_COPYLOG, ID_COPYDIAG, ID_CLEARLOG, ID_PAUSELOG, ID_LOG_SCROLL,
    ID_ERROR_DIAG,              /* 就地错误块里的「查看排查」 */
    ID_SCROLL_H, ID_SCROLL_V,
    ID_PASS_TOGGLE,
    ID_ADAPTER0, ID_ADAPTER1, ID_ADAPTER2, ID_ADAPTER3,
    ID_ADAPTER4, ID_ADAPTER5, ID_ADAPTER6, ID_ADAPTER7,
    ID_BT_MANUAL, ID_BT_RECHECK, ID_BT_OPEN_SETTINGS,
    ID_BT_DEV0,                /* +0..+UI_BT_MAX_PAIRED-1：已配对设备行 */
    ID_USB_RECHECK = ID_BT_DEV0 + UI_BT_MAX_PAIRED,
    ID_USB_HELP,
    ID_USB_DEV0,               /* +0..+UI_USB_MAX_DEVICES-1：多台设备行 */
    ID_MAX_ = ID_USB_DEV0 + UI_USB_MAX_DEVICES,
    ID_SETTINGS,               /* 标题栏「设置」按钮 */
    ID_SETTINGS_CLOSE,
    ID_SET_AUTORECONNECT,      /* 设置：会话中断后自动重连 */
    ID_SET_AUTOCONNECT,        /* 设置：启动时自动连接上次设备 */
    ID_SET_CLEAR,              /* 设置：清空已记住的内容 */
    ID_SETTINGS_SCROLL,        /* 设置抽屉滚动条 */
    ID_WPS,                    /* 无线直连：WPS 免口令配对入口 */
    ID_WPS_MANUAL,             /* 无线直连：展开/收起口令备用加入 */
    /* 以下是无障碍/键盘焦点用的逻辑 id，与原生子控件的 HWND 控件号（100..105,
     * 110）错开，避免与菜单/命令 id 混用。 */
    ID_EDIT_HOST = 200,
    ID_EDIT_PORT,
    ID_EDIT_MEDIA,
    ID_EDIT_SSID,
    ID_EDIT_PASS,
    ID_EDIT_BT,
    ID_MON_DEVICE = 210
};

/* 界面模块（详见各 .h） */
void ui_log_add(const char *s, int kind);
int  ui_log_count(void);
const LogLine *ui_log_get(int i);   /* i=0 为最新 */

void ui_layout_compute(void);
void ui_draw_all(HDC dc);
int  ui_hit_test(int x, int y);
void ui_on_click(int id, int x, int y);
void ui_on_release(void);
void ui_toggle_theme(void);
void ui_mark_dirty(void);
void ui_show_help(HINSTANCE hInst, HWND parent);
int  ui_help_handle_key(WPARAM vk);

#endif /* WOMIC_APP_H */
