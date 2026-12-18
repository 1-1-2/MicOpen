package com.miclink.open

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.junit.runners.JUnit4

/**
 * 运行中修改采集设置的纯 JVM 状态测试：
 * 真正进入约 1.5 秒的调整瞬态、表归零、结束后回原状态、失败保留真实错误，
 * 以及调试音在运行中也能改（服务端会真实重建采集链路）。
 */
@RunWith(JUnit4::class)
class MainViewModelCaptureAdjustTest {

    private fun phase(vm: MainViewModel) =
        Transmit.screen(vm.uiState.transmitInput(nowElapsedMs = 0L))?.phase

    private val scheduled = mutableListOf<() -> Unit>()
    private val scheduler = CaptureAdjustScheduler { _, onElapsed -> scheduled.add(onElapsed) }

    private fun streamingVm(): MainViewModel {
        val vm = MainViewModel(adjustScheduler = scheduler)
        vm.onStartRequested(1L)
        vm.onServiceState(1L, MicCaptureService.STATE_STREAMING, "→ 电脑")
        vm.onLevel(1L, -12.0f, -3.0f)
        return vm
    }

    @Test
    fun changingCaptureSettingWhileStreamingEntersAdjustingAndZeroesBothMeters() {
        val vm = streamingVm()
        assertEquals(TransmitPhase.SENDING, phase(vm))

        vm.onAudioSourceChanged(AudioSourceIds.MIC)
        assertEquals(AudioSourceIds.MIC, vm.uiState.capture.audioSource)
        assertTrue(vm.uiState.adjustingCapture)
        assertEquals(LevelMeter.SILENCE_DB, vm.uiState.rmsDb, 0.0f)
        assertEquals(LevelMeter.SILENCE_DB, vm.uiState.peakDb, 0.0f)
        assertNull(vm.uiState.routedDeviceLabel)

        val screen = Transmit.screen(vm.uiState.transmitInput(0L))!!
        assertEquals(TransmitPhase.ADJUSTING, screen.phase)
        assertEquals("正在调整采集…", screen.title)
        assertEquals("—", screen.collect.valueText)
        assertEquals("—", screen.send.valueText)
        assertFalse(screen.eyebrowState.contains("正在发送"))
    }

    @Test
    fun adjustingFinishesAndReturnsToTheOriginalSendingState() {
        val vm = streamingVm()
        vm.onAudioSourceChanged(AudioSourceIds.MIC)
        assertTrue(vm.uiState.adjustingCapture)
        assertEquals(1, scheduled.size)

        // 约 1.5 秒后由主线程计时回调结束调整，回到原来的推流状态。
        scheduled.single().invoke()
        assertFalse(vm.uiState.adjustingCapture)
        assertEquals(MicCaptureService.STATE_STREAMING, vm.uiState.state)
        assertEquals(TransmitPhase.SENDING, phase(vm))
        assertEquals(AudioSourceIds.MIC, vm.uiState.capture.audioSource)
    }

    @Test
    fun changingDebugToneWhileStreamingIsAllowedAndUsesTheSameAdjustmentState() {
        val vm = streamingVm()
        vm.onDebugToneChanged(true)
        assertTrue(vm.uiState.debugTone)
        assertTrue(vm.uiState.adjustingCapture)
        assertEquals(TransmitPhase.ADJUSTING, phase(vm))
        assertEquals("—", Transmit.screen(vm.uiState.transmitInput(0L))!!.collect.valueText)
    }

    @Test
    fun changingDebugToneBeforeStartDoesNotEnterAdjustment() {
        val vm = MainViewModel(adjustScheduler = scheduler)
        vm.onDebugToneChanged(true)
        assertTrue(vm.uiState.debugTone)
        assertFalse(vm.uiState.adjustingCapture)
        assertTrue(scheduled.isEmpty())
        assertNull(Transmit.screen(vm.uiState.transmitInput(0L)))
    }

    @Test
    fun hiddenCaptureChoicesDoNotPretendToInterruptWhileDebugToneIsOn() {
        val vm = streamingVm()
        vm.onDebugToneChanged(true)
        scheduled.single().invoke()
        assertFalse(vm.uiState.adjustingCapture)
        scheduled.clear()

        vm.onAudioSourceChanged(AudioSourceIds.MIC)
        assertEquals(AudioSourceIds.MIC, vm.uiState.capture.audioSource)
        assertTrue(vm.uiState.debugTone)
        assertFalse(vm.uiState.adjustingCapture)
        assertTrue(scheduled.isEmpty())
        assertEquals(TransmitPhase.SENDING, phase(vm))
    }

    @Test
    fun debugToneChangeIsPushedImmediatelyWhenTheServiceIsAlreadyBound() {
        val vm = streamingVm()
        val pushed = mutableListOf<Boolean>()
        vm.immediateDebugToneSink = { pushed.add(it) }

        vm.onDebugToneChanged(true)
        assertEquals(listOf(true), pushed)
        assertTrue(vm.uiState.debugTone)
        assertTrue(vm.uiState.adjustingCapture)

        // 准备态没有运行中的服务，不向服务推送，只改本地下次启动的偏好。
        val idle = MainViewModel(adjustScheduler = scheduler)
        val idlePushed = mutableListOf<Boolean>()
        idle.immediateDebugToneSink = { idlePushed.add(it) }
        idle.onDebugToneChanged(true)
        assertTrue(idlePushed.isEmpty())
    }

    @Test
    fun captureChoicesAreLockedWhileAdjusting() {
        val vm = streamingVm()
        vm.onAudioSourceChanged(AudioSourceIds.MIC)
        val capture = vm.uiState.capture
        assertTrue(vm.uiState.adjustingCapture)

        vm.onMicDeviceChanged(2)
        vm.onNoiseSuppressorChanged(true)
        vm.onDebugToneChanged(true)

        assertEquals(capture, vm.uiState.capture)
        assertFalse(vm.uiState.debugTone)
    }

    @Test
    fun failedAdjustmentKeepsTheRealServiceErrorInsteadOfClaimingSuccess() {
        val vm = streamingVm()
        vm.onAudioSourceChanged(AudioSourceIds.UNPROCESSED)
        assertTrue(vm.uiState.adjustingCapture)

        vm.onServiceState(
            1L,
            MicCaptureService.STATE_ERROR,
            "应用新采集选项时 AudioRecord 重建失败：设备不支持所选输入"
        )
        assertFalse(vm.uiState.adjustingCapture)
        assertEquals(TransmitPhase.ERROR, phase(vm))
        // 原始服务错误保留在状态里仅供「排查」；主界面显示分类后的人话。
        assertTrue(vm.uiState.serviceError!!.contains("AudioRecord 重建失败"))
        assertEquals(ErrorKind.AUDIO_REBUILD_FAILED, Troubleshooting.classify(vm.uiState.serviceError).kind)
        val screen = Transmit.screen(vm.uiState.transmitInput(0L))!!
        assertEquals("麦克风没能重新打开。", screen.title)
        assertTrue(screen.errorFact!!.contains("调整采集设置后"))
        assertTrue(screen.errorCauses!!.contains("输入设备"))
        assertFalse(screen.errorFact!!.contains("AudioRecord"))
        assertFalse(screen.title.contains("正在发送"))
    }

    @Test
    fun selectedInputDeviceLabelSurvivesUntilAutoOrAnotherDeviceIsChosen() {
        val vm = MainViewModel(adjustScheduler = scheduler)
        vm.onMicDeviceChanged(42, "USB 麦克风")
        assertEquals(42, vm.uiState.capture.micDeviceId)
        assertEquals("USB 麦克风", vm.uiState.selectedMicDeviceLabel)

        // 再次选择同一个 id 时没有传 label：保留已知名字，拔出后仍能说清选了什么。
        vm.onMicDeviceChanged(42)
        assertEquals("USB 麦克风", vm.uiState.selectedMicDeviceLabel)

        vm.onMicDeviceChanged(CaptureSettings.MIC_DEVICE_AUTO)
        assertEquals(CaptureSettings.MIC_DEVICE_AUTO, vm.uiState.capture.micDeviceId)
        assertNull(vm.uiState.selectedMicDeviceLabel)
    }
}
