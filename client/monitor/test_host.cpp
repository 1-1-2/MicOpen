/* Windows worker lifecycle / missing-endpoint checks, no physical microphone. */
#include "../src/monitor.h"
#include <cstdio>
#include <cstring>
#include <cwchar>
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
    monitor_enable(0);
    monitor_flush();
    Sleep(50);
    monitor_shutdown();
    printf("RESULT=%s\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
