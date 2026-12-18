/* ui_voicemeter.c — 04 通道读数平滑与峰值保持（不拥有任何音频事实） */
#include "ui_voicemeter.h"
#include <math.h>

#define PEAK_HOLD_MS 1200
#define PEAK_FALL_DBS 24.0f

static float s_phone_level = 0.0f;
static float s_signal_level = 0.0f;
static float s_phone_db = -96.0f;
static float s_signal_db = -96.0f;
static float s_peak_db = -96.0f;
static DWORD s_peak_until = 0;
static DWORD s_last = 0;
static int   s_state = 0;

int ui_meter_state(void) { return s_state; }
float ui_meter_phone_db(void) { return s_phone_db; }
float ui_meter_signal_db(void) { return s_signal_db; }
float ui_meter_peak_db(void) { return s_peak_db; }
float ui_meter_cur_db(void) { return s_signal_db; }

void ui_meter_reset(void)
{
    s_phone_level = 0.0f;
    s_signal_level = 0.0f;
    s_phone_db = -96.0f;
    s_signal_db = -96.0f;
    s_peak_db = -96.0f;
    s_peak_until = 0;
    s_state = 0;
}

static float level_to_db(float level)
{
    if (level <= 0.0005f) return -96.0f;
    return 20.0f * (float)log10((double)level);
}

void ui_meter_update(const EngineStats *st, int running)
{
    DWORD now = GetTickCount();
    float dt = s_last ? (now - s_last) / 1000.0f : 0.016f;
    int live = running && st && st->state == ST_STREAMING && st->frames > 0;
    if (dt > 0.5f) dt = 0.5f;
    if (dt < 0.0f) dt = 0.0f;
    s_last = now;

    if (live) {
        s_phone_level = st->level_phone;
        s_signal_level = st->level;
    } else {
        float k = (float)pow(0.72, (double)dt);
        s_phone_level *= k;
        s_signal_level *= k;
        if (s_phone_level < 0.0005f) s_phone_level = 0.0f;
        if (s_signal_level < 0.0005f) s_signal_level = 0.0f;
    }
    if (s_phone_level < 0.0f) s_phone_level = 0.0f;
    if (s_phone_level > 1.0f) s_phone_level = 1.0f;
    if (s_signal_level < 0.0f) s_signal_level = 0.0f;
    if (s_signal_level > 1.0f) s_signal_level = 1.0f;

    s_phone_db = level_to_db(s_phone_level);
    s_signal_db = level_to_db(s_signal_level);
    if (s_phone_db < -96.0f) s_phone_db = -96.0f;
    if (s_signal_db < -96.0f) s_signal_db = -96.0f;
    if (s_signal_db > 0.0f) s_signal_db = 0.0f;

    /* 峰值保持 1.2 s，之后按 24 dB/s 回落（展示用，不改引擎数据） */
    if (s_signal_db > s_peak_db) {
        s_peak_db = s_signal_db;
        s_peak_until = now + PEAK_HOLD_MS;
    } else if (now > s_peak_until) {
        s_peak_db -= PEAK_FALL_DBS * dt;
        if (s_peak_db < s_signal_db) s_peak_db = s_signal_db;
        if (s_peak_db < -96.0f) s_peak_db = -96.0f;
    }

    if (!live) s_state = 0;
    else if (s_signal_db >= -0.5f || (s_phone_db > -50.0f && s_phone_db + (float)st->gain_db10 / 10.0f > 0.05f))
        s_state = 2;
    else if (st->silent_frames >= 40) s_state = 0;
    else s_state = 1;
}
