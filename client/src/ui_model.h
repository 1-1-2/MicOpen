/* ui_model.h — 04 Windows 主框架的「显示选择」测试接缝
 *
 * 这里只做展示派生：输入现有连接/引擎/驱动状态与 Wi-Fi / 无线直连 / 蓝牙 / USB
 * 表单及最近一次设备探测结果，输出界面要显示的主状态、接力句、主操作、禁用原因、
 * 校验结果、只读摘要和主表读数文案。它不保存任何连接事实，也不启动/停止会话；
 * 真正的状态仍归引擎、驱动检测与 UI 输入控件所有。
 */
#ifndef MICLINK_UI_MODEL_H
#define MICLINK_UI_MODEL_H

#include "app.h"
#include "join_session.h"
#include "prefs.h"

/* 媒体/写入“仍在流动”的新鲜窗口：20 ms 一帧，超过这个时间没有新帧就降级为
 * “已连接但没有声音”，不再拿历史 frames/injected 继续声称正在接收/写入。 */
#define UI_MEDIA_STALE_MS 1500ULL

/* 主状态（04 顶部接力句与输出卡共用这一份分类） */
typedef enum {
    UI_MAIN_IDLE = 0,
    UI_MAIN_CONNECTING,
    UI_MAIN_CONNECTED_NO_MEDIA,
    UI_MAIN_RECEIVING,
    UI_MAIN_LOCAL_MUTED,
    UI_MAIN_ERROR,
    UI_MAIN_DRIVER_NOT_READY,
    UI_MAIN_RECONNECTING
} UiMainState;

/* 错误态的具体来源；UI_ERR_NONE 保持原有通用错误文案。 */
typedef enum {
    UI_ERR_NONE = 0,
    UI_ERR_RECONNECT_EXHAUSTED,
    UI_ERR_RECONNECT_CANCELED,
    UI_ERR_RECONNECT_DISABLED,
    UI_ERR_STARTUP_FAILED
} UiErrorKind;

typedef enum {
    UI_ACT_CONNECT = 0,
    UI_ACT_CANCEL,
    UI_ACT_DISCONNECT,
    UI_ACT_RETRY
} UiPrimaryAction;

typedef enum {
    UI_FIELD_NONE = 0,
    UI_FIELD_HOST,
    UI_FIELD_PORT,
    UI_FIELD_MEDIA,
    UI_FIELD_BT_MANUAL,         /* 蓝牙高级：手动 12 位地址 */
    UI_FIELD_USB_DEVICE         /* USB 多台：选择序列号 */
} UiWifiField;

typedef enum {
    UI_DIRECT_FIELD_NONE = 0,
    UI_DIRECT_FIELD_SSID,
    UI_DIRECT_FIELD_PASS,
    UI_DIRECT_FIELD_ADAPTER
} UiDirectField;

/* 无线直连网卡频段提示：只有能确定“仅 2.4 GHz”时才给提示；其余一律
 * 未知（绝不声称已兼容手机组频段）。 */
typedef enum {
    UI_DIRECT_BAND_UNKNOWN = 0,
    UI_DIRECT_BAND_24_ONLY = 1
} UiDirectBand;

typedef enum {
    UI_OUT_WAITING_CONNECT = 0,
    UI_OUT_WAITING_MEDIA,
    UI_OUT_WRITING,
    UI_OUT_MUTED,
    UI_OUT_NONE
} UiOutputState;

/* 现有状态的只读投影。 */
typedef struct {
    int transport;                 /* TRANSPORT_MODE_WIFI .. TRANSPORT_MODE_USB */
    int running;
    int engine_state;              /* EngState 快照 */
    unsigned long long frames;     /* 已收到的媒体帧数 */
    int mute;                      /* 本地静音 */
    int gain_db10;                 /* 本地增益，0.1 dB */
    int driver_state;              /* DrvState */
    int has_error;                 /* 会话失败且用户尚未通过修改输入/重试清除 */
    unsigned long long injected;   /* 已注入驱动的 PCM 字节 */
    int device_ready;              /* 引擎报告虚拟麦克风可写 */
    unsigned long long now_ms;     /* 当前时刻（GetTickCount64） */
    unsigned long long last_frame_ms;  /* 最近一帧媒体到达时刻；0 = 尚未收到 */
    unsigned long long last_inject_ms; /* 最近一次成功写入驱动的时刻；0 = 尚未写入 */
    int monitor_wanted;
    int monitor_active;
    int direct_phase;              /* MIC_JOIN_SESSION_*（仅无线直连；其它方式为 0） */
    int direct_canceled;           /* 上一次加入被用户取消 */
    char direct_local_ipv4[16];    /* 本次加入得到的 P2P 本机地址（未知为空） */
    /* 07：自动重连投影（由 AutoReconnect 状态机 + 时钟算出，只供显示） */
    int error_kind;                /* UiErrorKind */
    int reconnect_active;          /* WAITING 或 TRYING */
    int reconnect_trying;          /* 1 = 某次尝试进行中 */
    int reconnect_attempt;         /* 1..3 */
    int reconnect_total;           /* 共 3 次 */
    int reconnect_remaining_ms;    /* 等待倒计时剩余毫秒（仅 WAITING） */
} UiStateInput;

typedef struct {
    UiMainState state;
    wchar_t tag[32];
    wchar_t title[96];
    wchar_t turn[16];
    wchar_t next[256];
    int neutral;                   /* 轮到的是否为电脑/系统（淡色签） */
} UiRelayView;

typedef struct {
    wchar_t host[256];
    wchar_t port[32];
    wchar_t media[32];
    int rate;                      /* 48000 / 16000 / 8000 */
    int buffer_ms;                 /* 26 / 60 / 120 */
} UiWifiForm;

typedef struct {
    wchar_t host_error[128];
    wchar_t port_error[128];
    wchar_t media_error[128];
    int ok;
    UiWifiField first_bad;
    char host_utf8[512];           /* 校验通过并 trim 后可直接交给启动单的地址 */
    int port;                      /* ok 时的控制端口 */
    int media_port;                /* ok 时：0 = 留空（随机） */
    int rate;                      /* 表单里的采样率（48000 / 16000 / 8000） */
    int buffer_ms;                 /* 表单里的缓冲（26 / 60 / 120） */
} UiWifiValidation;

/* ---------------------------------------------------------- 蓝牙 / USB 表单 */
/* 这些结构只承载「当前界面输入 + 一次设备探测结果」的只读投影，
 * 连接事实仍只属于引擎与 UI 输入控件。 */

typedef struct {
    wchar_t name[128];
    wchar_t address[16];           /* 12 位大写十六进制（无分隔符） */
} UiBtDevice;

typedef struct {
    const UiBtDevice *devices;     /* 已配对设备快照 */
    int count;
    wchar_t selected[16];          /* 选中的已配对设备地址；空 = 未选 */
    int manual;                    /* 高级里的「改用手动输入 12 位蓝牙地址」 */
    wchar_t manual_text[64];       /* 手动地址原始输入（可带冒号、连字符、空格） */
} UiBluetoothForm;

typedef struct {
    wchar_t manual_error[128];     /* 手动地址就地错误；非手动或合法时为空 */
    wchar_t manual_normalized[16]; /* 合法的手动地址：12 位大写十六进制 */
    int manual_ok;
    int manual;                    /* 1 = 这次会话用的是高级里的手动地址 */
    int ready;                     /* 可以连接 */
    wchar_t guard[256];            /* 主按钮旁「为什么现在不能点」；ready 时为空 */
    wchar_t target[128];           /* 只读摘要用：已配对设备名或手动地址 */
    char endpoint[16];             /* ready 时交给启动单的 12 位大写十六进制 */
    int focus_manual;              /* 点击被拦的主按钮时把焦点带回手动地址 */
} UiBluetoothView;

typedef enum {
    UI_USB_UNCHECKED = 0,          /* 还没检查过 */
    UI_USB_CHECKING,               /* 正在后台检查 */
    UI_USB_NO_ADB,                 /* 找不到 adb.exe 或 ADB 不能工作 */
    UI_USB_UNAUTHORIZED,           /* 有设备但还没允许这台电脑 */
    UI_USB_NO_DEVICE,              /* 没有发现开启 USB 调试的手机 */
    UI_USB_ONE,                    /* 唯一一台已授权设备，自动选中 */
    UI_USB_MULTI                   /* 多台已授权设备，必须选序列号 */
} UiUsbState;

typedef struct {
    int adb_available;             /* 1 = 找到 adb.exe 且能列出设备 */
    int saw_unauthorized;          /* 1 = 看到了未授权设备 */
    int count;                     /* 已授权设备数（0..UI_USB_MAX_DEVICES） */
    wchar_t serials[UI_USB_MAX_DEVICES][UI_USB_SERIAL_MAX];
    int checking;                  /* 1 = 后台正在重新检查 */
} UiUsbProbe;

typedef struct {
    const UiUsbProbe *probe;       /* 最近一次探测；NULL = 还没检查 */
    wchar_t selected[UI_USB_SERIAL_MAX]; /* 多台时用户选中的序列号 */
} UiUsbForm;

typedef struct {
    UiUsbState state;
    int ready;
    wchar_t guard[256];
    wchar_t selected_serial[UI_USB_SERIAL_MAX]; /* ready 时交给启动单的序列号 */
    wchar_t title[128];            /* 状态抬头（就地说明） */
    wchar_t detail[384];           /* 事实与下一步 */
} UiUsbView;

typedef struct {
    wchar_t label[32];
    wchar_t value[160];
} UiSummaryRow;

typedef struct {
    wchar_t fact[256];
    wchar_t cause[256];
    wchar_t next[256];
} UiErrorView;

/* 无线直连（手机建组、电脑加入）表单与网卡候选；纯输入，不是连接事实。 */
typedef struct {
    wchar_t ssid[96];
    wchar_t passphrase[96];
    int show_passphrase;           /* 仅影响输入框显示，不改变校验 */
} UiDirectForm;

typedef struct {
    wchar_t name[256];
    int wireless;
    int carries_default_route;
    int internet;
    int band;                      /* UiDirectBand */
} UiDirectAdapter;

typedef struct {
    wchar_t ssid_error[128];
    wchar_t pass_error[128];
    wchar_t adapter_error[160];
    int ok;
    UiDirectField first_bad;
    char ssid_utf8[64];            /* 校验通过（trim 后）可交给加入内核的组名 */
    char passphrase_utf8[64];      /* 校验通过的口令；只在内存，不落盘/不写日志 */
    int selected;                  /* 校验通过的网卡下标；-1 表示无 */
} UiDirectValidation;

typedef struct {
    wchar_t ssid[96];
    wchar_t pass_masked[64];
    wchar_t adapter[256];
    wchar_t local_ipv4[24];
} UiDirectSummary;

typedef struct {
    wchar_t fact[192];
    wchar_t cause[192];
    wchar_t next[224];
} UiErrorCopy;

typedef struct {
    UiPrimaryAction action;
    wchar_t label[40];
    wchar_t guard[256];            /* 主按钮旁「为什么现在不能点」；可点且无提醒时为空 */
    wchar_t helper[128];           /* 进行态/锁定态的辅助句 */
    int enabled;                   /* 是否可点（校验不通过时为 0，点击仍会定位错误字段） */
    int blocked;                   /* 被门控/字段错误/未接入的方式拦住 */
    UiWifiField focus_field;       /* 字段错误时焦点应回到哪一格 */
    UiDirectField direct_focus_field; /* 无线直连字段错误时焦点应回到哪一格 */
} UiPrimaryView;

typedef struct {
    int live;                      /* 正在接收（本地静音也算 live，主表照读） */
    int from_known;
    int signal_known;
    int flag_on;
    int clip;
    int can_mute;
    wchar_t from_text[32];
    wchar_t signal_text[32];
    wchar_t signal_flag[24];
    wchar_t peak_text[48];
    int from_bar_pm;               /* 0..1000 */
    int signal_bar_pm;             /* 0..1000 */
    int peak_bar_pm;               /* 0..1000 */
    wchar_t note[256];
    int note_strong;
} UiChannelView;

typedef struct {
    UiOutputState state;
    wchar_t label[48];
    wchar_t note[160];
} UiOutputView;

/* 本机监听旁路（与虚拟麦克风输出分开）：显示派生，不保存事实。 */
typedef enum {
    UI_MON_OFF = 0,
    UI_MON_OPENING,
    UI_MON_PLAYING,
    UI_MON_MUTED,          /* 监听输出设备已开，但本地静音截断了监听副本 */
    UI_MON_UNAVAILABLE     /* 没有输出、设备失效或初始化失败 */
} UiMonitorState;

typedef struct {
    UiMonitorState state;
    int on;                         /* 用户期望开启（monitor.wanted） */
    int active;                     /* 播放设备已就绪（monitor.active） */
    int muted;                      /* 本地静音正在拦住监听 */
    int warning;                    /* 需要强调（被静音或不可用） */
    int issue;                      /* MonitorIssue，供实验室内显示 */
    wchar_t badge[64];              /* 关 / 开 / 开 · 静音拦截 / 开 · 无输出 … */
    wchar_t note[384];              /* 当前说明或失败原因 + 下一步 */
    wchar_t mute_note[160];         /* 本地静音拦住监听时的单独提示 */
    wchar_t device[360];            /* 输出设备行（不含「输出设备」标签） */
    wchar_t volume[32];             /* 监听音量百分比 */
    wchar_t effect[256];            /* 处理模块的选择 / 可用性 / 实际效果状态 */
} UiMonitorView;

/* 设置抽屉的显示派生（只读投影 Prefs + 当前是否被会话锁住）。 */
typedef struct {
    wchar_t remembered_method[32];
    wchar_t remembered_target[256];
    wchar_t remembered_gain[64];
    wchar_t remembered_volume[32];
    int auto_reconnect;
    int auto_connect_start;
    int clear_enabled;
    wchar_t clear_label[128];
    wchar_t clear_guard[192];
    wchar_t memory_note[384];
    wchar_t pass_note[384];
    wchar_t choice1_title[64];
    wchar_t choice1_desc[384];
    wchar_t choice2_title[64];
    wchar_t choice2_desc[384];
    wchar_t startup_title[64];
    wchar_t startup_note[384];
} UiSettingsView;

void ui_wifi_validate(const UiWifiForm *form, UiWifiValidation *out);
void ui_direct_validate(const UiDirectForm *form, const UiDirectAdapter *adapters,
                        int count, int selected, UiDirectValidation *out);
int  ui_direct_adapter_selectable(const UiDirectAdapter *adapter);
void ui_direct_adapter_status(const UiDirectAdapter *adapter, wchar_t *out, int cap);
void ui_direct_adapter_note(const UiDirectAdapter *adapter, wchar_t *out, int cap);
const wchar_t *ui_direct_hint_text(void);
void ui_direct_summary(const UiDirectForm *form, const UiDirectAdapter *selected_adapter,
                       const char *local_ipv4, UiDirectSummary *out);
void ui_direct_error_view(const char *raw_error_utf8, UiErrorCopy *out);
UiMainState ui_main_state(const UiStateInput *in);
void ui_relay_view(const UiStateInput *in, UiRelayView *out);
void ui_primary_view(const UiStateInput *in, const UiWifiValidation *wifi,
                     const UiDirectValidation *direct, UiPrimaryView *out);
/* 同时带蓝牙 / USB 派生的主操作视图；ui_primary_view 等价于 bt=usb=NULL。 */
void ui_primary_view_full(const UiStateInput *in, const UiWifiValidation *wifi,
                          const UiDirectValidation *direct,
                          const UiBluetoothView *bt, const UiUsbView *usb,
                          UiPrimaryView *out);
/* 手动 12 位蓝牙地址：允许冒号/连字符/空白作分隔，规范化成 12 位大写十六进制。 */
void ui_bt_address_validate(const wchar_t *text, wchar_t *normalized, int ncap,
                            wchar_t *error, int ecap, int *ok);
void ui_bluetooth_view(const UiBluetoothForm *form, UiBluetoothView *out);
void ui_usb_view(const UiUsbForm *form, UiUsbView *out);
/* 就地错误的事实 / 原因 / 下一步（按当前方式）；原始错误码只留在排查日志。 */
void ui_error_view(const UiStateInput *in, UiErrorView *out);
/* 连接期间只读摘要行：只列当前方式真正用到的字段（Wi-Fi 4 行 / 蓝牙 1 行 / USB 1 行）。 */
int ui_lock_summary_rows(const UiStateInput *in, const UiWifiValidation *wifi,
                         const UiBluetoothView *bt, const UiUsbView *usb,
                         UiSummaryRow *rows, int capacity);
void ui_channel_view(const UiStateInput *in, float phone_db, float signal_db,
                     float peak_db, UiChannelView *out);
void ui_output_view(const UiStateInput *in, UiOutputView *out);
void ui_monitor_view(const UiStateInput *in, const MonitorStatus *mon, UiMonitorView *out);
void ui_settings_view(const Prefs *prefs, int locked, UiSettingsView *out);
void ui_phone_vol_text(int vol, wchar_t *out, int cap);

const wchar_t *ui_method_label(int transport);
const wchar_t *ui_method_action(int transport);
const wchar_t *ui_driver_badge(int driver_state);
const wchar_t *ui_driver_guard(int driver_state);
const wchar_t *ui_driver_description(int driver_state);
const wchar_t *ui_driver_action_label(int driver_state);
const wchar_t *ui_driver_alt_label(int driver_state);
int ui_driver_action_enabled(int driver_state);
int ui_driver_can_connect(int driver_state);
int ui_driver_can_uninstall(int driver_state);

#endif /* MICLINK_UI_MODEL_H */
