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
 * 发射态状态容器（纯 JVM，无 Android 服务 / Compose UI）：
 * 会话代次隔离、停止→正在停止→回到准备→立即再次开始、返回核对、运行中音量 / 静音即时推送。
 */
@RunWith(JUnit4::class)
class MainViewModelTransmitTest {

    private fun phase(vm: MainViewModel) =
        Transmit.screen(vm.uiState.transmitInput(nowElapsedMs = 0L))?.phase

    @Test
    fun startRegistersTokenAndIgnoresOldSessionCallbacks() {
        val vm = MainViewModel()
        vm.onStartRequested(2L)
        assertEquals(MicCaptureService.STATE_STARTING, vm.uiState.state)
        assertEquals(TransmitPhase.STARTING, phase(vm))

        // 旧会话代次（1）的状态 / 电平 / 错误都不能写进新会话。
        vm.onServiceState(1L, MicCaptureService.STATE_STREAMING, "旧会话推流")
        vm.onLevel(1L, -3.0f, -1.0f)
        vm.onServiceError(1L, "旧错误")
        assertEquals(TransmitPhase.STARTING, phase(vm))
        assertEquals(LevelMeter.SILENCE_DB, vm.uiState.rmsDb, 0.0f)
        assertNull(vm.uiState.serviceError)

        vm.onServiceState(2L, MicCaptureService.STATE_LISTENING, "Wi-Fi · 等待电脑连接")
        assertEquals(TransmitPhase.WAITING, phase(vm))
        // 等待 / 已连上时没有采集，不接收电平读数。
        vm.onLevel(2L, -20.0f, -10.0f)
        assertEquals(LevelMeter.SILENCE_DB, vm.uiState.rmsDb, 0.0f)

        vm.onServiceState(2L, MicCaptureService.STATE_CONNECTED, "电脑已连上")
        assertEquals(TransmitPhase.CONNECTED, phase(vm))
        vm.onServiceState(2L, MicCaptureService.STATE_STREAMING, "→ 电脑")
        assertEquals(TransmitPhase.SENDING, phase(vm))
        vm.onLevel(2L, -20.0f, -10.0f)
        assertEquals(-20.0f, vm.uiState.rmsDb, 0.0f)
        val screen = Transmit.screen(vm.uiState.transmitInput(0L))!!
        assertEquals("-20.0", screen.collect.valueText)
        assertEquals("-20.0", screen.send.valueText)
    }

    @Test
    fun pcStopStreamingReturnsToConnectedInsteadOfStaleSending() {
        val vm = MainViewModel()
        vm.onStartRequested(3L)
        vm.onServiceState(3L, MicCaptureService.STATE_CONNECTED, "电脑已连上")
        vm.onServiceState(3L, MicCaptureService.STATE_STREAMING, "→ 电脑")
        vm.onLevel(3L, -15.0f, -5.0f)
        assertEquals(TransmitPhase.SENDING, phase(vm))

        // 电脑停止接收但控制连接仍在：必须回到「电脑已连上，还没听到声音」。
        vm.onServiceState(3L, MicCaptureService.STATE_CONNECTED, "电脑已连上")
        assertEquals(TransmitPhase.CONNECTED, phase(vm))
        assertEquals(LevelMeter.SILENCE_DB, vm.uiState.rmsDb, 0.0f)
        assertEquals("—", Transmit.screen(vm.uiState.transmitInput(0L))!!.collect.valueText)
    }

    @Test
    fun volumeAndSendMutePushImmediatelyAndKeepIndependentReadings() {
        val vm = MainViewModel()
        val pushed = mutableListOf<Int>()
        vm.immediateVolumeSink = { pushed.add(it) }
        vm.onStartRequested(4L)
        vm.onServiceState(4L, MicCaptureService.STATE_LISTENING, "等待电脑")

        // 等待中即可预置档位与发送静音，并立即推给服务（发送开始时即按它生效）。
        vm.onVolumeChanged(7)
        assertEquals(7, vm.uiState.volume)
        assertEquals(7, vm.effectiveVolume())
        assertEquals(7, pushed.last())
        vm.onMuteChanged(true)
        assertEquals(7, vm.uiState.volume) // 档位读数保持 7，不被静音改成 0
        assertTrue(vm.uiState.muted)
        assertEquals(0, vm.effectiveVolume())
        assertEquals(0, pushed.last())
        // 静音期间仍可调档位，界面读数同步，实际送出仍为 0。
        vm.onVolumeChanged(3)
        assertEquals(3, vm.uiState.volume)
        assertEquals(0, vm.effectiveVolume())
        assertEquals(0, pushed.last())
        // 取消静音恢复所选档位并立即推送。
        vm.onMuteChanged(false)
        assertEquals(3, vm.effectiveVolume())
        assertEquals(3, pushed.last())
        val screen = Transmit.screen(vm.uiState.transmitInput(0L))!!
        assertEquals("3 档 · −12 dB", screen.volume.label)
        assertEquals("未开启", screen.mute.stateText)
    }

    @Test
    fun stopFlowShowsStoppingUntilTerminalStateThenAllowsImmediateRestart() {
        val vm = MainViewModel()
        vm.onStartRequested(5L)
        vm.onServiceState(5L, MicCaptureService.STATE_STREAMING, "→ 电脑")
        vm.onLevel(5L, -18.0f, -8.0f)
        vm.onMuteChanged(true)
        vm.onVolumeChanged(6)

        // 先确认再停止：确认前仍显示发送，确认后立刻「正在停止…」。
        assertFalse(vm.uiState.stopping)
        vm.requestStopConfirmation()
        assertTrue(vm.uiState.stopConfirmPending)
        assertEquals(TransmitPhase.SENDING, phase(vm))
        assertTrue(vm.beginStopping())
        assertEquals(TransmitPhase.STOPPING, phase(vm))
        assertFalse(vm.uiState.stopConfirmPending)

        // 停止途中迟到的重复「推流中」回调不能把界面打回发送中。
        vm.onServiceState(5L, MicCaptureService.STATE_STREAMING, "重复回调")
        assertEquals(TransmitPhase.STOPPING, phase(vm))

        vm.onServiceState(5L, MicCaptureService.STATE_STOPPED, "用户停止")
        assertEquals(MicCaptureService.STATE_STOPPED, vm.uiState.state)
        assertFalse(vm.uiState.stopping)
        assertNull(phase(vm)) // 回到准备态
        assertEquals("已停止采集", vm.uiState.message)
        assertEquals(LevelMeter.SILENCE_DB, vm.uiState.rmsDb, 0.0f)
        assertFalse(vm.uiState.muted) // 停止后发送静音复位
        assertEquals(6, vm.uiState.volume) // 档位偏好仍保留

        // 立即再次开始：新代次；旧代次的停止 / 错误 / 电平迟到回调都不能交付。
        vm.onStartRequested(6L)
        assertEquals(TransmitPhase.STARTING, phase(vm))
        assertFalse(vm.uiState.muted)
        vm.onServiceState(5L, MicCaptureService.STATE_STOPPED, "迟到的旧停止")
        vm.onServiceState(5L, MicCaptureService.STATE_ERROR, "迟到的旧错误")
        vm.onLevel(5L, -1.0f, -1.0f)
        assertEquals(TransmitPhase.STARTING, phase(vm))
        assertNull(vm.uiState.serviceError)
        assertEquals(LevelMeter.SILENCE_DB, vm.uiState.rmsDb, 0.0f)

        vm.onServiceState(6L, MicCaptureService.STATE_LISTENING, "等待电脑")
        assertEquals(TransmitPhase.WAITING, phase(vm))
    }

    @Test
    fun returningFromBackgroundDoesNotShowStaleSuccess() {
        val vm = MainViewModel()
        vm.onStartRequested(7L)
        vm.onServiceState(7L, MicCaptureService.STATE_STREAMING, "→ 电脑")
        vm.onLevel(7L, -10.0f, -4.0f)
        assertEquals(TransmitPhase.SENDING, phase(vm))

        vm.onServiceRebinding()
        assertTrue(vm.uiState.revalidating)
        assertEquals(TransmitPhase.CHECKING, phase(vm))

        // 后台期间服务已停止并重建为空闲实例：绑定快照是权威的「无会话」。
        vm.onServiceBound(0L, MicCaptureService.STATE_IDLE, "未启动")
        assertFalse(vm.uiState.revalidating)
        assertNull(phase(vm))
        assertEquals(MicCaptureService.STATE_IDLE, vm.uiState.state)
        // 旧会话（代次 7）的迟到成功回调不能复活成功现场。
        vm.onServiceState(7L, MicCaptureService.STATE_STREAMING, "旧成功")
        assertNull(phase(vm))
        vm.onLevel(7L, -8.0f, -2.0f)
        assertEquals(LevelMeter.SILENCE_DB, vm.uiState.rmsDb, 0.0f)
    }

    @Test
    fun bindingToStillRunningServiceAdoptsTruthAfterRecreation() {
        val vm = MainViewModel()
        vm.onServiceBound(7L, MicCaptureService.STATE_STREAMING, "→ 电脑")
        assertEquals(TransmitPhase.SENDING, phase(vm))
        vm.onServiceState(7L, MicCaptureService.STATE_CONNECTED, "电脑已连上")
        assertEquals(TransmitPhase.CONNECTED, phase(vm))
        vm.onServiceState(6L, MicCaptureService.STATE_STREAMING, "旧代次")
        assertEquals(TransmitPhase.CONNECTED, phase(vm))
        // 绑定后被采纳的代次（7）才是当前会话；别的代次（8）也被拒绝。
        vm.onServiceState(8L, MicCaptureService.STATE_ERROR, "别的会话")
        assertEquals(TransmitPhase.CONNECTED, phase(vm))
    }

    @Test
    fun errorScreenKeepsFactAndAllowsRetryOrReturnToPrepare() {
        val vm = MainViewModel()
        vm.onStartRequested(8L)
        vm.onServiceState(8L, MicCaptureService.STATE_STREAMING, "→ 电脑")
        vm.onServiceState(8L, MicCaptureService.STATE_ERROR, "麦克风被其他应用占用")
        assertEquals(TransmitPhase.ERROR, phase(vm))
        val screen = Transmit.screen(vm.uiState.transmitInput(0L))!!
        assertTrue(screen.errorFact!!.contains("麦克风被其他应用占用"))
        assertEquals("重新开始采集", screen.primaryLabel)
        assertTrue(screen.showReturnToPrepare)

        vm.returnToPreparation()
        assertNull(phase(vm))
        vm.onServiceState(8L, MicCaptureService.STATE_STREAMING, "迟到成功")
        assertNull(phase(vm))

        // 重新开始分配新代次，旧会话代次的迟到错误不影响新会话。
        vm.onStartRequested(9L)
        vm.onServiceError(8L, "旧错误")
        assertNull(vm.uiState.serviceError)
        assertEquals(TransmitPhase.STARTING, phase(vm))
    }

    @Test
    fun notificationStopColdStartWaitsForAuthoritativeSessionState() {
        // 通知栏的停止动作与主按钮共用同一确认：冷启动先到，绑定后确认会话仍然存在才弹。
        val staleVm = MainViewModel()
        staleVm.requestStopConfirmation()
        assertFalse(staleVm.uiState.stopConfirmPending)
        staleVm.onServiceBound(0L, MicCaptureService.STATE_IDLE, "未启动")
        assertFalse(staleVm.uiState.stopConfirmPending)

        val liveVm = MainViewModel()
        liveVm.requestStopConfirmation()
        assertFalse(liveVm.uiState.stopConfirmPending)
        liveVm.onServiceBound(12L, MicCaptureService.STATE_STREAMING, "→ 电脑")
        assertTrue(liveVm.uiState.stopConfirmPending)
        // 确认后的停止与主按钮走同一「正在停止… -> 回到准备」路径。
        assertTrue(liveVm.beginStopping())
        assertEquals(TransmitPhase.STOPPING, phase(liveVm))
        liveVm.onServiceState(12L, MicCaptureService.STATE_STOPPED, "用户停止")
        assertNull(phase(liveVm))
        assertEquals("已停止采集", liveVm.uiState.message)
    }

    @Test
    fun unexpectedServiceLossClearsStaleSuccess() {
        val vm = MainViewModel()
        vm.onStartRequested(13L)
        vm.onServiceState(13L, MicCaptureService.STATE_STREAMING, "→ 电脑")
        vm.onLevel(13L, -12.0f, -3.0f)
        vm.onServiceLost()
        assertNull(phase(vm))
        assertFalse(vm.uiState.isRunning)
        assertEquals("采集服务已结束", vm.uiState.message)
        vm.onServiceState(13L, MicCaptureService.STATE_STREAMING, "迟到的成功")
        assertNull(phase(vm))
    }

    @Test
    fun stopRequestIsRejectedWhenNothingIsLive() {
        val vm = MainViewModel()
        vm.requestStopConfirmation()
        assertFalse(vm.uiState.stopConfirmPending)
        assertFalse(vm.beginStopping())
        vm.onStartRequested(14L)
        vm.onServiceState(14L, MicCaptureService.STATE_ERROR, "启动失败")
        vm.requestStopConfirmation()
        assertFalse(vm.uiState.stopConfirmPending)
        assertFalse(vm.beginStopping())
        assertNotNull(vm.uiState.serviceError)
    }
}
