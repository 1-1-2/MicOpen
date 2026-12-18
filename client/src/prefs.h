/* prefs.h — Windows 04 的非敏感偏好记忆（仅落盘普通偏好）
 *
 * 记住：上次连接方式、地址或设备提示、本地增益（含扩展量程）、监听音量、
 * USB 上次使用的序列号提示、两个默认关闭的自动开关。绝不包含：无线直连口令、
 * 当前是否连接/静音/监听等
 * 会话状态。口令只交给系统无线配置（WPA2-PSK profile），不进入本结构。
 */
#ifndef MICLINK_PREFS_H
#define MICLINK_PREFS_H

#include <wchar.h>

typedef struct {
    int auto_reconnect;        /* 会话意外中断后自动重连；默认 0 */
    int auto_connect_start;    /* 启动时自动连接上次设备；默认 0 */
    int last_transport;        /* TRANSPORT_MODE_WIFI..USB；默认 Wi-Fi */
    wchar_t wifi_host[256];    /* 记住的 Wi-Fi 地址提示；空 = 没记住 */
    wchar_t wifi_port[32];     /* 记住的控制端口；默认 "8125" */
    wchar_t direct_group[96];  /* 记住的无线直连组名；不记口令 */
    wchar_t bt_addr[16];       /* 记住的已配对蓝牙地址提示（12 位大写十六进制） */
    wchar_t bt_name[128];      /* 蓝牙设备名提示（可空） */
    wchar_t usb_serial[128];   /* 记住的上次 USB 设备序列号提示；不表示已连接 */
    int gain_db10;             /* 本地增益，0.1 dB，-600..140 */
    int gain_ext;              /* 扩展增益范围开关（本地增益的一部分） */
    int monitor_volume;        /* 本机监听音量 0..100 */
} Prefs;

void prefs_defaults(Prefs *p);
/* 清空「记住的」内容：方式回到默认 Wi-Fi，地址/设备提示、增益、监听音量复位；
 * 两个自动开关属于独立设置，保持不动。 */
void prefs_clear_remembered(Prefs *p);

/* 文件为 UTF-16LE 文本（带 BOM）。缺文件/格式坏时输出默认值并返回 0。 */
int prefs_load(const wchar_t *path, Prefs *out);
int prefs_save(const wchar_t *path, const Prefs *p);
/* 纯文本序列化/解析（不触碰文件、网络或任何系统配置）。 */
int prefs_serialize(const Prefs *p, wchar_t *out, int cap);
int prefs_parse(const wchar_t *text, Prefs *out);
/* 默认路径：%LOCALAPPDATA%\MicLink\preferences.txt；测试/截图可用
 * MICLINK_PREFS_PATH 覆盖。 */
void prefs_default_path(wchar_t *out, int cap);

#endif /* MICLINK_PREFS_H */
