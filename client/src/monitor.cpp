/* MIT. WASAPI worker and narrow optional-DSP host. Never called synchronously
 * by network reception for device operations, loading, allocation or processing. */
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "monitor.h"
#include "../monitor/plugin.h"
#include <algorithm>
#include <atomic>
#include <audioclient.h>
#include <cmath>
#include <cstring>
#include <cwchar>
#include <mmdeviceapi.h>
#include <propsys.h>

namespace {
constexpr int B = 480, Q = 65536, H = 48000;   /* Q 为 2 的幂（约 1.36s 纯 BSS） */
/* Start playback only after PREBUFFER samples (120 ms) have queued; hold the
 * user queue near TARGET_QUEUED via inaudible fractional micro-resampling
 * instead of dropping 10 ms blocks (which cause phase-jump clicks). */
constexpr int PREBUFFER = 5760;
constexpr int TARGET_QUEUED = 5760;
const PROPERTYKEY friendlyName = {
    {0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};
INIT_ONCE once = INIT_ONCE_STATIC_INIT;
CRITICAL_SECTION cs;
HANDLE wake, thread;
std::atomic<bool> quit{false}, want{false};
std::atomic<bool> initFailed{false};
std::atomic<int> vol{70}, fx{0}, choice{0}, delayMs{100}, generation{0}, clearEpoch{0};
/* 单生产者（monitor_feed）单消费者（worker）无锁环：qTail 只由生产者写，
 * qHead 只由 worker 写；不再用 TryEnterCriticalSection 失败就丢整帧。 */
std::atomic<unsigned> qHead{0}, qTail{0}, overflowDrops{0};
std::atomic<unsigned> resetSeq[2]{};
int16_t queue[Q];
wchar_t requested[MON_DEVICE_ID] = {};
wchar_t requestedName[MON_DEVICE_NAME] = {};
MonitorStatus state = {};
bool ready = false;
BOOL CALLBACK initialize(PINIT_ONCE, void *, void **) {
    InitializeCriticalSection(&cs);
    wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    ready = wake != nullptr;
    return ready;
}
void message(const wchar_t *s) {
    EnterCriticalSection(&cs);
    lstrcpynW(state.message, s, 256);
    LeaveCriticalSection(&cs);
}
void set_issue(int issue, const wchar_t *s) {
    EnterCriticalSection(&cs);
    state.issue = issue;
    lstrcpynW(state.message, s ? s : L"", 256);
    LeaveCriticalSection(&cs);
}
struct Plugin {
    HMODULE lib = nullptr;
    const MlDsp *api = nullptr;
    void *ctx = nullptr;
    bool load(const wchar_t *name) {
        wchar_t path[32768];
        DWORD n = GetModuleFileNameW(nullptr, path, 32768);
        if (!n || n >= 32768)
            return false;
        wchar_t *end = wcsrchr(path, L'\\');
        if (!end)
            return false;
        if ((end - path) + 1 + wcslen(name) >= 32768)
            return false;
        wcscpy(end + 1, name);
        lib = LoadLibraryExW(path, nullptr,
                             LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!lib)
            return false;
        auto entry = reinterpret_cast<MlDspEntry>(GetProcAddress(lib, "miclink_dsp_v1"));
        if (entry)
            api = entry(ML_DSP_ABI);
        if (!api || api->abi != ML_DSP_ABI || api->size < sizeof(MlDsp) || !api->create ||
            !api->destroy || !api->reset || !api->process || !api->status)
            return false;
        ctx = api->create();
        return ctx != nullptr;
    }
    void reset() {
        if (ctx)
            api->reset(ctx);
    }
    ~Plugin() {
        if (ctx)
            api->destroy(ctx);
        if (lib)
            FreeLibrary(lib);
    }
};
struct Output {
    IMMDevice *device = nullptr;
    IAudioClient *client = nullptr;
    IAudioRenderClient *render = nullptr;
    UINT32 size = 0;
    int stage = 0; /* 失败阶段：1 端点不存在；2 初始化/打开失败 */
    wchar_t id[MON_DEVICE_ID] = {}, name[MON_DEVICE_NAME] = {};
    void close() {
        if (client)
            client->Stop();
        if (render)
            render->Release();
        if (client)
            client->Release();
        if (device)
            device->Release();
        render = nullptr;
        client = nullptr;
        device = nullptr;
    }
    ~Output() {
        close();
    }
    HRESULT open(IMMDeviceEnumerator *enumerator, const wchar_t *selected) {
        stage = 0;
        HRESULT hr = selected[0] ? enumerator->GetDevice(selected, &device)
                                 : enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
        if (FAILED(hr)) {
            stage = selected[0] || hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND) ? 1 : 2;
            return hr;
        }
        LPWSTR did = nullptr;
        if (SUCCEEDED(device->GetId(&did))) {
            lstrcpynW(id, did, MON_DEVICE_ID);
            CoTaskMemFree(did);
        }
        IPropertyStore *store = nullptr;
        if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &store))) {
            PROPVARIANT v;
            PropVariantInit(&v);
            if (SUCCEEDED(store->GetValue(friendlyName, &v)) && v.vt == VT_LPWSTR)
                lstrcpynW(name, v.pwszVal, MON_DEVICE_NAME);
            PropVariantClear(&v);
            store->Release();
        }
        hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void **)&client);
        if (FAILED(hr)) {
            stage = 2;
            return hr;
        }
        WAVEFORMATEX format = {WAVE_FORMAT_PCM, 1, 48000, 96000, 2, 16, 0};
        hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                                    AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                                600000, 0, &format, nullptr);
        if (FAILED(hr)) {
            stage = 2;
            return hr;
        }
        hr = client->GetBufferSize(&size);
        if (FAILED(hr)) {
            stage = 2;
            return hr;
        }
        hr = client->GetService(__uuidof(IAudioRenderClient), (void **)&render);
        if (FAILED(hr)) {
            stage = 2;
            return hr;
        }
        hr = client->Start();
        if (FAILED(hr)) stage = 2;
        return hr;
    }
};
int16_t clip(float x) {
    return (int16_t)(x >= 0 ? std::min(32767.f, x) + .5f : std::max(-32768.f, x) - .5f);
}
DWORD WINAPI worker(void *) {
    HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IMMDeviceEnumerator *enumerator = nullptr;
    HRESULT hr = FAILED(com)
                     ? com
                     : CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                        __uuidof(IMMDeviceEnumerator), (void **)&enumerator);
    if (FAILED(hr)) {
        set_issue(MON_ISSUE_INIT_FAILED, L"无法初始化系统播放设备枚举");
        return 1;
    }
    Plugin plugins[2];
    bool available[2] = {plugins[0].load(L"miclink-ringout.dll"),
                         plugins[1].load(L"miclink-speex.dll")};
    EnterCriticalSection(&cs);
    state.ring_available = available[0];
    state.aec_available = available[1];
    LeaveCriticalSection(&cs);
    Output slots[2];
    Output *output = nullptr;
    int seen = -1, epoch = -1, fadeIn = 0;
    bool primed = false;
    double frac = 0.0, step = 1.0;
    int16_t lastIn = 0;
    unsigned seenReset[2] = {resetSeq[0].load(), resetSeq[1].load()};
    DWORD poll = 0, retry = 0;
    int16_t history[H] = {}, in[B], reference[B], processed[2][B];
    int histAt = 0;
    float weights[3] = {1, 0, 0}, volume = .7f;
    auto reset = [&]() {
        memset(history, 0, sizeof(history));
        histAt = 0;
        for (auto &p : plugins)
            p.reset();
    };
    auto outage = [&](int issue, const wchar_t *msg) {
        EnterCriticalSection(&cs);
        state.issue = issue;
        state.active = 0;
        state.device[0] = 0;
        lstrcpynW(state.message, msg ? msg : L"", 256);
        LeaveCriticalSection(&cs);
    };
    while (!quit.load()) {
        WaitForSingleObject(wake, 5);
        int gen = generation.load(), ep = clearEpoch.load();
        DWORD now = GetTickCount();
        wchar_t selected[MON_DEVICE_ID];
        EnterCriticalSection(&cs);
        lstrcpynW(selected, requested, MON_DEVICE_ID);
        LeaveCriticalSection(&cs);
        bool replace = gen != seen;
        if (output && !selected[0] && now - poll >= 1000) {
            poll = now;
            IMMDevice *d = nullptr;
            LPWSTR id = nullptr;
            if (SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &d))) {
                if (SUCCEEDED(d->GetId(&id))) {
                    replace = replace || wcscmp(id, output->id) != 0;
                    CoTaskMemFree(id);
                }
                d->Release();
            } else {
                if (output)
                    output->close();
                output = nullptr;
                outage(MON_ISSUE_NO_DEVICE, L"系统默认输出不可用，监听已暂停");
            }
        }
        // DSP learning resets never stop the output device or discard its queue.
        for (int p = 0; p < 2; ++p) {
            unsigned revision = resetSeq[p].load();
            if (revision != seenReset[p]) {
                seenReset[p] = revision;
                plugins[p].reset();
                if (p == 0) {
                    EnterCriticalSection(&cs);
                    state.filters = available[0] ? plugins[0].api->status(plugins[0].ctx) : 0;
                    LeaveCriticalSection(&cs);
                }
            }
        }
        if (!want.load()) {
            if (output)
                output->close();
            output = nullptr;
            qHead.store(qTail.load(), std::memory_order_release);
            EnterCriticalSection(&cs);
            state.active = 0;
            state.issue = MON_ISSUE_NONE;
            state.device[0] = 0;
            state.message[0] = 0;
            LeaveCriticalSection(&cs);
            seen = -1;
            primed = false;
            frac = 0.0;
            step = 1.0;
            continue;
        }
        if (replace || (!output && now - retry >= 1000)) {
            retry = now;
            seen = gen;
            Output *next = output == &slots[0] ? &slots[1] : &slots[0];
            next->close();
            hr = next->open(enumerator, selected);
            if (SUCCEEDED(hr)) {
                if (output)
                    output->close();
                output = next;
                fadeIn = 0;
                reset();
                primed = false;
                frac = 0.0;
                step = 1.0;
                qHead.store(qTail.load(), std::memory_order_release);
                EnterCriticalSection(&cs);
                lstrcpynW(state.device, output->name, MON_DEVICE_NAME);
                state.issue = MON_ISSUE_NONE;
                LeaveCriticalSection(&cs);
                message(L"监听就绪；设备切换已生效");
            } else {
                int issue = next->stage == 1
                                ? (selected[0] ? MON_ISSUE_DEVICE_MISSING : MON_ISSUE_NO_DEVICE)
                                : MON_ISSUE_INIT_FAILED;
                next->close();
                if (output)
                    output->close();
                output = nullptr;
                primed = false;
                wchar_t msg[256];
                swprintf(msg, 256, L"输出不可用 (0x%08lX)，监听暂停并重试；不会回退到其他扬声器",
                         (unsigned long)hr);
                outage(issue, msg);
            }
        }
        if (ep != epoch) {
            epoch = ep;
            reset();
            primed = false;
            frac = 0.0;
            step = 1.0;
            qHead.store(qTail.load(), std::memory_order_release);
            if (output) {
                output->client->Stop();
                output->client->Reset();
                output->client->Start();
                fadeIn = 0;
            }
        }
        EnterCriticalSection(&cs);
        state.active = output != nullptr;
        state.dropped_frames += overflowDrops.exchange(0, std::memory_order_relaxed);
        LeaveCriticalSection(&cs);
        if (!output)
            continue;
        UINT32 padding = 0;
        hr = output->client->GetCurrentPadding(&padding);
        if (FAILED(hr)) {
            if (output)
                output->close();
            output = nullptr;
            primed = false;
            outage(MON_ISSUE_DEVICE_LOST, L"播放设备已断开，监听暂停并重试");
            continue;
        }
        if (padding + B > output->size)
            continue;
        unsigned head = qHead.load(std::memory_order_relaxed);
        unsigned tail = qTail.load(std::memory_order_acquire);
        int used = (int)(tail - head);
        if (!primed) {
            if (used < PREBUFFER) {
                continue;
            }
            primed = true;
            frac = 0.0;
            step = 1.0;
            fadeIn = 0;
        }
        if (used < B) {
            /* 队列被更长断流抽干：5ms 淡出到静音并重新预缓冲，避免 WASAPI
             * 空转或硬跳到 0 产生咔哒；本块仍写给 WASAPI 保持设备连续运行。 */
            for (int i = 0; i < B; i++) {
                float t = (float)(i + 1) / 240.0f;
                if (t > 1.0f) t = 1.0f;
                in[i] = (int16_t)((float)lastIn * (1.0f - t));
            }
            qHead.store(tail, std::memory_order_release);
            primed = false;
            frac = 0.0;
            step = 1.0;
        } else {
            double targetStep = monitor_resample_step(used, TARGET_QUEUED);
            step += (targetStep - step) * 0.1;   /* 每 10ms 块平滑靠拢，不突变音高 */
            int got = monitor_resample_pull(queue, Q, &head, tail, &frac, step, in, B);
            qHead.store(head, std::memory_order_release);
            if (got < B) {
                int16_t base = got > 0 ? in[got - 1] : lastIn;
                for (int i = got; i < B; i++) {
                    float t = (float)(i - got + 1) / 240.0f;
                    if (t > 1.0f) t = 1.0f;
                    in[i] = (int16_t)((float)base * (1.0f - t));
                }
                primed = false;
                fadeIn = 0;
            }
        }
        int lag = std::max(B, delayMs.load() * 48);
        for (int i = 0; i < B; i++)
            reference[i] = history[(histAt + H - lag + i) % H];
        for (int p = 0; p < 2; p++)
            if (available[p])
                plugins[p].api->process(plugins[p].ctx, in, reference, processed[p]);
        int selectedModule = choice.load();
        int target = fx.load() && available[selectedModule] ? selectedModule + 1 : 0;
        if (fx.load() && !available[selectedModule])
            message(L"所选模块缺失或初始化失败，当前为原声旁路");
        BYTE *bytes = nullptr;
        hr = output->render->GetBuffer(B, &bytes);
        if (FAILED(hr)) {
            if (output)
                output->close();
            output = nullptr;
            primed = false;
            outage(MON_ISSUE_DEVICE_LOST, L"播放缓冲不可用，监听暂停并重试");
            continue;
        }
        auto dst = reinterpret_cast<int16_t *>(bytes);
        for (int i = 0; i < B; i++) {
            for (int j = 0; j < 3; j++)
                weights[j] += (float(j == target) - weights[j]) / 960.f; // ~20 ms, 90% in 46 ms
            volume += (vol.load() / 100.f - volume) / 480.f;
            float y = in[i] * weights[0];
            for (int p = 0; p < 2; p++)
                if (available[p])
                    y += processed[p][i] * weights[p + 1];
            float gain = std::min(1.f, fadeIn / 960.f) * volume;
            if (fadeIn < 960)
                ++fadeIn;
            dst[i] = clip(y * gain);
            history[histAt] = dst[i];
            histAt = (histAt + 1) % H;
        }
        hr = output->render->ReleaseBuffer(B, 0);
        if (FAILED(hr)) {
            if (output)
                output->close();
            output = nullptr;
            primed = false;
            outage(MON_ISSUE_DEVICE_LOST, L"提交播放数据失败，监听暂停并重试");
        }
        EnterCriticalSection(&cs);
        state.filters = available[0] ? plugins[0].api->status(plugins[0].ctx) : 0;
        state.switching = weights[target] < .999f;
        LeaveCriticalSection(&cs);
        lastIn = in[B - 1];
    }
    if (output)
        output->close();
    enumerator->Release();
    if (SUCCEEDED(com))
        CoUninitialize();
    return 0;
}
} // namespace
extern "C" {
double monitor_resample_step(int queued_samples, int target_samples) {
    double err_ms, adj;
    if (target_samples <= 0)
        return 1.0;
    err_ms = (double)(queued_samples - target_samples) / 48.0;
    if (err_ms > -15.0 && err_ms < 15.0)
        return 1.0;                     /* 死区内严格 1:1，稳态无音高偏移 */
    adj = (err_ms > 0 ? (err_ms - 15.0) : (err_ms + 15.0)) / 100.0 * 0.001;
    if (adj > 0.002) adj = 0.002;
    if (adj < -0.002) adj = -0.002;
    return 1.0 + adj;
}
int monitor_resample_pull(const int16_t *ring, int ring_cap, unsigned *head_io,
                          unsigned tail, double *frac_io, double step,
                          int16_t *out, int n) {
    if (!ring || !head_io || !frac_io || !out || n <= 0 || ring_cap <= 0 ||
        (ring_cap & (ring_cap - 1)) != 0 || step <= 0.0)
        return 0;
    unsigned head = *head_io;
    double frac = *frac_io;
    if (frac < 0.0 || frac >= 1.0)
        frac = 0.0;
    int done = 0;
    for (int i = 0; i < n; i++) {
        unsigned avail = tail - head;
        if (avail < 1)
            break;
        int16_t s0 = ring[head & (unsigned)(ring_cap - 1)];
        int16_t s1 = avail >= 2 ? ring[(head + 1u) & (unsigned)(ring_cap - 1)] : s0;
        float y = (float)s0 + ((float)s1 - (float)s0) * (float)frac;
        int iv = (int)(y >= 0 ? y + 0.5f : y - 0.5f);
        if (iv > 32767) iv = 32767;
        if (iv < -32768) iv = -32768;
        out[i] = (int16_t)iv;
        frac += step;
        int adv = (int)frac;          /* frac ∈ [0,1)，step ≈ 1 → adv 为 0/1/2 */
        frac -= (double)adv;
        head += (unsigned)adv;
        done++;
    }
    *head_io = head;
    *frac_io = frac;
    return done;
}
int monitor_init(void) {
    if (!InitOnceExecuteOnce(&once, initialize, nullptr, nullptr)) {
        initFailed = true;
        return 0;
    }
    if (!thread) {
        quit = false;
        initFailed = false;
        thread = CreateThread(nullptr, 0, worker, nullptr, 0, nullptr);
        if (!thread) initFailed = true;
    }
    return thread != nullptr;
}
void monitor_shutdown(void) {
    if (thread) {
        quit = true;
        SetEvent(wake);
        WaitForSingleObject(thread, INFINITE);
        CloseHandle(thread);
        thread = nullptr;
    }
    if (wake) {
        CloseHandle(wake);
        wake = nullptr;
    }
}
int monitor_enable(int on) {
    if (!monitor_init())
        return 0;
    want = on != 0;
    ++generation;
    SetEvent(wake);
    return 1;
}
void monitor_feed(const int16_t *pcm, int n) {
    if (!ready || !thread || !want.load() || !pcm || n <= 0)
        return;
    if (n > Q) {
        pcm += n - Q;
        n = Q;
    }
    unsigned tail = qTail.load(std::memory_order_relaxed);
    unsigned head = qHead.load(std::memory_order_acquire);
    if (tail - head + (unsigned)n > (unsigned)(Q - 2048)) {
        /* 约 1.36s 缓冲都已满（输出端已卡死秒级）：不覆盖未读数据、不抢锁丢块，
         * 只计一次溢出供状态栏显示，正常链路（上游已平滑）永远到不了这里。 */
        overflowDrops.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    for (int i = 0; i < n; i++)
        queue[(tail + (unsigned)i) & (Q - 1)] = pcm[i];
    qTail.store(tail + (unsigned)n, std::memory_order_release);
    SetEvent(wake);
}
void monitor_flush(void) {
    if (!ready)
        return;
    ++clearEpoch;   /* 由 worker 执行 qHead 归位与设备 Reset，保持 qHead 单写者 */
    if (wake)
        SetEvent(wake);
}
void monitor_device(const wchar_t *id) {
    monitor_device_select(id, L"");
}
void monitor_device_select(const wchar_t *id, const wchar_t *name) {
    if (!monitor_init())
        return;
    EnterCriticalSection(&cs);
    lstrcpynW(requested, id ? id : L"", MON_DEVICE_ID);
    lstrcpynW(requestedName, (id && id[0] && name) ? name : L"", MON_DEVICE_NAME);
    LeaveCriticalSection(&cs);
    ++generation;
    SetEvent(wake);
}
void monitor_volume(int percent) {
    vol = std::max(0, std::min(100, percent));
}
void monitor_effect(int enabled, int module) {
    choice = module == 1 ? 1 : 0;
    fx = enabled != 0;
}
void monitor_delay(int ms) {
    int value = std::max(10, std::min(400, ms));
    if (delayMs.exchange(value) != value) {
        ++resetSeq[1]; // the old AEC filter was fitted to a different reference delay
        if (wake) SetEvent(wake);
    }
}
void monitor_reset(void) {
    ++resetSeq[choice.load() == 1 ? 1 : 0];
    if (wake) SetEvent(wake);
}
void monitor_snapshot(MonitorStatus *out) {
    memset(out, 0, sizeof(*out));
    if (ready) {
        EnterCriticalSection(&cs);
        *out = state;
        lstrcpynW(out->selected_id, requested, MON_DEVICE_ID);
        lstrcpynW(out->selected_name, requestedName, MON_DEVICE_NAME);
        LeaveCriticalSection(&cs);
    }
    out->wanted = want;
    out->volume = vol;
    out->suppression = fx;
    out->module = choice;
    out->delay_ms = delayMs;
    if (initFailed.load())
        out->issue = MON_ISSUE_INIT_FAILED;
}
int monitor_devices(MonitorDevice *out, int cap) {
    HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IMMDeviceEnumerator *e = nullptr;
    IMMDeviceCollection *c = nullptr;
    int n = 0;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                   __uuidof(IMMDeviceEnumerator), (void **)&e)) &&
        SUCCEEDED(e->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &c))) {
        UINT count = 0;
        c->GetCount(&count);
        for (UINT i = 0; i < count && n < cap; i++) {
            IMMDevice *d = nullptr;
            if (FAILED(c->Item(i, &d)))
                continue;
            LPWSTR id = nullptr;
            if (SUCCEEDED(d->GetId(&id)) && wcslen(id) < MON_DEVICE_ID) {
                lstrcpynW(out[n].id, id, MON_DEVICE_ID);
                lstrcpynW(out[n].name, L"播放设备", MON_DEVICE_NAME);
                IPropertyStore *p = nullptr;
                if (SUCCEEDED(d->OpenPropertyStore(STGM_READ, &p))) {
                    PROPVARIANT v;
                    PropVariantInit(&v);
                    if (SUCCEEDED(p->GetValue(friendlyName, &v)) && v.vt == VT_LPWSTR)
                        lstrcpynW(out[n].name, v.pwszVal, MON_DEVICE_NAME);
                    PropVariantClear(&v);
                    p->Release();
                }
                n++;
            }
            CoTaskMemFree(id);
            d->Release();
        }
    }
    if (c)
        c->Release();
    if (e)
        e->Release();
    if (SUCCEEDED(co))
        CoUninitialize();
    return n;
}
}
