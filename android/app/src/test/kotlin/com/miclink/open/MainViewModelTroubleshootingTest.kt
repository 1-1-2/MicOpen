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
 * 「排查」日志的暂停 / 冻结快照 / 复制 / 清空与复制反馈（纯 JVM，主线程状态容器）：
 * 暂停时展示与复制都用冻结快照，后台继续记录；系统剪贴板拒绝时不假装成功；
 * 清空会连对应快照一起清掉；错误码进日志，错误解除后恢复正常状态。
 */
@RunWith(JUnit4::class)
class MainViewModelTroubleshootingTest {

    private fun fixture(): Pair<MainViewModel, EventLog> {
        val log = EventLog(clock = { 0L })
        return MainViewModel(log = log) to log
    }

    private fun MainViewModel.syncLog() {
        pollStats(null)
    }

    private fun MainViewModel.sheet(): TroubleshootingScreen = TroubleshootingSheet.screen(
        TroubleshootingInput(
            liveLog = uiState.eventLog,
            paused = uiState.logPaused,
            frozenLog = uiState.frozenLog,
            errorMessage = uiState.serviceError,
            copyFeedback = uiState.logCopyFeedback
        )
    )

    @Test
    fun pauseFreezesTheVisibleAndCopyableSnapshotWhileBackgroundLoggingContinues() {
        val (vm, log) = fixture()
        log.append("INFO", "test", "第一条")
        log.append("INFO", "test", "第二条")
        vm.syncLog()
        assertFalse(vm.uiState.logPaused)
        assertEquals(2, vm.uiState.eventLog.count)

        vm.toggleLogPause()
        assertTrue(vm.uiState.logPaused)
        val frozen = vm.uiState.frozenLog!!
        assertEquals(2, frozen.count)
        assertTrue(vm.uiState.eventLog.text.contains("第二条"))

        // 暂停后后台仍继续记录实时快照；展示 / 复制用的冻结快照不变。
        log.append("ERROR", "test", "暂停后发生的事件")
        vm.syncLog()
        assertEquals(3, vm.uiState.eventLog.count)
        assertTrue(vm.uiState.eventLog.text.contains("暂停后发生的事件"))
        assertEquals(frozen, vm.uiState.frozenLog)
        val pausedSheet = vm.sheet()
        assertEquals(2, pausedSheet.count)
        assertFalse(pausedSheet.lines.any { it.contains("暂停后发生的事件") })
        assertTrue(pausedSheet.pauseLabel == "继续更新")

        // 继续更新：回到实时快照，包含暂停期间记录的事件且最新在上。
        vm.toggleLogPause()
        assertFalse(vm.uiState.logPaused)
        assertNull(vm.uiState.frozenLog)
        val resumed = vm.sheet()
        assertEquals(3, resumed.count)
        assertTrue(resumed.lines.first().contains("暂停后发生的事件"))
    }

    @Test
    fun copyActiveSnapshotWritesTheLatestLogAndShowsSuccess() {
        val (vm, log) = fixture()
        log.append("INFO", "test", "第一条")
        log.append("WARN", "test", "第二条")
        var writtenLabel: String? = null
        var writtenText: String? = null
        vm.clipboardWriter = ClipboardWriter { label, text ->
            writtenLabel = label
            writtenText = text
            true
        }
        val feedback = vm.copyLogSnapshot()
        assertTrue(feedback.success)
        assertEquals("已复制 2 条记录。", feedback.message)
        assertEquals(feedback, vm.uiState.logCopyFeedback)
        assertEquals(log.snapshot().text, writtenText)
        assertTrue(writtenText!!.contains("第一条"))
        assertTrue(writtenText!!.contains("第二条"))
        assertTrue(writtenLabel!!.isNotBlank())
        assertEquals(feedback, vm.sheet().copyFeedback)
    }

    @Test
    fun copyWhilePausedUsesTheFrozenSnapshotEvenAfterNewLogsArrive() {
        val (vm, log) = fixture()
        log.append("INFO", "test", "暂停前的一")
        log.append("INFO", "test", "暂停前的二")
        vm.syncLog()
        vm.toggleLogPause()
        log.append("ERROR", "test", "暂停后新增")
        vm.syncLog()
        var writtenText: String? = null
        vm.clipboardWriter = ClipboardWriter { _, text -> writtenText = text; true }
        val feedback = vm.copyLogSnapshot()
        assertTrue(feedback.success)
        assertEquals("已复制暂停时的 2 条记录。", feedback.message)
        assertEquals(vm.uiState.frozenLog!!.text, writtenText)
        assertFalse(writtenText!!.contains("暂停后新增"))
        assertEquals("已复制暂停时的 2 条记录。", vm.sheet().copyFeedback!!.message)
    }

    @Test
    fun clipboardRefusalOrFailureReportsVisibleFailureAndNeverClaimsCopied() {
        val (vm, log) = fixture()
        log.append("INFO", "test", "一条记录")
        // 系统剪贴板拒绝写入。
        var calls = 0
        vm.clipboardWriter = ClipboardWriter { _, _ -> calls++; false }
        val refused = vm.copyLogSnapshot()
        assertFalse(refused.success)
        assertTrue(refused.message.contains("没有成功"))
        assertFalse(refused.message.contains("已复制"))
        assertEquals(1, calls)
        assertEquals(refused, vm.uiState.logCopyFeedback)
        assertEquals(refused, vm.sheet().copyFeedback)

        // 剪贴板调用抛错同样如实报失败，不崩溃也不假装成功。
        vm.clipboardWriter = ClipboardWriter { _, _ -> throw IllegalStateException("clipboard denied") }
        val thrown = vm.copyLogSnapshot()
        assertFalse(thrown.success)
        assertTrue(thrown.message.contains("没有成功"))
        assertFalse(thrown.message.contains("已复制"))
        assertEquals(thrown, vm.uiState.logCopyFeedback)

        // 没有可用的剪贴板通道。
        vm.clipboardWriter = null
        val missing = vm.copyLogSnapshot()
        assertFalse(missing.success)
        assertTrue(missing.message.contains("没有成功"))
        assertFalse(missing.message.contains("已复制"))
    }

    @Test
    fun copyWithEmptySnapshotDoesNotTouchClipboardAndIsHonest() {
        val (vm, _) = fixture()
        var calls = 0
        vm.clipboardWriter = ClipboardWriter { _, _ -> calls++; true }
        val feedback = vm.copyLogSnapshot()
        assertFalse(feedback.success)
        assertTrue(feedback.message.contains("还没有记录"))
        assertFalse(feedback.message.contains("已复制"))
        assertEquals(0, calls)
        assertEquals(feedback, vm.uiState.logCopyFeedback)
    }

    @Test
    fun clearWhilePausedClearsTheLiveLogAndTheFrozenSnapshotTogether() {
        val (vm, log) = fixture()
        log.append("INFO", "test", "第一条")
        log.append("INFO", "test", "第二条")
        vm.syncLog()
        vm.toggleLogPause()
        vm.clipboardWriter = ClipboardWriter { _, _ -> true }
        vm.copyLogSnapshot()
        assertNotNull(vm.uiState.logCopyFeedback)

        vm.clearEventLog()
        assertEquals(0, log.snapshot().count)
        assertEquals(0, vm.uiState.eventLog.count)
        assertEquals(log.snapshot(), vm.uiState.eventLog)
        assertEquals(0, vm.uiState.frozenLog!!.count)
        assertTrue(vm.uiState.logPaused)
        assertNull(vm.uiState.logCopyFeedback)
        val cleared = vm.sheet()
        assertEquals(0, cleared.count)
        assertTrue(cleared.lines.isEmpty())
        assertFalse(cleared.canCopy)

        // 仍处于暂停：新事件进实时快照，但冻结快照保持已清空。
        log.append("INFO", "test", "清空后的新事件")
        vm.syncLog()
        assertEquals(1, vm.uiState.eventLog.count)
        assertEquals(0, vm.uiState.frozenLog!!.count)
        assertEquals(0, vm.sheet().count)
        val emptyCopy = vm.copyLogSnapshot()
        assertFalse(emptyCopy.success)
        assertTrue(emptyCopy.message.contains("还没有记录"))

        // 继续更新后才看到清空之后的新事件。
        vm.toggleLogPause()
        assertEquals(1, vm.sheet().count)
        assertTrue(vm.sheet().lines.first().contains("清空后的新事件"))
    }

    @Test
    fun clearWhileActiveEmptiesTheLogAndNewEventsStillAppear() {
        val (vm, log) = fixture()
        log.append("INFO", "test", "旧的")
        vm.syncLog()
        vm.clearEventLog()
        assertEquals(0, vm.uiState.eventLog.count)
        assertNull(vm.uiState.frozenLog)
        assertFalse(vm.uiState.logPaused)
        log.append("WARN", "test", "新的")
        vm.syncLog()
        val sheet = vm.sheet()
        assertEquals(1, sheet.count)
        assertTrue(sheet.lines.first().contains("新的"))
        assertFalse(sheet.lines.any { it.contains("旧的") })
    }

    @Test
    fun serviceErrorGetsARawCodeLogEntryAndRecoversWhenTheServiceReportsALiveState() {
        val (vm, log) = fixture()
        vm.onTransportModeChanged(ConnectionMode.WIFI)
        vm.onStartRequested(1L)
        vm.onServiceState(1L, MicCaptureService.STATE_STREAMING, "→ 电脑")
        val raw = "AudioRecord 初始化失败：麦克风可能被其他应用独占，或未授予 RECORD_AUDIO 权限"
        // 与真实服务一致：先回报 ERROR 状态与明细，再回报 onError。
        vm.onServiceState(1L, MicCaptureService.STATE_ERROR, raw)
        vm.onServiceError(1L, raw)
        assertEquals(TransmitPhase.ERROR, Transmit.screen(vm.uiState.transmitInput(0L))!!.phase)
        assertTrue(vm.uiState.serviceError!!.contains("AudioRecord 初始化失败"))
        // 原始错误码只在日志 / 排查详情里；主界面已换成分类文案。
        val logged = log.snapshot().text
        assertTrue(logged.contains("AUDIO_DEVICE_BUSY"))
        assertTrue(logged.contains("AudioRecord 初始化失败"))
        assertEquals(1, logged.split('\n').count { it.contains("AUDIO_DEVICE_BUSY") })
        vm.onServiceError(1L, raw)
        assertEquals(1, log.snapshot().text.split('\n').count { it.contains("AUDIO_DEVICE_BUSY") })
        val detail = vm.sheet().errorDetail
        assertNotNull(detail)
        assertEquals("AUDIO_DEVICE_BUSY", detail!!.code)
        assertEquals("麦克风被别的应用占用了。", Transmit.screen(vm.uiState.transmitInput(0L))!!.title)

        // 错误解除（服务回报继续等待）：主界面恢复正常状态，不再停在错误。
        vm.onServiceState(1L, MicCaptureService.STATE_LISTENING, "Wi-Fi · 等待电脑连接")
        assertNull(vm.uiState.serviceError)
        val recovered = Transmit.screen(vm.uiState.transmitInput(0L))!!
        assertEquals(TransmitPhase.WAITING, recovered.phase)
        assertEquals("手机在等电脑。", recovered.title)
        assertTrue(recovered.nextText.contains("Wi-Fi"))
        assertNull(vm.sheet().errorDetail)
    }

    @Test
    fun oneTimeErrorIsClassifiedLoggedAndClearedByTheExistingConsumePath() {
        val (vm, log) = fixture()
        vm.onError("控制端口须为 1-65535 的整数")
        assertEquals("控制端口须为 1-65535 的整数", vm.uiState.error)
        assertTrue(log.snapshot().text.contains("PORT_INVALID"))
        val story = Troubleshooting.classify(vm.uiState.error)
        assertEquals(ErrorKind.PORT_INVALID, story.kind)
        assertTrue(story.technical.contains("1-65535"))
        vm.consumeMessage()
        assertNull(vm.uiState.error)
    }

    @Test
    fun passphraseInAServiceErrorNeverReachesTheLogOrErrorDetail() {
        val (vm, log) = fixture()
        vm.onStartRequested(2L)
        vm.onServiceState(2L, MicCaptureService.STATE_ERROR, "建组失败：口令：linen-8426 不匹配，passphrase=hunter2")
        val logged = log.snapshot().text
        assertFalse(logged.contains("linen-8426"))
        assertFalse(logged.contains("hunter2"))
        val detail = vm.sheet().errorDetail!!
        assertFalse(detail.technical.contains("linen-8426"))
        assertFalse(detail.technical.contains("hunter2"))
        val main = Transmit.screen(vm.uiState.transmitInput(0L))!!
        val mainCopy = listOf(main.title, main.errorFact.orEmpty(), main.errorCauses.orEmpty(), main.nextText)
        assertTrue(mainCopy.none { it.contains("linen-8426") || it.contains("hunter2") })
    }

    @Test
    fun pauseStateSurvivesNewSessionStartAndClearDoesNotUnpause() {
        val (vm, log) = fixture()
        log.append("INFO", "test", "旧会话")
        vm.syncLog()
        vm.toggleLogPause()
        vm.onStartRequested(3L)
        assertTrue(vm.uiState.logPaused)
        assertEquals(1, vm.uiState.frozenLog!!.count)
        vm.clearEventLog()
        assertTrue(vm.uiState.logPaused)
        assertEquals(0, vm.uiState.frozenLog!!.count)
    }
}
