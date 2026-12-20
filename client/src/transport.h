#ifndef MICLINK_TRANSPORT_H
#define MICLINK_TRANSPORT_H
#include <winsock2.h>
#include "../direct/direct.h"
/* Modes match the UI: LAN (router or phone hotspot), Wi-Fi Direct, RFCOMM, ADB.
 * 4 is the hidden TCP diagnostic mode used by the command-line replay tests. */
#define TRANSPORT_MODE_WIFI            0
#define TRANSPORT_MODE_DIRECT          1
#define TRANSPORT_MODE_BLUETOOTH       2
#define TRANSPORT_MODE_USB             3
#define TRANSPORT_MODE_TCP_DIAGNOSTIC  4
#define TRANSPORT_MODE_DIRECT_JOIN     5  /* formal phone-GO join, bound to the P2P IPv4 */
#define TRANSPORT_MODE_COUNT           6

typedef enum {
    TRANSPORT_MEDIA_UDP = 0,            /* 媒体：独立 UDP 数据报，发往本机媒体端口 */
    TRANSPORT_MEDIA_CONTROL_STREAM = 1  /* 媒体：控制连接内的 200 流式帧 */
} TransportMedia;

/* 显式会话能力说明：一种连接方式的全部协议要求只在连接层映射一次，
 * 音频引擎只按这里的说明办事，不再比较模式编号。 */
typedef struct {
    TransportMedia media;
    int stream_extension;          /* 1 = 101 带流式扩展字节，并要求应答能力位 */
    int echo_bypass;               /* 1 = 启用回执（对账）旁路 socket（media_port+1） */
    int connect_retry_refused;     /* 1 = 连接被拒时连接层约 5 秒有限重试 */
    int connect_cancel_transport;  /* 1 = 连接阶段取消由连接层 transport_cancel() 负责 */
    char media_bind[16];           /* 媒体 socket 本地绑定地址；空 = 所有本地地址 */
    char echo_bind[16];            /* 回执 socket 本地绑定地址；空 = 所有本地地址 */
    char link_label[24];           /* 连接后日志里的链路名称；空 = 不输出专用日志 */
    int refresh_peer_from_socket;  /* 1 = 连接后以套接字实际对端刷新 peer */
} TransportCapabilities;

/* 一次连接选择 = 稳定模式编号 + 该模式的会话能力说明。 */
typedef struct { int mode; TransportCapabilities caps; } TransportChoice;

/* 会话建立的完整结果：连接与本次会话的能力说明一起返回。 */
typedef struct { SOCKET sock; TransportCapabilities caps; } TransportConnection;

typedef struct { wchar_t name[248]; char address[13]; } TransportDevice;
#define TRANSPORT_USB_MAX_DEVICES 16
#define TRANSPORT_USB_SERIAL_MAX  128
/* 一次 USB 探测的只读结果（transport_usb_probe 填写）：
 * adb.exe 是否可用、是否看到未授权设备、已授权设备序列号。 */
typedef struct {
    int adb_available;
    int saw_unauthorized;
    int count;
    char serials[TRANSPORT_USB_MAX_DEVICES][TRANSPORT_USB_SERIAL_MAX];
} TransportUsbProbe;
int transport_paired_devices(TransportDevice *devices, int capacity);
/* 只读探测当前 ADB 设备：不配对、不授权、不修改设备/网络配置。
 * 只操作本适配器自己拉起的 ADB server（沿用 adb_prepare/adb_run 的作业归属），
 * 探测结束后释放它自己的进程。返回 1 表示完成探测（缺少 ADB 时 adb_available=0）。 */
int transport_usb_probe(TransportUsbProbe *out);
/* 纯解析 `adb devices` 输出，不启动进程、不访问设备（测试接缝）。 */
void transport_parse_adb_devices(const char *output, TransportUsbProbe *out);
void transport_set_logger(MicDirectLog logger);
void transport_configure_direct(HWND owner, const MicDirectTheme *theme);
/* Phone-GO WPS PBC pairing through miclink-direct.dll. On success *session is
 * the held WiFiDirectDevice session; release it with transport_direct_wps_close. */
int transport_direct_wps_pair(volatile LONG *cancel, char *remote, int rcap,
                              char *local, int lcap, char *error, int cap, void **session);
void transport_direct_wps_close(void *session);
/* 模式 → 会话能力（连接层的唯一映射）。未知模式返回 0，out 清零。 */
int transport_select(int mode, TransportChoice *out);
/* 正式“手机建组、电脑加入”：把本机 P2P IPv4 同时写入媒体、回执和控制
 * 连接的本地绑定。无效/空地址返回 0；绝不产生空绑定（所有地址）的能力。 */
int transport_select_direct_join(const char *local_ipv4, TransportChoice *out);
/* 建立会话并同时交出连接与能力说明。返回 1 成功 / 0 失败；失败时
 * out->sock 为 INVALID_SOCKET，out->caps 仍填好该模式的能力说明。 */
int transport_connect_session(int mode, const char *endpoint, int port,
                              TransportConnection *out, char *error, int cap);
/* 用已构造好的 choice（含本地绑定能力）建立会话；引擎用它传递 P2P 本地
 * 地址，使控制连接也从该地址发出。模式 5 缺少显式本地地址会明确失败。 */
int transport_connect_choice(const TransportChoice *choice, const char *endpoint,
                             int port, TransportConnection *out, char *error, int cap);
/* 兼容旧调用（ADB 生命周期探针等）：只返回连接，丢弃能力说明。 */
SOCKET transport_connect(int mode, const char *endpoint, int port, char *error, int cap);
void transport_prepare(void);
void transport_cancel(void);
void transport_cleanup(void);
#endif
