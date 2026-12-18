package com.miclink.open.theme

import android.content.SharedPreferences
import androidx.compose.ui.graphics.Color
import com.miclink.open.AppearanceContent
import com.miclink.open.MainViewModel
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.junit.runners.JUnit4

/**
 * 04 外观（暖纸 / 夜墨 / 跟随系统）的纯 JVM 测试：
 *  - 三种 04 外观的解析与立即生效的颜色；
 *  - 偏好写入后可再次读出（重启保持的存储层证据）；
 *  - 旧版配色 / 动态取色 / AMOLED 仍作为「更多配色」保留，不回归；
 *  - 升级前已保存的旧主题不被悄悄改写。
 */
@RunWith(JUnit4::class)
class ThemeAppearanceTest {

    private val paperBg = Color(0xFFF6F1E7)
    private val paperInk = Color(0xFF1F2A24)
    private val persimmon = Color(0xFFB6522D)
    private val nightBg = Color(0xFF171D19)

    @Test
    fun appearanceOffersWarmPaperNightInkAndSystemWithPaperAsDefault() {
        assertEquals(
            listOf("暖纸", "夜墨", "跟随系统"),
            AppearanceContent.options.map { it.title }
        )
        assertEquals(
            listOf(CalmAppearance.PAPER, CalmAppearance.NIGHT, CalmAppearance.SYSTEM),
            AppearanceContent.options.map { it.appearance }
        )
        assertEquals(CalmAppearance.PAPER, CalmAppearance.DEFAULT)
        assertEquals(CalmAppearance.PAPER, ThemeState().appearance)
        assertTrue(AppearanceContent.options.first { it.appearance == CalmAppearance.PAPER }.description.contains("默认"))
    }

    @Test
    fun paperNightAndSystemResolveToThe04Palette() {
        assertEquals(
            EffectiveTheme(ThemeMode.LIGHT, AppPalette.CALM_PAPER, false),
            ThemeState(appearance = CalmAppearance.PAPER).effective()
        )
        assertEquals(
            EffectiveTheme(ThemeMode.DARK, AppPalette.CALM_PAPER, false),
            ThemeState(appearance = CalmAppearance.NIGHT).effective()
        )
        assertEquals(
            EffectiveTheme(ThemeMode.SYSTEM, AppPalette.CALM_PAPER, false),
            ThemeState(appearance = CalmAppearance.SYSTEM).effective()
        )
        // 「更多配色」沿用旧主题字段：调色板、模式、AMOLED 原样生效。
        val custom = ThemeState(
            mode = ThemeMode.DARK,
            palette = AppPalette.PRESETS[0],
            amoled = true,
            appearance = CalmAppearance.CUSTOM
        )
        assertEquals(
            EffectiveTheme(ThemeMode.DARK, AppPalette.PRESETS[0], true),
            custom.effective()
        )
    }

    @Test
    fun warmPaperAndNightInkUseThe04Colors() {
        val paper = buildColorScheme(ThemeMode.LIGHT, AppPalette.CALM_PAPER, false, isDark = false)
        assertEquals(paperBg, paper.background)
        assertEquals(paperBg, paper.surface)
        assertEquals(paperInk, paper.onBackground)
        assertEquals(persimmon, paper.primary)

        val night = buildColorScheme(ThemeMode.DARK, AppPalette.CALM_PAPER, false, isDark = true)
        assertEquals(nightBg, night.background)
        assertEquals(nightBg, night.surface)
        assertNotEquals(paper.background, night.background)
        // 暖纸不是旧的动态取色蓝。
        val legacy = buildColorScheme(ThemeMode.LIGHT, AppPalette.Dynamic, false, isDark = false)
        assertNotEquals(legacy.primary, paper.primary)

        // 正文对比度仍达 WCAG AA。
        assertTrue(contrastRatio(paper.onBackground, paper.background) >= AA_CONTRAST)
        assertTrue(contrastRatio(night.onBackground, night.background) >= AA_CONTRAST)
    }

    @Test
    fun appearanceChoiceIsPersistedAndReadBack() {
        val prefs = FakeSharedPreferences()
        val store = ThemePrefs(prefs)
        for (appearance in listOf(CalmAppearance.PAPER, CalmAppearance.NIGHT, CalmAppearance.SYSTEM)) {
            store.save(ThemeState(appearance = appearance))
            assertEquals(appearance, ThemePrefs(prefs).load().appearance)
        }
        // 旧版「更多配色」选择也完整保留。
        val custom = ThemeState(
            mode = ThemeMode.DARK,
            palette = AppPalette.PRESETS[1],
            amoled = true,
            appearance = CalmAppearance.CUSTOM
        )
        store.save(custom)
        val loaded = ThemePrefs(prefs).load()
        assertEquals(CalmAppearance.CUSTOM, loaded.appearance)
        assertEquals(ThemeMode.DARK, loaded.mode)
        assertEquals(AppPalette.PRESETS[1], loaded.palette)
        assertTrue(loaded.amoled)
    }

    @Test
    fun freshPrefsDefaultToWarmPaperWhileLegacyPrefsStayCustom() {
        val fresh = ThemePrefs(FakeSharedPreferences()).load()
        assertEquals(CalmAppearance.PAPER, fresh.appearance)
        assertEquals(EffectiveTheme(ThemeMode.LIGHT, AppPalette.CALM_PAPER, false), fresh.effective())

        // 升级前只存了旧主题键：不把用户原来的配色/纯黑悄悄改成暖纸。
        val legacyPrefs = FakeSharedPreferences()
        legacyPrefs.edit()
            .putString("theme_mode", "DARK")
            .putString("theme_palette", "vibrant_coral")
            .putBoolean("theme_amoled", true)
            .apply()
        val migrated = ThemePrefs(legacyPrefs).load()
        assertEquals(CalmAppearance.CUSTOM, migrated.appearance)
        assertEquals(ThemeMode.DARK, migrated.mode)
        assertEquals("vibrant_coral", migrated.palette.id)
        assertTrue(migrated.amoled)
    }

    @Test
    fun switchingAppearanceUpdatesThemeImmediatelyAndLegacyControlsStillWork() {
        val vm = MainViewModel()
        vm.onAppearanceChanged(CalmAppearance.NIGHT)
        assertEquals(CalmAppearance.NIGHT, vm.themeState.appearance)
        assertEquals(ThemeMode.DARK, vm.themeState.mode)
        assertEquals(AppPalette.CALM_PAPER, vm.themeState.palette)

        vm.onAppearanceChanged(CalmAppearance.SYSTEM)
        assertEquals(CalmAppearance.SYSTEM, vm.themeState.appearance)
        assertEquals(ThemeMode.SYSTEM, vm.themeState.mode)

        vm.onAppearanceChanged(CalmAppearance.PAPER)
        assertEquals(CalmAppearance.PAPER, vm.themeState.appearance)
        assertEquals(ThemeMode.LIGHT, vm.themeState.mode)

        // 旧版外观能力仍可用：选预置色板 / 开 AMOLED / 改模式都会进入「更多配色」。
        vm.onThemePaletteChanged(AppPalette.PRESETS[0])
        assertEquals(CalmAppearance.CUSTOM, vm.themeState.appearance)
        assertEquals(AppPalette.PRESETS[0], vm.themeState.palette)
        vm.onThemeAmoledChanged(true)
        assertTrue(vm.themeState.amoled)
        vm.onThemeModeChanged(ThemeMode.DARK)
        assertEquals(ThemeMode.DARK, vm.themeState.mode)
        assertEquals(CalmAppearance.CUSTOM, vm.themeState.appearance)
    }
}

/** 仅测试用的内存 SharedPreferences：验证 ThemePrefs 的读写契约，不依赖 Android 框架。 */
private class FakeSharedPreferences : SharedPreferences {
    private val values = mutableMapOf<String, Any?>()

    override fun getAll(): MutableMap<String, *> = values.toMutableMap()
    override fun getString(key: String?, defValue: String?): String? =
        (values[key] as? String) ?: defValue

    @Suppress("UNCHECKED_CAST")
    override fun getStringSet(key: String?, defValues: MutableSet<String>?): MutableSet<String>? =
        (values[key] as? Set<String>)?.toMutableSet() ?: defValues

    override fun getInt(key: String?, defValue: Int): Int = (values[key] as? Int) ?: defValue
    override fun getLong(key: String?, defValue: Long): Long = (values[key] as? Long) ?: defValue
    override fun getFloat(key: String?, defValue: Float): Float = (values[key] as? Float) ?: defValue
    override fun getBoolean(key: String?, defValue: Boolean): Boolean =
        (values[key] as? Boolean) ?: defValue

    override fun contains(key: String?): Boolean = values.containsKey(key)
    override fun edit(): SharedPreferences.Editor = Editor(values)
    override fun registerOnSharedPreferenceChangeListener(
        listener: SharedPreferences.OnSharedPreferenceChangeListener?
    ) = Unit

    override fun unregisterOnSharedPreferenceChangeListener(
        listener: SharedPreferences.OnSharedPreferenceChangeListener?
    ) = Unit

    private class Editor(private val values: MutableMap<String, Any?>) : SharedPreferences.Editor {
        override fun putString(key: String?, value: String?): SharedPreferences.Editor {
            values[key ?: return this] = value
            return this
        }

        override fun putStringSet(key: String?, value: MutableSet<String>?): SharedPreferences.Editor {
            values[key ?: return this] = value?.toSet()
            return this
        }

        override fun putInt(key: String?, value: Int): SharedPreferences.Editor {
            values[key ?: return this] = value
            return this
        }

        override fun putLong(key: String?, value: Long): SharedPreferences.Editor {
            values[key ?: return this] = value
            return this
        }

        override fun putFloat(key: String?, value: Float): SharedPreferences.Editor {
            values[key ?: return this] = value
            return this
        }

        override fun putBoolean(key: String?, value: Boolean): SharedPreferences.Editor {
            values[key ?: return this] = value
            return this
        }

        override fun remove(key: String?): SharedPreferences.Editor {
            values.remove(key)
            return this
        }

        override fun clear(): SharedPreferences.Editor {
            values.clear()
            return this
        }

        override fun commit(): Boolean = true
        override fun apply() = Unit
    }
}
