/* Independent monitor branch; all device and DSP ownership stays on its worker. */
#ifndef MICLINK_MONITOR_H
#define MICLINK_MONITOR_H
#include <stdint.h>
#include <windows.h>
#ifdef __cplusplus
extern "C" {
#endif
#define MON_DEVICE_ID 512
#define MON_DEVICE_NAME 192
typedef struct {
    wchar_t id[MON_DEVICE_ID], name[MON_DEVICE_NAME];
} MonitorDevice;
/* 监听输出问题分类（可读原因与下一步由 ui_model 派生，不把 HRESULT 当主文案）。 */
typedef enum {
    MON_ISSUE_NONE = 0,
    MON_ISSUE_NO_DEVICE,       /* 系统没有可用的播放设备 */
    MON_ISSUE_DEVICE_MISSING,  /* 指定的输出设备不存在/失效；不换其他设备 */
    MON_ISSUE_DEVICE_LOST,     /* 播放中的端点/缓冲失效，监听暂停并重试 */
    MON_ISSUE_INIT_FAILED      /* 枚举/初始化/打开播放失败 */
} MonitorIssue;
typedef struct {
    int wanted, active, volume, suppression, module, delay_ms;
    int ring_available, aec_available, filters, switching;
    int issue;                      /* MonitorIssue */
    unsigned dropped_frames;
    wchar_t device[MON_DEVICE_NAME], message[256];
    wchar_t selected_id[MON_DEVICE_ID], selected_name[MON_DEVICE_NAME];
} MonitorStatus;
int monitor_init(void);
void monitor_shutdown(void);
int monitor_enable(int on);
void monitor_feed(const int16_t *pcm, int samples);
void monitor_flush(void);
void monitor_device(const wchar_t *id); /* empty: follow default eConsole endpoint */
void monitor_device_select(const wchar_t *id, const wchar_t *name); /* id 空 = 跟随默认 */
int monitor_devices(MonitorDevice *out, int cap);
void monitor_volume(int percent);
void monitor_effect(int enabled, int module); /* 0 Ring Out; 1 SpeexDSP AEC */
void monitor_delay(int ms);                   /* playback-to-return delay, 10..400 ms */
void monitor_reset(void);
void monitor_snapshot(MonitorStatus *out);
/* 微重采样纯接缝（monitor.cpp 实现，test_host 无硬件确定性验证）：
 * monitor_resample_step 根据队列水位给出 ∈ [0.998, 1.002] 的平滑读写步长；
 * monitor_resample_pull 从 2 的幂环形缓冲按分数游标线性插值读出最多 n 个样本，
 * 返回实际产出数（队列不足时不越界读，也不硬跳样本）。 */
double monitor_resample_step(int queued_samples, int target_samples);
int monitor_resample_pull(const int16_t *ring, int ring_cap, unsigned *head_io,
                          unsigned tail, double *frac_io, double step,
                          int16_t *out, int n);
void monitor_show(HWND owner);
void monitor_theme_changed(void);
int monitor_handle_message(MSG *msg);
#ifdef __cplusplus
}
#endif
#endif
