/* ui_model.h — 04 Windows 主框架的「显示选择」测试接缝
 *
 * 这里只做展示派生：输入现有连接/引擎/驱动状态与 Wi-Fi 表单，输出界面要显示的
 * 主状态、接力句、主操作、禁用原因、校验结果和主表读数文案。它不保存任何连接
 * 事实，也不启动/停止会话；真正的状态仍归引擎、驱动检测与 UI 输入控件所有。
 */
#ifndef MICLINK_UI_MODEL_H
#define MICLINK_UI_MODEL_H

#include "app.h"

/* 主状态（04 顶部接力句与输出卡共用这一份分类） */
typedef enum {
    UI_MAIN_IDLE = 0,
    UI_MAIN_CONNECTING,
    UI_MAIN_CONNECTED_NO_MEDIA,
    UI_MAIN_RECEIVING,
    UI_MAIN_LOCAL_MUTED,
    UI_MAIN_ERROR,
    UI_MAIN_DRIVER_NOT_READY
} UiMainState;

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
    UI_FIELD_MEDIA
} UiWifiField;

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
    int monitor_wanted;
    int monitor_active;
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
} UiWifiValidation;

typedef struct {
    UiPrimaryAction action;
    wchar_t label[40];
    wchar_t guard[256];            /* 主按钮旁「为什么现在不能点」；可点且无提醒时为空 */
    wchar_t helper[128];           /* 进行态/锁定态的辅助句 */
    int enabled;                   /* 是否可点（校验不通过时为 0，点击仍会定位错误字段） */
    int blocked;                   /* 被门控/字段错误/未接入的方式拦住 */
    UiWifiField focus_field;       /* 字段错误时焦点应回到哪一格 */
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

void ui_wifi_validate(const UiWifiForm *form, UiWifiValidation *out);
UiMainState ui_main_state(const UiStateInput *in);
void ui_relay_view(const UiStateInput *in, UiRelayView *out);
void ui_primary_view(const UiStateInput *in, const UiWifiValidation *wifi,
                     UiPrimaryView *out);
void ui_channel_view(const UiStateInput *in, float phone_db, float signal_db,
                     float peak_db, UiChannelView *out);
void ui_output_view(const UiStateInput *in, UiOutputView *out);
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
