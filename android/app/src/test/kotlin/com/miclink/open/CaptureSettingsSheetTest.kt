package com.miclink.open

import android.Manifest
import android.media.AudioDeviceInfo
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.junit.runners.JUnit4

/**
 * 04 采集设置抽屉的纯 JVM 展示派生测试：
 * 选择 vs 系统实际使用的差异、系统效果四种真实状态、调试音说明、
 * 运行中只读与调整中/停止中锁定，以及真实调整失败时的错误展示。
 */
@RunWith(JUnit4::class)
class CaptureSettingsSheetTest {

    private val builtin = AudioDeviceOption(1, "内置麦克风", AudioDeviceInfo.TYPE_BUILTIN_MIC)
    private val usb = AudioDeviceOption(
        2,
        "USB 音频设备 · USB Audio Device",
        AudioDeviceInfo.TYPE_USB_DEVICE
    )
    private val allEffects = CaptureEffect.entries.associateWith { true }

    private fun input(
        capture: CaptureSettings = CaptureSettings(),
        debugTone: Boolean = false,
        running: Boolean = false,
        streaming: Boolean = false,
        adjusting: Boolean = false,
        stopping: Boolean = false,
        devices: List<AudioDeviceOption> = listOf(builtin, usb),
        unprocessedSupported: Boolean = true,
        effectSupport: Map<CaptureEffect, Boolean> = allEffects,
        confirmedEffects: Set<CaptureEffect> = emptySet(),
        routedDeviceLabel: String? = null,
        selectedDeviceLabel: String? = null,
        controlPortText: String = "8125",
        controlPortDropped: Int = 0,
        negotiatedSampleRate: Int = 0
    ): CaptureSheetInput = CaptureSheetInput(
        capture = capture,
        debugTone = debugTone,
        running = running,
        streaming = streaming,
        adjusting = adjusting,
        stopping = stopping,
        devices = devices,
        unprocessedSupported = unprocessedSupported,
        effectSupport = effectSupport,
        confirmedEffects = confirmedEffects,
        routedDeviceLabel = routedDeviceLabel,
        selectedDeviceLabel = selectedDeviceLabel,
        controlPortText = controlPortText,
        controlPortDropped = controlPortDropped,
        negotiatedSampleRate = negotiatedSampleRate
    )

    private fun CaptureSheetScreen.effect(effect: CaptureEffect): CaptureEffectRow =
        effects.first { it.effect == effect }

    // ------------------------------------------------------------------
    // 抽屉保留现有能力
    // ------------------------------------------------------------------

    @Test
    fun sheetOffersEveryExistingSourceEffectAndStartCondition() {
        val screen = CaptureSheet.screen(input())

        assertEquals("声音怎么采", screen.title)
        // 六档音源一项不少，且未新增不存在的音源。
        assertEquals(
            listOf("默认", "麦克风", "语音识别", "语音通话", "摄像录音", "原始数据"),
            screen.sources.map { it.label }
        )
        assertTrue(screen.sources.all { it.enabled })
        assertEquals(AudioSourceOption.entries.map { it.id }, screen.sources.map { it.id })

        // 只有现有三种系统效果。
        assertEquals(
            listOf(
                CaptureEffect.NOISE_SUPPRESSOR,
                CaptureEffect.ECHO_CANCELER,
                CaptureEffect.GAIN_CONTROL
            ),
            screen.effects.map { it.effect }
        )
        // 输入设备有“跟随系统”和系统枚举到的设备。
        assertEquals(
            listOf(CaptureSettings.MIC_DEVICE_AUTO, builtin.id, usb.id),
            screen.devices.choices.map { it.id }
        )
        // 调试音、控制端口与采样率都在同一张抽屉里。
        assertTrue(screen.debugToneEnabled)
        assertTrue(screen.controlPortEditable)
        assertEquals("8125", screen.controlPortValue)
        assertTrue(screen.sampleRateReadOnly)
        assertEquals("48 kHz（由电脑端协商，默认 48k）", screen.sampleRateValue)
    }

    @Test
    fun unprocessedSourceIsVisibleButDisabledWhenDeviceDoesNotSupportIt() {
        val screen = CaptureSheet.screen(input(unprocessedSupported = false))
        val unprocessed = screen.sources.first { it.id == AudioSourceIds.UNPROCESSED }
        assertFalse(unprocessed.enabled)
        assertTrue(screen.sourceNote!!.contains("原始音源"))
        // 其余五档仍可选择。
        assertTrue(screen.sources.filter { it.id != AudioSourceIds.UNPROCESSED }.all { it.enabled })
    }

    @Test
    fun unsupportedDeviceIsVisibleButDisabled() {
        val submix = AudioDeviceOption(
            9,
            "远程混音",
            AudioDeviceInfo.TYPE_REMOTE_SUBMIX
        )
        val screen = CaptureSheet.screen(input(devices = listOf(builtin, submix)))
        val choice = screen.devices.choices.first { it.id == submix.id }
        assertFalse(choice.enabled)
        assertFalse(choice.available)
        assertNotNull(choice.detail)
        assertTrue(screen.devices.note!!.contains("远程混音"))
    }

    // ------------------------------------------------------------------
    // 输入设备：“选择”与“系统实际使用”分开
    // ------------------------------------------------------------------

    @Test
    fun selectedDeviceThatIsUnpluggedExplainsWhichDeviceTheSystemActuallyUses() {
        val screen = CaptureSheet.screen(
            input(
                capture = CaptureSettings(micDeviceId = 42),
                running = true,
                streaming = true,
                devices = listOf(builtin),
                selectedDeviceLabel = "USB 麦克风",
                routedDeviceLabel = "内置麦克风"
            )
        )
        // “选择”仍是我们选的设备，但明确标注没有接入，不能把它当作生效。
        assertTrue(screen.devices.selectionText.contains("USB 麦克风"))
        assertTrue(screen.devices.selectionText.contains("未接入"))
        // “系统实际使用”来自 routedDevice，而不是偏好值。
        assertEquals("内置麦克风", screen.devices.actualText)
        val note = screen.devices.fallbackNote!!
        assertTrue(note.contains("USB 麦克风"))
        assertTrue(note.contains("没有接入"))
        assertTrue(note.contains("系统沿用了"))
        assertTrue(note.contains("内置麦克风"))
        // 已拔出的设备仍可见，但不能重新选中。
        val missing = screen.devices.choices.first { it.id == 42 }
        assertTrue(missing.selected)
        assertFalse(missing.enabled)
        assertFalse(missing.available)
    }

    @Test
    fun selectedDeviceThatExistsButIsNotUsedSaysSystemDidNotAdoptIt() {
        val screen = CaptureSheet.screen(
            input(
                capture = CaptureSettings(micDeviceId = usb.id),
                running = true,
                streaming = true,
                routedDeviceLabel = "内置麦克风"
            )
        )
        assertEquals(usb.label, screen.devices.selectionText)
        assertEquals("内置麦克风", screen.devices.actualText)
        val note = screen.devices.fallbackNote!!
        assertTrue(note.contains(usb.label))
        assertTrue(note.contains("内置麦克风"))
        assertTrue(note.contains("没有采用所选设备"))
    }

    @Test
    fun actualDeviceIsNeverGuessedBeforeSystemReportsIt() {
        val idle = CaptureSheet.screen(input(capture = CaptureSettings(micDeviceId = usb.id)))
        assertEquals("开始采集后由系统决定", idle.devices.actualText)
        assertNull(idle.devices.fallbackNote)

        val waiting = CaptureSheet.screen(
            input(capture = CaptureSettings(micDeviceId = usb.id), running = true, streaming = false)
        )
        assertEquals("电脑开始接收后由系统决定", waiting.devices.actualText)
        assertNull(waiting.devices.fallbackNote)

        // 推流中服务还没回报路由时，同样不猜，明说系统未回报。
        val unknown = CaptureSheet.screen(
            input(
                capture = CaptureSettings(micDeviceId = usb.id),
                running = true,
                streaming = true,
                routedDeviceLabel = null
            )
        )
        assertEquals("系统未回报实际设备", unknown.devices.actualText)
        assertNull(unknown.devices.fallbackNote)
    }

    @Test
    fun selectedDeviceThatMatchesTheActualRouteHasNoFallbackNote() {
        val screen = CaptureSheet.screen(
            input(
                capture = CaptureSettings(micDeviceId = builtin.id),
                running = true,
                streaming = true,
                routedDeviceLabel = builtin.label
            )
        )
        assertEquals(builtin.label, screen.devices.selectionText)
        assertEquals(builtin.label, screen.devices.actualText)
        assertNull(screen.devices.fallbackNote)
    }

    @Test
    fun disambiguatedDuplicateDeviceLabelStillCountsAsTheSameActualRoute() {
        val first = AudioDeviceOption(1, "内置麦克风（id 1）", AudioDeviceInfo.TYPE_BUILTIN_MIC)
        val second = AudioDeviceOption(2, "内置麦克风（id 2）", AudioDeviceInfo.TYPE_BUILTIN_MIC)
        val screen = CaptureSheet.screen(
            input(
                capture = CaptureSettings(micDeviceId = first.id),
                running = true,
                streaming = true,
                devices = listOf(first, second),
                routedDeviceLabel = "内置麦克风"
            )
        )
        assertEquals("内置麦克风（id 1）", screen.devices.selectionText)
        assertEquals("内置麦克风", screen.devices.actualText)
        assertNull(screen.devices.fallbackNote)
    }

    // ------------------------------------------------------------------
    // 系统效果四态：已选择 / 系统不支持 / 已确认生效 / 系统未确认
    // ------------------------------------------------------------------

    @Test
    fun effectStatesNeverClaimUnconfirmedOrUnsupportedEffectsAreActive() {
        val capture = CaptureSettings(
            noiseSuppressor = true,
            echoCanceler = true,
            gainControl = false
        )
        val screen = CaptureSheet.screen(
            input(
                capture = capture,
                effectSupport = mapOf(
                    CaptureEffect.NOISE_SUPPRESSOR to true,
                    CaptureEffect.ECHO_CANCELER to false,
                    CaptureEffect.GAIN_CONTROL to true
                )
            )
        )
        val ns = screen.effect(CaptureEffect.NOISE_SUPPRESSOR)
        assertEquals(CaptureEffectState.SELECTED_UNCONFIRMED, ns.state)
        assertEquals("已选择 · 系统未确认", ns.statusText)
        assertTrue(ns.checked)
        assertTrue(ns.enabled)

        val aec = screen.effect(CaptureEffect.ECHO_CANCELER)
        assertEquals(CaptureEffectState.UNSUPPORTED, aec.state)
        assertEquals("系统不支持", aec.statusText)
        assertFalse(aec.enabled) // 不支持不能选择

        val agc = screen.effect(CaptureEffect.GAIN_CONTROL)
        assertEquals(CaptureEffectState.OFF, agc.state)
        assertEquals("未选择", agc.statusText)
        assertTrue(agc.enabled)
    }

    @Test
    fun onlyServiceConfirmedEffectsAreShownAsConfirmedActive() {
        val capture = CaptureSettings(noiseSuppressor = true, gainControl = true)
        val screen = CaptureSheet.screen(
            input(
                capture = capture,
                confirmedEffects = setOf(CaptureEffect.NOISE_SUPPRESSOR, CaptureEffect.ECHO_CANCELER)
            )
        )
        val ns = screen.effect(CaptureEffect.NOISE_SUPPRESSOR)
        assertEquals(CaptureEffectState.CONFIRMED, ns.state)
        assertEquals("已确认生效", ns.statusText)

        // 已确认集合里混入未选择的效果，不能把它写成已生效。
        val aec = screen.effect(CaptureEffect.ECHO_CANCELER)
        assertEquals(CaptureEffectState.OFF, aec.state)
        assertEquals("未选择", aec.statusText)

        // 选择了但服务还没确认（例如刚开始采集或正在调整），只能是未确认。
        val agc = screen.effect(CaptureEffect.GAIN_CONTROL)
        assertEquals(CaptureEffectState.SELECTED_UNCONFIRMED, agc.state)
        assertEquals("已选择 · 系统未确认", agc.statusText)
    }

    @Test
    fun unsupportedEffectIsNeverConfirmedEvenIfServiceReportedIt() {
        val screen = CaptureSheet.screen(
            input(
                capture = CaptureSettings(echoCanceler = true),
                effectSupport = mapOf(CaptureEffect.ECHO_CANCELER to false),
                confirmedEffects = setOf(CaptureEffect.ECHO_CANCELER)
            )
        )
        val aec = screen.effect(CaptureEffect.ECHO_CANCELER)
        assertEquals(CaptureEffectState.UNSUPPORTED, aec.state)
        assertEquals("系统不支持", aec.statusText)
        assertFalse(aec.enabled)
    }

    // ------------------------------------------------------------------
    // 调试音：权限、说明、实际输入
    // ------------------------------------------------------------------

    @Test
    fun debugToneExplainsNoMicrophoneAndNoEffectsAndDisablesThoseChoices() {
        val screen = CaptureSheet.screen(
            input(
                capture = CaptureSettings(audioSource = AudioSourceIds.MIC, noiseSuppressor = true),
                debugTone = true,
                running = true,
                streaming = true,
                routedDeviceLabel = "内置麦克风"
            )
        )
        assertEquals("调试音 · 不打开麦克风、不经过系统效果", screen.debugToneBanner)
        assertTrue(screen.debugTone)
        assertTrue(screen.debugToneEnabled)
        assertTrue(screen.debugToneDescription.contains("不需要麦克风权限"))
        // 调试音不打开 AudioRecord，音源 / 输入设备 / 系统效果的选择此时不生效。
        assertTrue(screen.sources.none { it.enabled })
        assertTrue(screen.effects.none { it.enabled })
        assertTrue(screen.devices.choices.none { it.enabled })
        assertEquals("不使用麦克风（调试音）", screen.devices.actualText)
        assertNull(screen.devices.fallbackNote)
        assertTrue(screen.devices.note!!.contains("不使用麦克风输入"))
        // 调试音不使用系统效果，哪怕服务曾报告过确认，也不能写成生效。
        assertEquals(CaptureEffectState.SELECTED_UNCONFIRMED, screen.effect(CaptureEffect.NOISE_SUPPRESSOR).state)
    }

    @Test
    fun debugToneDoesNotRequireMicrophonePermissionToStart() {
        val selection = TransportSelection(ConnectionMode.WIFI)
        val plan = PermissionPlanner.plan(selection, debugTone = true, sdk = 37)
        assertFalse(plan.all.contains(Manifest.permission.RECORD_AUDIO))
        assertFalse(plan.blocking.contains(Manifest.permission.RECORD_AUDIO))

        val granted = setOf(
            Manifest.permission.POST_NOTIFICATIONS,
            LocalNetworkPermission.NAME
        )
        val input = PreparationInput(
            selection = selection,
            debugTone = true,
            sdk = 37,
            conditions = PreparationConditions(wlanEnabled = true),
            granted = granted,
            denied = setOf(Manifest.permission.RECORD_AUDIO)
        )
        assertEquals(StartDecision.Ready, Preparation.decide(input))
        // 准备态摘要也明确写出调试音的来源。
        val sound = Preparation.screen(input).summary.first { it.key == "声音来自" }
        assertEquals("调试音 · 440 Hz", sound.value)
        assertTrue(sound.detail!!.contains("不打开麦克风"))
        assertTrue(sound.detail!!.contains("不经过系统效果"))
    }

    @Test
    fun debugToneWaveformActuallyProducesTheReportedLevel() {
        val tone = ToneGenerator(
            sampleRate = 48000,
            frequencyHz = 440.0,
            amplitude = 0.3
        )
        val pcm = ShortArray(960)
        assertEquals(960, tone.fill(pcm, 960))
        val level = LevelMeter.analyze(pcm, 0, 960)
        // 0.3 幅度正弦的 RMS 约 −20.5 dBFS、峰值约 −10.5 dBFS；不是静音占位值。
        assertTrue(level.rmsDb > -25f)
        assertTrue(level.peakDb > -15f)
        assertTrue(level.rmsLevel > 0f)
    }

    // ------------------------------------------------------------------
    // 运行中只读与调整中 / 停止中锁定
    // ------------------------------------------------------------------

    @Test
    fun runningMakesSampleRateAndControlPortReadOnlyUntilStopped() {
        val prepare = CaptureSheet.screen(input())
        assertTrue(prepare.controlPortEditable)
        assertFalse(prepare.controlPortNote.contains("停止后可改"))
        assertTrue(prepare.sampleRateReadOnly)

        val running = CaptureSheet.screen(input(running = true, streaming = true))
        assertFalse(running.controlPortEditable)
        assertTrue(running.controlPortNote.contains("停止后可改"))
        assertTrue(running.sampleRateReadOnly)
        assertTrue(running.sampleRateNote.contains("停止后可改"))
        // 运行中可改的采集设置仍保持可用。
        assertTrue(running.sources.all { it.enabled })
        assertTrue(running.effects.all { it.enabled })
        assertTrue(running.devices.choices.all { it.enabled })
        assertTrue(running.debugToneEnabled)
    }

    @Test
    fun interruptionIsAnnouncedOnlyWhenSoundIsActuallyBeingCaptured() {
        val streaming = CaptureSheet.screen(input(running = true, streaming = true))
        val notice = streaming.interruptionNotice!!
        assertTrue(notice.contains("声音短暂中断"))
        assertTrue(notice.contains("自动恢复"))

        // 等待电脑 / 已连上时还没有打开麦克风，改设置不会打断任何声音，不假装会中断。
        val waiting = CaptureSheet.screen(input(running = true, streaming = false))
        assertNull(waiting.interruptionNotice)
    }

    @Test
    fun adjustingShowsRealStateAndLocksCaptureChoicesUntilItFinishes() {
        val adjusting = CaptureSheet.screen(
            input(running = true, streaming = true, adjusting = true, routedDeviceLabel = null)
        )
        assertEquals(
            "正在调整采集… 完成后自动回到刚才的状态；这期间电脑听不到声音。",
            adjusting.adjustingNotice
        )
        assertNotNull(adjusting.interruptionNotice)
        assertTrue(adjusting.sources.none { it.enabled })
        assertTrue(adjusting.effects.none { it.enabled })
        assertTrue(adjusting.devices.choices.none { it.enabled })
        assertFalse(adjusting.debugToneEnabled)
        assertFalse(adjusting.controlPortEditable)
        assertEquals("正在调整采集…", adjusting.devices.actualText)
        // 调整结束后回到可改、可确认的状态。
        val recovered = CaptureSheet.screen(input(running = true, streaming = true))
        assertNull(recovered.adjustingNotice)
        assertTrue(recovered.sources.all { it.enabled })
        assertTrue(recovered.debugToneEnabled)
    }

    @Test
    fun stoppingLocksCaptureChoicesAndKeepsStartConditionsReadOnly() {
        val stopping = CaptureSheet.screen(
            input(running = true, streaming = true, stopping = true)
        )
        assertTrue(stopping.sources.none { it.enabled })
        assertTrue(stopping.effects.none { it.enabled })
        assertTrue(stopping.devices.choices.none { it.enabled })
        assertFalse(stopping.debugToneEnabled)
        assertFalse(stopping.controlPortEditable)
        assertNull(stopping.interruptionNotice)
    }

    // ------------------------------------------------------------------
    // 调整成功恢复原状态 / 调整失败显示真实错误
    // ------------------------------------------------------------------

    @Test
    fun adjustmentFinishesBackInSendingWhenTheServiceKeepsStreaming() {
        val adjusting = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_STREAMING,
                mode = ConnectionMode.WIFI,
                adjusting = true,
                rmsDb = -12f,
                peakDb = -4f
            )
        )!!
        assertEquals(TransmitPhase.ADJUSTING, adjusting.phase)
        assertEquals("正在调整采集…", adjusting.title)
        assertEquals("—", adjusting.collect.valueText)
        assertEquals("—", adjusting.send.valueText)
        assertFalse(adjusting.eyebrowState.contains("正在发送"))

        val recovered = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_STREAMING,
                mode = ConnectionMode.WIFI,
                adjusting = false,
                rmsDb = -20f,
                peakDb = -10f
            )
        )!!
        assertEquals(TransmitPhase.SENDING, recovered.phase)
        assertEquals("声音正在送过去。", recovered.title)
        assertEquals("-20.0", recovered.collect.valueText)
        assertEquals("-20.0", recovered.send.valueText)
    }

    @Test
    fun failedAdjustmentShowsTheRealServiceErrorInsteadOfStillSending() {
        val raw = "应用新采集选项时 AudioRecord 重建失败：设备不支持所选输入"
        val screen = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_ERROR,
                mode = ConnectionMode.WIFI,
                adjusting = false,
                errorMessage = raw,
                rmsDb = -15f,
                peakDb = -5f
            )
        )!!
        assertEquals(TransmitPhase.ERROR, screen.phase)
        // 真实的调整失败被归为「麦克风没能重新打开」；主界面说的是人话，
        // 原始技术细节仍在错误分类里，留给「排查」展示。
        val story = Troubleshooting.classify(raw)
        assertEquals(ErrorKind.AUDIO_REBUILD_FAILED, story.kind)
        assertEquals("麦克风没能重新打开。", screen.title)
        assertTrue(screen.errorFact!!.contains("调整采集设置后"))
        assertTrue(screen.errorCauses!!.contains("输入设备"))
        assertTrue(story.technical.contains("AudioRecord 重建失败"))
        assertTrue(story.technical.contains("设备不支持所选输入"))
        assertFalse(screen.errorFact!!.contains("AudioRecord"))
        assertFalse(screen.title.contains("正在发送"))
        assertFalse(screen.eyebrowState.contains("正在发送"))
        assertEquals("—", screen.collect.valueText)
        assertEquals("重新开始采集", screen.primaryLabel)
    }

    @Test
    fun debugToneTimerAndDockNoteSayItIsADebugTone() {
        val screen = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_STREAMING,
                mode = ConnectionMode.WIFI,
                debugTone = true,
                rmsDb = -20.0f,
                peakDb = -10.0f,
                sessionStartElapsedMs = 1000L,
                nowElapsedMs = 72000L
            )
        )!!
        assertEquals("调试音 · 01:11", screen.timerText)
        // 电平仍是真实的采集读数，来自调试音合成。
        assertEquals("-20.0", screen.collect.valueText)
        assertEquals("-20.0", screen.send.valueText)
        assertTrue(screen.dockNote!!.contains("调试音 · 不打开麦克风、不经过系统效果"))
        // 底部计时也标明调试音，且与顶部计时同源。
        assertTrue(screen.dockNote!!.contains("已运行 01:11"))
        assertTrue(screen.dockNote!!.contains("Wi-Fi · 调试音"))
    }
}
