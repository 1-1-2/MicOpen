/* Windows worker lifecycle / missing-endpoint checks, no physical microphone. */
#include "../src/monitor.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwchar>

static void test_micro_resample_offline(int *failures) {
    static int16_t ring[65536];
    static int16_t out[960];
    const double pi = 3.14159265358979323846;
    int i;

    if (monitor_resample_step(5760, 5760) != 1.0 ||
        monitor_resample_step(5760 + 480 * 40, 5760) <= 1.0 ||
        monitor_resample_step(5760 + 480 * 40, 5760) > 1.002 ||
        monitor_resample_step(5760 - 480 * 40, 5760) >= 1.0 ||
        monitor_resample_step(5760 - 480 * 40, 5760) < 0.998) {
        puts("FAIL monitor_resample_step direction or bound");
        (*failures)++;
    } else {
        puts("PASS monitor_resample_step bounded and correct direction");
    }

    for (i = 0; i < 65536; i++)
        ring[i] = (int16_t)(10000.0 * sin(2.0 * pi * 440.0 * (double)i / 48000.0));
    {
        unsigned head = 100, tail = 30000;
        double frac = 0.0;
        int got = monitor_resample_pull(ring, 65536, &head, tail, &frac, 1.0, out, 960);
        int exact = got == 960 && head == 100 + 960 && frac == 0.0;
        for (i = 0; exact && i < 960; i++)
            if (out[i] != ring[100 + i]) exact = 0;
        if (!exact) {
            puts("FAIL monitor_resample_pull step=1.0 is not exact sample copy");
            (*failures)++;
        } else
            puts("PASS monitor_resample_pull step=1.0 exact copy");
    }

    /* 模拟 30 秒平滑出队 + 周期性突发喂入：步长在 ±0.2% 内微调，检查波形全程无相位断点 */
    {
        static int16_t stream[30 * 48000];
        unsigned head = 0, tail = 0;
        double frac = 0.0, step = 1.0;
        long long produced = 0, input_fed = 0;
        int max_jump = 0, short_blocks = 0, bad = 0, k;
        for (i = 0; i < 65536; i++) ring[i] = 0;
        /* 预填 120ms */
        for (i = 0; i < 5760; i++) {
            double t = (double)input_fed / 48000.0;
            ring[(tail + (unsigned)i) & 65535] = (int16_t)(10000.0 * sin(2.0 * pi * 440.0 * t));
            input_fed++;
        }
        tail += 5760;
        for (k = 0; k < 30 * 100; k++) {
            int used = (int)(tail - head);
            /* 精确 1.0x 平均速率（每 1.2s 共 57600 样本），但以不等间隔大突发到达：
             * 间隔 160..200ms，单批最多 11000 样本（约 229ms 音频一次到齐） */
            static const int burst_c[7] = {0, 16, 32, 50, 70, 88, 104};
            static const int burst_n[7] = {6000, 8000, 7000, 11000, 9000, 8600, 8000};
            int add = 0, bi;
            for (bi = 0; bi < 7; bi++)
                if (k % 120 == burst_c[bi]) add = burst_n[bi];
            if (add > 0) {
                if ((int)(tail - head) + add < 60000) {
                    for (i = 0; i < add; i++) {
                        double t = (double)input_fed / 48000.0;
                        ring[(tail + (unsigned)i) & 65535] =
                            (int16_t)(10000.0 * sin(2.0 * pi * 440.0 * t));
                        input_fed++;
                    }
                    tail += (unsigned)add;
                }
            }
            used = (int)(tail - head);
            double ts = monitor_resample_step(used, 5760);
            step += (ts - step) * 0.1;
            int got = monitor_resample_pull(ring, 65536, &head, tail, &frac, step,
                                            stream + produced, 480);
            if (got != 480) { short_blocks++; break; }
            produced += got;
        }
        for (k = 1; k < (int)produced; k++) {
            int d = (int)stream[k] - (int)stream[k - 1];
            if (d < 0) d = -d;
            if (d > max_jump) max_jump = d;
        }
        if (produced != 30LL * 48000LL || short_blocks || max_jump >= 610 || max_jump < 200) {
            printf("FAIL micro-resample 30s continuity: produced=%lld short=%d max_jump=%d\n",
                   produced, short_blocks, max_jump);
            bad = 1;
        }
        if (bad) (*failures)++;
        else printf("PASS micro-resample 30s simulated jitter continuity (max adjacent step=%d, 440Hz theoretical~576)\n", max_jump);
    }

    /* 队列不足时不越界读：只产出可用样本数 */
    {
        unsigned head = 500, tail = 505;
        double frac = 0.0;
        int got = monitor_resample_pull(ring, 65536, &head, tail, &frac, 1.0, out, 960);
        if (got != 5 || head != 505) {
            puts("FAIL monitor_resample_pull overran short ring");
            (*failures)++;
        } else
            puts("PASS monitor_resample_pull stops cleanly on short ring");
    }
}
int main() {
    MonitorStatus s;
    MonitorDevice d[128];
    int failures = 0;
    if (!monitor_init())
        return 1;
    monitor_snapshot(&s);
    if (s.wanted || s.active) {
        puts("FAIL monitor must default to off and not play on startup");
        failures++;
    } else
        puts("PASS monitor defaults to off on startup");
    if (s.volume != 70 || s.delay_ms != 100) {
        puts("FAIL default monitor volume/delay");
        failures++;
    }
    test_micro_resample_offline(&failures);
    for (int i = 0; i < 100; i++) {
        monitor_snapshot(&s);
        if (s.ring_available && s.aec_available)
            break;
        Sleep(50);
    }
    if (!s.ring_available || !s.aec_available) {
        puts("FAIL module loading on monitor worker");
        failures++;
    }
    int count = monitor_devices(d, 128);
    printf("Active render endpoints: %d\n", count);
    // Invalid explicit endpoint must never fall back to a loudspeaker.
    monitor_device_select(L"{MicLink-deliberately-absent-test-endpoint}", L"缺失的测试输出");
    monitor_enable(1);
    Sleep(300);
    int16_t silence[960] = {};
    for (int i = 0; i < 60; i++) {
        monitor_feed(silence, 960);
        Sleep(1);
    }
    monitor_snapshot(&s);
    if (s.active) {
        puts("FAIL missing explicit endpoint silently fell back");
        failures++;
    } else
        puts("PASS missing explicit endpoint stays paused");
    if (s.issue != MON_ISSUE_DEVICE_MISSING) {
        puts("FAIL missing explicit endpoint does not report a readable issue state");
        failures++;
    } else
        puts("PASS missing explicit endpoint reports MON_ISSUE_DEVICE_MISSING");
    if (wcscmp(s.selected_id, L"{MicLink-deliberately-absent-test-endpoint}") != 0 ||
        wcscmp(s.selected_name, L"缺失的测试输出") != 0) {
        puts("FAIL selected endpoint id/name not retained for display");
        failures++;
    } else
        puts("PASS selected endpoint id/name retained while unavailable");
    // Monitoring must only copy the received PCM into its own queue; it must
    // never write back into the buffer that is also fed to the virtual mic.
    {
        int16_t probe[960], before[960];
        for (int i = 0; i < 960; ++i) probe[i] = (int16_t)(i * 17 - 8000);
        memcpy(before, probe, sizeof(probe));
        monitor_feed(probe, 960);
        Sleep(20);
        if (memcmp(probe, before, sizeof(probe)) != 0) {
            puts("FAIL monitor_feed modified the input PCM buffer");
            failures++;
        } else
            puts("PASS monitor_feed leaves the virtual-mic input PCM untouched");
    }
    // Volume is clamped to 0..100; values are reflected by snapshot.
    monitor_volume(150);
    monitor_snapshot(&s);
    if (s.volume != 100) { puts("FAIL volume high clamp"); failures++; }
    monitor_volume(-5);
    monitor_snapshot(&s);
    if (s.volume != 0) { puts("FAIL volume low clamp"); failures++; }
    monitor_volume(70);
    monitor_effect(1, 1);
    monitor_delay(170);
    for (int i = 0; i < 3; ++i) monitor_reset();
    Sleep(50);
    monitor_snapshot(&s);
    if (s.delay_ms != 170) { puts("FAIL reset changed AEC delay"); failures++; }
    else puts("PASS reset preserves AEC delay");
    for (int j = 0; j < 20; j++) {
        monitor_volume(j * 5);
        monitor_effect(j % 2, j % 2);
        monitor_delay(10 + j * 10);
        monitor_reset();
    }
    monitor_enable(0);
    Sleep(100);
    monitor_snapshot(&s);
    if (s.active || s.wanted || s.issue != MON_ISSUE_NONE) {
        puts("FAIL disable");
        failures++;
    }
    // Require a real default renderer to exercise playback. Explicitly mark SKIP.
    // Nighttime / silent hosts may set MICLINK_MONITOR_SKIP_LIVE_RENDER=1 to avoid
    // opening any real render endpoint at all.
    if (getenv("MICLINK_MONITOR_SKIP_LIVE_RENDER") &&
        strcmp(getenv("MICLINK_MONITOR_SKIP_LIVE_RENDER"), "1") == 0) {
        puts("SKIP live render playback (MICLINK_MONITOR_SKIP_LIVE_RENDER=1)");
    } else {
        monitor_device(L"");
        monitor_volume(0);
        monitor_enable(1);
        Sleep(1500);
        monitor_snapshot(&s);
        if (s.active) {
            for (int b = 0; b < 100; b++) {
                monitor_effect(b % 3 != 0, b % 2);
                monitor_feed(silence, 960);
                Sleep(20);
            }
            for (int i = 0; i < count && i < 3; i++) {
                monitor_device(d[i].id);
                Sleep(350);
                monitor_feed(silence, 960);
            }
            puts("PASS silent render, effect switching and endpoint selection requests");
        } else
            puts("SKIP physical playback / device hot-switch: no usable render endpoint");
    }
    monitor_enable(0);
    monitor_flush();
    Sleep(50);
    monitor_shutdown();
    printf("RESULT=%s\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
