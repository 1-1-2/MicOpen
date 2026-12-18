package com.miclink.open.theme

import androidx.compose.material3.ColorScheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.ui.graphics.Color

/**
 * 04「安静助手」的暖纸 / 夜墨配色。
 *
 * 直接取 04 的纸、墨、柿子、苔绿与夜墨，而不是让 material-kolor 从种子色重新推导：
 * 04 的纸面是有温度的米白、强调色是柿子色；重新推导会得到另一套蓝灰调，失去 04 的辨识度。
 * 旧的动态取色 / 8 套预置色板 / AMOLED 仍由 [buildColorScheme] 的其它分支提供。
 */
internal object CalmColors {
    val paper = Color(0xFFF6F1E7)
    val paperHigh = Color(0xFFFBF8F1)
    val paperLow = Color(0xFFF9F4EA)
    val paperSunken = Color(0xFFEFE8DA)
    val ink = Color(0xFF1F2A24)
    val ink2 = Color(0xFF55625B)
    val ink3 = Color(0xFF7C877F)
    val persimmon = Color(0xFFB6522D)
    val moss = Color(0xFF3D6B54)
    val line = Color(0xFFDDD2BF)
    val lineStrong = Color(0xFFA79C89)

    val night = Color(0xFF171D19)
    val nightHigh = Color(0xFF1E2621)
    val nightSunken = Color(0xFF111612)
    val nightInk = Color(0xFFE8EDE6)
    val nightInk2 = Color(0xFFB7C2B8)
    val nightInk3 = Color(0xFF8A968C)
    val persimmonNight = Color(0xFFE38B63)
    val mossNight = Color(0xFF86B79A)
    val nightLine = Color(0xFF33403A)
}

/** 04 暖纸（浅色）与夜墨（深色）的完整 ColorScheme。 */
fun calmColorScheme(isDark: Boolean): ColorScheme =
    if (isDark) darkColorScheme().copy(
        primary = CalmColors.persimmonNight,
        onPrimary = Color(0xFF2B1208),
        primaryContainer = Color(0xFF4A2A1C),
        onPrimaryContainer = Color(0xFFFFDCCB),
        secondary = CalmColors.mossNight,
        onSecondary = Color(0xFF10251A),
        secondaryContainer = Color(0xFF24382D),
        onSecondaryContainer = Color(0xFFCDEBD7),
        tertiary = CalmColors.mossNight,
        onTertiary = Color(0xFF10251A),
        tertiaryContainer = Color(0xFF24382D),
        onTertiaryContainer = Color(0xFFCDEBD7),
        background = CalmColors.night,
        onBackground = CalmColors.nightInk,
        surface = CalmColors.night,
        onSurface = CalmColors.nightInk,
        surfaceVariant = CalmColors.nightHigh,
        onSurfaceVariant = CalmColors.nightInk2,
        outline = CalmColors.nightLine,
        outlineVariant = Color(0xFF2A352F),
        surfaceBright = Color(0xFF28322C),
        surfaceDim = CalmColors.night,
        surfaceContainerLowest = CalmColors.nightSunken,
        surfaceContainerLow = Color(0xFF1B221E),
        surfaceContainer = CalmColors.nightHigh,
        surfaceContainerHigh = Color(0xFF232C26),
        surfaceContainerHighest = Color(0xFF2A342D),
        error = Color(0xFFF08A8A),
        onError = Color(0xFF3B0A0A),
        errorContainer = Color(0xFF4A1C1C),
        onErrorContainer = Color(0xFFFFDAD6),
        inverseSurface = CalmColors.nightInk,
        inverseOnSurface = CalmColors.ink,
        inversePrimary = CalmColors.persimmon,
        scrim = Color(0xFF000000)
    ) else lightColorScheme().copy(
        primary = CalmColors.persimmon,
        onPrimary = Color(0xFFFFF9F2),
        primaryContainer = Color(0xFFF4DDD2),
        onPrimaryContainer = Color(0xFF4A1F0F),
        secondary = CalmColors.moss,
        onSecondary = Color(0xFFFFFFFF),
        secondaryContainer = Color(0xFFDDE9DF),
        onSecondaryContainer = Color(0xFF173022),
        tertiary = CalmColors.moss,
        onTertiary = Color(0xFFFFFFFF),
        tertiaryContainer = Color(0xFFDDE9DF),
        onTertiaryContainer = Color(0xFF173022),
        background = CalmColors.paper,
        onBackground = CalmColors.ink,
        surface = CalmColors.paper,
        onSurface = CalmColors.ink,
        surfaceVariant = Color(0xFFEDE5D6),
        onSurfaceVariant = CalmColors.ink2,
        outline = CalmColors.lineStrong,
        outlineVariant = CalmColors.line,
        surfaceBright = CalmColors.paperHigh,
        surfaceDim = Color(0xFFE8E0D0),
        surfaceContainerLowest = Color(0xFFFCFAF4),
        surfaceContainerLow = CalmColors.paperLow,
        surfaceContainer = CalmColors.paper,
        surfaceContainerHigh = Color(0xFFF1EADC),
        surfaceContainerHighest = Color(0xFFEBE3D3),
        error = Color(0xFFB3261E),
        onError = Color(0xFFFFFFFF),
        errorContainer = Color(0xFFF9DEDC),
        onErrorContainer = Color(0xFF410E0B),
        inverseSurface = CalmColors.ink,
        inverseOnSurface = CalmColors.paper,
        inversePrimary = Color(0xFFFFB596),
        scrim = Color(0xFF000000)
    )
