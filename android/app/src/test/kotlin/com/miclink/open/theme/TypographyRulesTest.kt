package com.miclink.open.theme

import androidx.compose.material3.Typography
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.LineBreak
import com.miclink.open.ui.component.nightMicLinkTokens
import com.miclink.open.ui.component.paperMicLinkTokens
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.junit.runners.JUnit4
import java.io.File

/**
 * 04 Android 字体/字号/字重与对比度的可重复规则检查。
 *
 * 规则来自 04 产品化决定（spec §字体、色彩、可访问性与响应式）：
 *  - 只用 Android 系统无衬线字体；不内嵌字体、不加载网络字体，不用宋体/等宽字体；
 *  - 字号只允许 12 / 14 / 16 / 20 与 04 展示例外 24（主电平）/ 28（接力句）；
 *  - 字重只用 400 / 600（Compose 的 Normal / SemiBold）；
 *  - 正文、辅助文字、强调文字与焦点边界满足 WCAG 对比度下限。
 */
@RunWith(JUnit4::class)
class TypographyRulesTest {

    private val allowedFontSizes = setOf(12f, 14f, 16f, 20f, 24f, 28f)

    private fun allStyles(typography: Typography): List<Pair<String, TextStyle>> = listOf(
        "displayLarge" to typography.displayLarge,
        "displayMedium" to typography.displayMedium,
        "displaySmall" to typography.displaySmall,
        "headlineLarge" to typography.headlineLarge,
        "headlineMedium" to typography.headlineMedium,
        "headlineSmall" to typography.headlineSmall,
        "titleLarge" to typography.titleLarge,
        "titleMedium" to typography.titleMedium,
        "titleSmall" to typography.titleSmall,
        "bodyLarge" to typography.bodyLarge,
        "bodyMedium" to typography.bodyMedium,
        "bodySmall" to typography.bodySmall,
        "labelLarge" to typography.labelLarge,
        "labelMedium" to typography.labelMedium,
        "labelSmall" to typography.labelSmall
    )

    @Test
    fun typographyUsesSystemSansAllowedSizesAndOnlyNormalOrSemiBold() {
        val typography = calmTypography()
        for ((name, style) in allStyles(typography)) {
            assertEquals("$name 字体必须是系统无衬线", FontFamily.SansSerif, style.fontFamily)
            assertTrue(
                "$name 字号 ${style.fontSize} 不在 12/14/16/20/24/28 中",
                style.fontSize.value in allowedFontSizes
            )
            assertTrue(
                "$name 字重 ${style.fontWeight} 只能是 400/600",
                style.fontWeight == FontWeight.Normal || style.fontWeight == FontWeight.SemiBold
            )
        }
    }

    @Test
    fun calmTypographyUsesParagraphLineBreakForEveryStyle() {
        val typography = calmTypography()
        for ((name, style) in allStyles(typography)) {
            assertEquals("$name 应使用段落换行策略", LineBreak.Paragraph, style.lineBreak)
        }
    }

    @Test
    fun screenSourcesUseOnlySystemSansAllowedFontSizesAndWeights() {
        val sourceRoot = File("src/main/java")
        assertTrue("source root missing: ${sourceRoot.absolutePath}", sourceRoot.isDirectory)
        val ktFiles = sourceRoot.walkTopDown()
            .filter { it.isFile && it.extension == "kt" }
            .toList()
        assertTrue("no Kotlin sources found", ktFiles.size > 20)

        val forbidden = Regex(
            "FontFamily\\.(Serif|Monospace|Cursive)" +
                "|FontWeight\\.(Thin|ExtraLight|Light|Medium|Bold|ExtraBold|Black|W[0-9]+)" +
                "|Font\\s*\\(" +
                "|R\\.font\\." +
                "|fontFamily\\s*=\\s*FontFamily\\s*\\("
        )
        val fontSize = Regex("fontSize\\s*=\\s*([0-9]+(?:\\.[0-9]+)?)\\.sp")
        val violations = mutableListOf<String>()
        for (file in ktFiles) {
            val text = file.readText()
            forbidden.findAll(text).forEach { match ->
                val line = text.substring(0, match.range.first).count { it == '\n' } + 1
                violations += "${file.name}:$line forbidden font token ${match.value}"
            }
            fontSize.findAll(text).forEach { match ->
                val value = match.groupValues[1].toFloat()
                if (value !in allowedFontSizes) {
                    val line = text.substring(0, match.range.first).count { it == '\n' } + 1
                    violations += "${file.name}:$line font size ${value}sp not allowed"
                }
            }
        }
        assertTrue("字体规则违规：\n" + violations.joinToString("\n"), violations.isEmpty())
    }

    @Test
    fun noBundledOrNetworkFontsExist() {
        val resRoot = File("src/main/res")
        val fontFiles = resRoot.walkTopDown()
            .filter { it.isFile && it.extension.lowercase() in setOf("ttf", "otf", "woff", "woff2", "ttc") }
            .map { it.path }
            .toList()
        assertTrue("不允许内嵌字体：$fontFiles", fontFiles.isEmpty())
        val fontDir = File(resRoot, "font")
        assertTrue("不允许 res/font 目录", !fontDir.exists())
        val assets = File("src/main/assets")
        if (assets.exists()) {
            val assetFonts = assets.walkTopDown()
                .filter { it.isFile && it.extension.lowercase() in setOf("ttf", "otf", "woff", "woff2", "ttc") }
                .map { it.path }
                .toList()
            assertTrue("assets 中不允许内嵌字体：$assetFonts", assetFonts.isEmpty())
        }
    }

    @Test
    fun calmPalettesMeetWcagTextAndFocusContrastInBothThemes() {
        for ((themeName, tokens) in listOf(
            "暖纸" to paperMicLinkTokens(),
            "夜墨" to nightMicLinkTokens()
        )) {
            val backgrounds = listOf(
                "bgCard" to tokens.bgCard,
                "bgSunken" to tokens.bgSunken
            )
            for ((bgName, bg) in backgrounds) {
                for ((fgName, fg) in listOf(
                    "text1" to tokens.text1,
                    "text2" to tokens.text2,
                    "text3" to tokens.text3,
                    "accentText" to tokens.accentText,
                    "ok" to tokens.ok,
                    "warn" to tokens.warn,
                    "err" to tokens.err
                )) {
                    val ratio = contrastRatio(fg, bg)
                    assertTrue(
                        "$themeName $fgName on $bgName = %.2f < 4.5".format(ratio),
                        ratio >= 4.5f
                    )
                }
                val focusRatio = contrastRatio(tokens.focus, bg)
                assertTrue(
                    "$themeName focus on $bgName = %.2f < 3.0".format(focusRatio),
                    focusRatio >= 3.0f
                )
            }
            assertTrue(
                "$themeName accentText on accentContainer = %.2f < 4.5"
                    .format(contrastRatio(tokens.accentText, tokens.accentContainer)),
                contrastRatio(tokens.accentText, tokens.accentContainer) >= 4.5f
            )
            assertTrue(
                "$themeName onAccent on accent = %.2f < 4.5"
                    .format(contrastRatio(tokens.onAccent, tokens.accent)),
                contrastRatio(tokens.onAccent, tokens.accent) >= 4.5f
            )
        }
    }
}
