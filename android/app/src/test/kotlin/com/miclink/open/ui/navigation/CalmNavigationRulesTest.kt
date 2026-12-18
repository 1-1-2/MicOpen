package com.miclink.open.ui.navigation

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.junit.runners.JUnit4
import java.io.File

/**
 * 04 普通 Android 界面只能是一张「准备 / 发射」纸页加底部抽屉：
 *  - 不再挂载「连接 / 音源 / 高级」三段顶栏和旧 SourcePage / AdvancedPage；
 *  - 顶栏只保留「外观」「更多」入口；
 *  - 旧页面承载的音源、输入设备、系统效果、调试音、采样率、控制端口和帮助
 *    都必须在 04 抽屉里可达；
 *  - 用户可见文案不出现英文 “Wi-Fi Direct”。
 *
 * 这是源码级规则检查（与 TypographyRulesTest 同一接缝），不依赖 Android 运行时。
 */
@RunWith(JUnit4::class)
class CalmNavigationRulesTest {

    private val mainJava = File("src/main/java")
    private val mainRes = File("src/main/res")

    private fun source(relative: String): String = File(mainJava, relative).readText()

    @Test
    fun ordinaryShellIsSingleCalmPageWithOnlyAppearanceAndMoreEntries() {
        val appNav = source("com/miclink/open/ui/navigation/AppNav.kt")
        val viewModel = source("com/miclink/open/MainViewModel.kt")

        assertFalse(
            "旧三段导航状态机应已删除",
            File(mainJava, "com/miclink/open/ui/navigation/HomeTabs.kt").exists()
        )
        assertFalse(
            "旧音源页应已删除",
            File(mainJava, "com/miclink/open/ui/screen/SourcePage.kt").exists()
        )
        assertFalse(
            "旧高级页应已删除",
            File(mainJava, "com/miclink/open/ui/screen/AdvancedPage.kt").exists()
        )

        for (token in listOf("HomeTabRow", "HomeTab", "SourcePage", "AdvancedPage", "BackHandler")) {
            assertFalse("AppNav 不应再挂载旧三段页/返回逻辑：$token", appNav.contains(token))
        }
        for (token in listOf(
            "homeTab", "homeFocus", "selectTab", "goToTab", "navigateBackFromTab", "consumeHomeFocus"
        )) {
            assertFalse("MainViewModel 不应保留旧三段页状态：$token", viewModel.contains(token))
        }

        assertTrue("应保留「外观」顶栏入口", appNav.contains("Icons.Outlined.Palette"))
        assertTrue("应保留「更多」顶栏入口", appNav.contains("Icons.Outlined.MoreHoriz"))
        assertTrue("主界面应直接挂载唯一的 ConnectPage", appNav.contains("ConnectPage("))
        assertTrue("辅助入口应由底部抽屉宿主承载", appNav.contains("AuxSheetHost("))
        assertTrue("主界面应使用 Scaffold 顶栏 + 单页内容", appNav.contains("Scaffold("))
    }

    @Test
    fun oldCaptureAndAdvancedCapabilitiesAreReachableFromCalmDrawers() {
        val drawer = source("com/miclink/open/ui/screen/CaptureSettingsDrawer.kt")
        for (token in listOf("音源模式", "输入设备", "系统效果", "调试音", "控制端口", "采样率")) {
            assertTrue("采集设置抽屉缺少旧能力：$token", drawer.contains(token))
        }
        val auxHost = source("com/miclink/open/ui/screen/AuxSheetHost.kt")
        for (token in listOf("AppearanceSheetView", "HelpSheetView", "TroubleshootingDrawer", "MoreSheetView")) {
            assertTrue("辅助抽屉宿主缺少入口：$token", auxHost.contains(token))
        }
    }

    @Test
    fun userVisibleKotlinAndResourceStringsNeverSayEnglishWifiDirect() {
        val stringLiteral = Regex("\"[^\"\\n]*Wi-Fi Direct[^\"\\n]*\"")
        val violations = mutableListOf<String>()
        mainJava.walkTopDown()
            .filter { it.isFile && it.extension == "kt" }
            .forEach { file ->
                file.readLines().forEachIndexed { index, line ->
                    if (stringLiteral.containsMatchIn(line)) {
                        violations += "${file.name}:${index + 1}: $line"
                    }
                }
            }
        mainRes.walkTopDown()
            .filter { it.isFile && it.extension == "xml" }
            .forEach { file ->
                if (file.readText().contains("Wi-Fi Direct")) {
                    violations += "${file.name}: 用户可见资源含 Wi-Fi Direct"
                }
            }
        assertTrue("用户可见文案应统一使用「无线直连」：\n${violations.joinToString("\n")}", violations.isEmpty())
    }

    @Test
    fun oldTopTabStringsAreRemovedFromResources() {
        val strings = File(mainRes, "values/strings.xml").readText()
        for (name in listOf("tab_connect", "tab_source", "tab_advanced")) {
            assertFalse("旧顶栏文案应已删除：$name", strings.contains("name=\"$name\""))
        }
    }
}
