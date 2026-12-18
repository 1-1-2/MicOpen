package com.miclink.open.theme

import androidx.compose.material3.Typography
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.LineBreak
import androidx.compose.ui.unit.sp

/**
 * 04 Android 排版层级（产品规范 §字体、色彩、可访问性与响应式）。
 *
 * - 全部使用 Android 系统无衬线字体（[FontFamily.SansSerif]），不内嵌、不联网；
 *   不再使用 Windows 字体或宋体，「声音句」的层级由 28sp 字号、600 字重与留白承担。
 * - 常规四档 12 / 14 / 16 / 20；展示与数据例外为 24（主电平）、28（接力句）。
 * - 字重只有 400（Normal）与 600（SemiBold）；行高按 04 的 1.57 节奏与展示字号各自取值。
 * - 字号全部使用 sp，跟随 Android 系统字号缩放（`fontScale`）。
 */
fun calmTypography(): Typography = Typography(
    displayLarge = calmStyle(28, 37, FontWeight.SemiBold),
    displayMedium = calmStyle(28, 37, FontWeight.SemiBold),
    displaySmall = calmStyle(24, 32, FontWeight.SemiBold),
    headlineLarge = calmStyle(20, 28, FontWeight.SemiBold),
    headlineMedium = calmStyle(20, 28, FontWeight.SemiBold),
    headlineSmall = calmStyle(20, 28, FontWeight.SemiBold),
    titleLarge = calmStyle(20, 28, FontWeight.SemiBold),
    titleMedium = calmStyle(16, 25, FontWeight.SemiBold),
    titleSmall = calmStyle(14, 22, FontWeight.SemiBold),
    bodyLarge = calmStyle(16, 25),
    bodyMedium = calmStyle(14, 22),
    bodySmall = calmStyle(12, 19),
    labelLarge = calmStyle(14, 22, FontWeight.SemiBold),
    labelMedium = calmStyle(12, 19, FontWeight.SemiBold),
    labelSmall = calmStyle(12, 19)
)

private fun calmStyle(
    size: Int,
    lineHeight: Int,
    weight: FontWeight = FontWeight.Normal
): TextStyle = TextStyle(
    fontFamily = FontFamily.SansSerif,
    fontWeight = weight,
    fontSize = size.sp,
    lineHeight = lineHeight.sp,
    letterSpacing = 0.sp,
    // 段落换行：使用高质量、严格断行的段落策略，让放大后的中文长段落保持自然断行。
    lineBreak = LineBreak.Paragraph
)
