package com.miclink.open

import java.util.Locale
import kotlin.math.roundToLong

/**
 * 04 发射态的音度换算（纯函数，便于 JVM 单测）。
 *
 * 两个刻度只有一份定义：
 *  - 电平：−60…0 dBFS 线性映射到 0..1，采集表与发送表共用（[meterFraction]）；
 *  - 推流音量：协议档位 0–9，0 档不发送，5 档原样（0 dB），每档 ±6 dB。
 *
 * [LevelHistory.gainDb] 是既有波形链路的同一语义；本对象供发射态读数与文案使用。
 */
object AudioScale {

    /** 两条电平表共用的动态范围下限（dBFS）。 */
    const val FLOOR_DB: Double = -60.0

    /** 两条电平表共用的满量程上限（dBFS）。 */
    const val CEILING_DB: Double = 0.0

    /** 推流音量档位范围：0 档不发送，9 档 +24 dB。 */
    const val VOLUME_MIN: Int = 0
    const val VOLUME_MAX: Int = 9
    const val VOLUME_UNITY: Int = 5
    const val VOLUME_STEP_DB: Int = 6

    /** 档位 -> 增益 dB；0 档不发送返回 null（不是 0 dB）。 */
    fun volumeGainDb(volume: Int): Double? {
        if (volume <= VOLUME_MIN) return null
        return (volume.coerceAtMost(VOLUME_MAX) - VOLUME_UNITY) * VOLUME_STEP_DB.toDouble()
    }

    /** 档位 -> 界面读数，如「5 档 · 原样」「7 档 · +12 dB」「0 档 · 不发送」。 */
    fun volumeLabel(volume: Int): String {
        val v = volume.coerceIn(VOLUME_MIN, VOLUME_MAX)
        return when {
            v == 0 -> "0 档 · 不发送"
            v == VOLUME_UNITY -> "5 档 · 原样"
            v < VOLUME_UNITY -> "$v 档 · −${(VOLUME_UNITY - v) * VOLUME_STEP_DB} dB"
            else -> "$v 档 · +${(v - VOLUME_UNITY) * VOLUME_STEP_DB} dB"
        }
    }

    /**
     * 发送电平 = 采集电平 + 档位增益（钳制在 0 dBFS）；发送静音或 0 档返回 null。
     * 只做算术，不抹掉静音哨兵：是否「无信号」由 [hasSignal] 判断。
     */
    fun sendDb(collectDb: Double, volume: Int, sendMuted: Boolean): Double? {
        if (sendMuted) return null
        val gain = volumeGainDb(volume) ?: return null
        return (collectDb + gain).coerceAtMost(CEILING_DB)
    }

    /** 推流增益后是否超过 0 dBFS（发送表仍钳在 0，但标记「削波」）。 */
    fun isClipping(collectDb: Double, volume: Int, sendMuted: Boolean): Boolean {
        if (sendMuted) return false
        val gain = volumeGainDb(volume) ?: return false
        return collectDb + gain > CEILING_DB
    }

    /** dBFS -> 0..1（−60 以下为 0，0 dBFS 为 1）；null / NaN 视为 0。 */
    fun meterFraction(db: Double?): Float {
        if (db == null || db.isNaN()) return 0.0f
        val clamped = ((db - FLOOR_DB) / (CEILING_DB - FLOOR_DB)).coerceIn(0.0, 1.0)
        return clamped.toFloat()
    }

    /** 有可显示的信号：严格高于刻度下限（−60 dBFS 本身属于「无信号」）。 */
    fun hasSignal(db: Double): Boolean = !db.isNaN() && db > FLOOR_DB

    /** dBFS 读数：一位小数，不使用负零。 */
    fun formatDb(db: Double): String {
        val rounded = (db * 10.0).roundToLong() / 10.0
        val normalized = if (rounded == 0.0) 0.0 else rounded
        return String.format(Locale.US, "%.1f", normalized)
    }

    /** 实际送给协议的音量：发送静音时 0，否则为所选档位（收敛到 0..9）。 */
    fun effectiveVolume(volume: Int, sendMuted: Boolean): Int {
        if (sendMuted) return 0
        return volume.coerceIn(VOLUME_MIN, VOLUME_MAX)
    }
}
