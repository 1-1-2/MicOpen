package com.miclink.open

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.junit.runners.JUnit4

/**
 * 04 无线直连正式路径的纯 JVM 行为测试：手机建组方向、组名/口令交接卡、
 * 系统未提供口令时的事实/指引/再读取入口、电脑加入后的诚实接力句。
 *
 * 只通过公开展示派生（[Transmit.screen]、[Preparation.screen]）与主界面状态容器观察；
 * 不触达 Compose 或 Android 系统服务。
 */
@RunWith(JUnit4::class)
class DirectHandoffTest {

    private fun directWaiting(group: DirectGroupCredential?) = Transmit.screen(
        TransmitInput(
            state = MicCaptureService.STATE_LISTENING,
            mode = ConnectionMode.DIRECT,
            directGroup = group
        )
    )!!

    // ------------------------------------------------------------------
    // 普通界面只有手机建组方向
    // ------------------------------------------------------------------

    @Test
    fun normalInterfaceOnlyOffersPhoneGroupDirection() {
        val vm = MainViewModel()
        vm.onTransportModeChanged(ConnectionMode.WIFI)
        vm.onTransportModeChanged(ConnectionMode.DIRECT)

        val selection = vm.uiState.selection!!
        assertEquals(ConnectionMode.DIRECT, selection.mode)
        assertTrue("普通界面选择无线直连时固定为手机建组", selection.directPhoneGo)

        val screen = Preparation.screen(
            vm.uiState.preparationInput(37).copy(
                conditions = PreparationConditions(wlanEnabled = true)
            )
        )
        assertEquals("手机建组，电脑加入", screen.methodTitle)
        val visibleCopy = buildList {
            add(screen.heading)
            screen.methodTitle?.let(::add)
            screen.description?.let(::add)
            screen.note?.let(::add)
            screen.checks.forEach { check ->
                add(check.label)
                add(check.stateText)
                check.blockingReason?.let(::add)
            }
            screen.memoryHint?.let(::add)
        }
        assertTrue(visibleCopy.any { it.contains("手机建组") })
        assertTrue(
            "普通界面不应出现旧的手机加入电脑组入口",
            visibleCopy.none { it.contains("手机加入电脑组") || it.contains("电脑建组") || it.contains("切换为") }
        )

        // 切到别的方式再切回无线直连，方向仍然只能是手机建组。
        vm.onTransportModeChanged(ConnectionMode.USB)
        vm.onTransportModeChanged(ConnectionMode.DIRECT)
        assertTrue(vm.uiState.selection!!.directPhoneGo)
        assertTrue(vm.uiState.directPhoneGo)
    }

    // ------------------------------------------------------------------
    // 交接卡：组名、口令与复制入口
    // ------------------------------------------------------------------

    @Test
    fun handoffShowsRealGroupNamePassphraseAndCopyEntryWhileWaitingForComputer() {
        val credential = DirectGroupCredential(
            networkName = "MicLink-Quiet-5",
            passphrase = "linen-8426",
            bandHint = "手机当前 Wi-Fi 在 2.4GHz"
        )
        val screen = directWaiting(credential)
        assertEquals(TransmitPhase.WAITING, screen.phase)
        assertNull(screen.wifiAddress)

        val handoff = screen.directHandoff
        assertNotNull(handoff)
        assertEquals("MicLink-Quiet-5", handoff!!.groupName)
        assertEquals("linen-8426", handoff.passphrase)
        assertNull(handoff.missing)
        assertEquals("复制组名与口令", handoff.copyLabel)
        assertTrue(handoff.passphraseFoot!!.contains("停止采集后失效"))
        assertTrue(handoff.intro.contains("无线直连"))
        assertTrue(handoff.footNote.contains("无线网卡"))
        assertEquals(credential.bandHint, handoff.bandHint)

        // 等待时的接力下一步：电脑用手机建组的组名和口令加入。
        val next = screen.nextText
        assertTrue(next.contains("无线直连"))
        assertTrue(next.contains("组名"))
        assertTrue(next.contains("口令"))
    }

    @Test
    fun missingPassphraseShowsFactSettingsGuidanceAndRereadNeverAnEmptyPassword() {
        val credential = DirectGroupCredential(
            networkName = "MicLink-Quiet-5",
            passphrase = null,
            bandHint = "手机当前 Wi-Fi 在 2.4GHz"
        )
        val handoff = directWaiting(credential).directHandoff!!
        assertEquals("MicLink-Quiet-5", handoff.groupName)
        assertNull("缺失口令时不得出现空口令", handoff.passphrase)
        assertNull("缺失口令时没有可复制的组名与口令", handoff.copyLabel)
        val missing = handoff.missing!!
        assertEquals("系统未提供口令", missing.fact)
        assertTrue(missing.guidance.contains("设置"))
        assertTrue(missing.guidance.contains("WLAN"))
        assertTrue(missing.guidance.contains("无线直连"))
        assertEquals("再读取一次", missing.rereadLabel)
        assertEquals(credential.bandHint, handoff.bandHint)

        // 空白口令同样按缺失处理，不当作真实口令展示。
        for (blank in listOf("", "   ", "\t")) {
            val blankHandoff = directWaiting(credential.copy(passphrase = blank)).directHandoff!!
            assertNull(blankHandoff.passphrase)
            assertNotNull(blankHandoff.missing)
            assertNull(blankHandoff.copyLabel)
        }

        // 缺失时接力下一步改说填组名、按下面说明到系统设置找口令，不再让电脑填不存在的口令。
        val next = directWaiting(credential).nextText
        assertTrue(next.contains("组名"))
        assertTrue(next.contains("系统设置"))
    }

    @Test
    fun handoffCarriesTheActualBandHintAndFallbackAdvice() {
        val warning = "当前组跟随手机 Wi-Fi（5GHz）；如果电脑网卡只支持 2.4GHz，请先把手机改连 2.4GHz 网络后重新开始采集。"
        val credential = DirectGroupCredential("MicLink-Quiet-5", "linen-8426", warning)
        val handoff = directWaiting(credential).directHandoff!!
        assertEquals(warning, handoff.bandHint)
        assertTrue(handoff.bandHint.contains("5GHz"))
        assertTrue(handoff.bandHint.contains("2.4GHz"))
        assertTrue(handoff.bandHint.contains("重新开始采集"))

        val noPassphrase = directWaiting(credential.copy(passphrase = null)).directHandoff!!
        assertEquals(warning, noPassphrase.bandHint)

        val positive = directWaiting(
            credential.copy(bandHint = "已确认在 2.4GHz 建组，电脑用 2.4GHz 无线网卡即可。")
        ).directHandoff!!
        assertTrue(positive.bandHint.contains("已确认在 2.4GHz"))
        assertFalse(positive.bandHint.contains("5GHz"))
    }

    @Test
    fun handoffOnlyAppearsWhileWaitingOnThePhoneGroupPath() {
        val credential = DirectGroupCredential("MicLink-Quiet-5", "linen-8426", "2.4GHz")

        // 口令仍在有限读取窗口内：不显示空口令，也不说“系统未提供”。
        val pending = directWaiting(group = null)
        assertNull(pending.directHandoff)
        assertTrue(pending.nextText.contains("读取"))
        assertFalse(pending.nextText.contains("系统未提供口令"))

        val starting = Transmit.screen(
            TransmitInput(state = MicCaptureService.STATE_STARTING, mode = ConnectionMode.DIRECT)
        )!!
        assertNull(starting.directHandoff)

        // 电脑已加入 / 开始发送后不再占着交接卡；接力句仍先停在“还没听到声音”。
        val connected = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_CONNECTED,
                mode = ConnectionMode.DIRECT,
                directGroup = credential
            )
        )!!
        assertEquals(TransmitPhase.CONNECTED, connected.phase)
        assertEquals("电脑连上了，还没听到声音。", connected.title)
        assertEquals("电脑已连上", connected.eyebrowState)
        assertFalse(connected.title.contains("正在发送"))
        assertFalse(connected.nextText.contains("正在发送"))
        assertNull(connected.directHandoff)

        val sending = Transmit.screen(
            TransmitInput(state = MicCaptureService.STATE_STREAMING, mode = ConnectionMode.DIRECT)
        )!!
        assertEquals(TransmitPhase.SENDING, sending.phase)
        assertEquals("正在发送", sending.eyebrowState)
        assertNull(sending.directHandoff)

        val wifi = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_LISTENING,
                mode = ConnectionMode.WIFI,
                directGroup = credential
            )
        )!!
        assertNull(wifi.directHandoff)
    }

    @Test
    fun mainUiStateForwardsTheGroupCredentialIntoTheTransmitDisplay() {
        val credential = DirectGroupCredential("MicLink-Quiet-5", "linen-8426", "2.4GHz")
        val state = MainUiState(
            state = MicCaptureService.STATE_LISTENING,
            selection = TransportSelection(ConnectionMode.DIRECT, directPhoneGo = true),
            directGroup = credential
        )
        val input = state.transmitInput(nowElapsedMs = 0L)
        assertEquals(credential, input.directGroup)
        val handoff = Transmit.screen(input)!!.directHandoff!!
        assertEquals("MicLink-Quiet-5", handoff.groupName)
        assertEquals("linen-8426", handoff.passphrase)
    }
}
