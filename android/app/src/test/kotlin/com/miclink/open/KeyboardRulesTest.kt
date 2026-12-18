package com.miclink.open

import com.miclink.open.ui.navigation.tabTransitionEnabled
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.junit.runners.JUnit4

/**
 * 04 Android 键盘规则的可重复单测：
 *  - 方式块方向键按 2×2 固定顺序循环切换（右/下向后，左/前向前）；
 *  - 推流音量滑杆方向键一步一档、PageUp/PageDown 两档，范围夹在 0..9；
 *  - 系统动画时长为 0（关闭动画/减弱动效）时切页不做过渡动画。
 */
@RunWith(JUnit4::class)
class KeyboardRulesTest {

    @Test
    fun modeArrowKeysFollowTheFixedTileOrderAndWrap() {
        assertEquals(ConnectionMode.DIRECT, Preparation.modeAfterArrow(ConnectionMode.WIFI, forward = true))
        assertEquals(ConnectionMode.BLUETOOTH, Preparation.modeAfterArrow(ConnectionMode.DIRECT, forward = true))
        assertEquals(ConnectionMode.USB, Preparation.modeAfterArrow(ConnectionMode.BLUETOOTH, forward = true))
        assertEquals(ConnectionMode.WIFI, Preparation.modeAfterArrow(ConnectionMode.USB, forward = true))
        assertEquals(ConnectionMode.USB, Preparation.modeAfterArrow(ConnectionMode.WIFI, forward = false))
        assertEquals(ConnectionMode.BLUETOOTH, Preparation.modeAfterArrow(ConnectionMode.USB, forward = false))
    }

    @Test
    fun volumeStepperMovesOneStepAndPagesTwoWithinZeroToNine() {
        assertEquals(6, stepVolume(5, 1))
        assertEquals(4, stepVolume(5, -1))
        assertEquals(7, stepVolume(5, 2))
        assertEquals(3, stepVolume(5, -2))
        assertEquals(9, stepVolume(9, 1))
        assertEquals(9, stepVolume(8, 2))
        assertEquals(0, stepVolume(0, -1))
        assertEquals(0, stepVolume(1, -2))
    }

    @Test
    fun tabTransitionIsDisabledWhenSystemAnimatorsAreOff() {
        assertFalse(tabTransitionEnabled(0f))
        assertTrue(tabTransitionEnabled(0.5f))
        assertTrue(tabTransitionEnabled(1f))
    }
}
