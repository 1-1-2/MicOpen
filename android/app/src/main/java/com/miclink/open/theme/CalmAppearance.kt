package com.miclink.open.theme

/**
 * 04「安静助手」的外观选择：暖纸 / 夜墨 / 跟随系统。
 *
 * [CUSTOM] 不是用户能直接选的主选项，而是「更多配色（沿用旧版外观）」的占位：
 * 选过动态取色、预置色板、旧主题模式或 AMOLED 纯黑时进入这一档，继续按
 * [ThemeState.mode] / [ThemeState.palette] / [ThemeState.amoled] 生效，
 * 让既有外观能力不因 04 的三档主选项而丢失。
 */
enum class CalmAppearance {
    /** 暖纸：米白纸面、墨字、柿子色与苔绿。默认。 */
    PAPER,

    /** 夜墨：深色纸面，晚上看不刺眼。 */
    NIGHT,

    /** 跟随系统：系统浅色时暖纸，系统深色时夜墨。 */
    SYSTEM,

    /** 更多配色：沿用旧版主题字段（模式 / 调色板 / AMOLED）。 */
    CUSTOM;

    companion object {
        val DEFAULT: CalmAppearance = PAPER
    }
}

/** 真正交给 WomicTheme 的一组主题参数（从 [ThemeState] 解析而来）。 */
data class EffectiveTheme(
    val mode: ThemeMode,
    val palette: AppPalette,
    val amoled: Boolean
)
