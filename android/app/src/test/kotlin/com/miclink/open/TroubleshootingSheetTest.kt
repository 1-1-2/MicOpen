package com.miclink.open

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.junit.runners.JUnit4

/**
 * 04「排查」抽屉的纯展示派生（纯 JVM）：
 * 最新在上、暂停时只读冻结快照但后台继续记录、复制 / 清空的可用性，
 * 以及原始错误码与系统细节只在这一页出现。
 */
@RunWith(JUnit4::class)
class TroubleshootingSheetTest {

    private fun logOf(vararg messages: String): EventLog.Snapshot {
        val log = EventLog(clock = { 0L })
        messages.forEach { log.append("INFO", "test", it) }
        return log.snapshot()
    }

    private fun screen(
        live: EventLog.Snapshot,
        paused: Boolean = false,
        frozen: EventLog.Snapshot? = null,
        error: String? = null,
        feedback: CopyFeedback? = null
    ) = TroubleshootingSheet.screen(
        TroubleshootingInput(
            liveLog = live,
            paused = paused,
            frozenLog = frozen,
            errorMessage = error,
            copyFeedback = feedback
        )
    )

    @Test
    fun newestEntryComesFirst() {
        val live = logOf("第一条事件", "第二条事件", "第三条事件")
        val screen = screen(live)
        assertEquals(3, screen.count)
        assertEquals(3, screen.lines.size)
        assertTrue(screen.lines[0].contains("第三条事件"))
        assertTrue(screen.lines[1].contains("第二条事件"))
        assertTrue(screen.lines[2].contains("第一条事件"))
        assertEquals("3 条 · 最新在上", screen.countText)
        assertEquals("暂停更新", screen.pauseLabel)
        assertNull(screen.pausedNote)
        assertTrue(screen.canCopy)
        assertEquals("复制当前快照", screen.copyLabel)
        assertEquals("清空", screen.clearLabel)
    }

    @Test
    fun pausedViewShowsTheFrozenSnapshotAndSaysBackgroundKeepsRecording() {
        val frozen = logOf("暂停前的一", "暂停前的二")
        val live = logOf("暂停前的一", "暂停前的二", "暂停后仍在记录")
        val screen = screen(live = live, paused = true, frozen = frozen)
        assertEquals(2, screen.count)
        assertTrue(screen.paused)
        assertEquals("继续更新", screen.pauseLabel)
        assertNotNull(screen.pausedNote)
        assertTrue(screen.pausedNote!!.contains("2 条"))
        assertTrue(screen.pausedNote!!.contains("后台仍然继续记着新事件"))
        assertFalse(screen.lines.any { it.contains("暂停后仍在记录") })
        assertTrue(screen.lines.first().contains("暂停前的二"))
        assertTrue(screen.canCopy)
    }

    @Test
    fun emptyLogShowsHonestEmptyStateAndDisablesCopy() {
        val screen = screen(EventLog.Snapshot(0, "", 0, 0))
        assertEquals(0, screen.count)
        assertTrue(screen.lines.isEmpty())
        assertEquals("0 条 · 最新在上", screen.countText)
        assertFalse(screen.canCopy)
        assertTrue(screen.emptyText.isNotBlank())
        assertFalse(screen.footerNote.isBlank())
    }

    @Test
    fun pausedViewWithNoFrozenSnapshotShowsEmptyInsteadOfLeakingLiveLog() {
        val live = logOf("不该出现的实时记录")
        val screen = screen(live = live, paused = true, frozen = null)
        assertEquals(0, screen.count)
        assertTrue(screen.lines.isEmpty())
        assertFalse(screen.canCopy)
    }

    @Test
    fun rawErrorCodeAndTechnicalDetailOnlyAppearInsideTroubleshootingDetail() {
        val raw = "AudioRecord 初始化失败：麦克风可能被其他应用独占，或未授予 RECORD_AUDIO 权限"
        val screen = screen(logOf("一条普通日志"), error = raw)
        val detail = screen.errorDetail
        assertNotNull(detail)
        assertEquals("AUDIO_DEVICE_BUSY", detail!!.code)
        assertEquals("麦克风被别的应用占用了。", detail.title)
        assertTrue(detail.technical.contains("AudioRecord 初始化失败"))
        assertTrue(detail.technical.contains("RECORD_AUDIO"))
        // 日志区与其它文案里都没有原始码 / 技术细节。
        val otherCopy = listOf(
            screen.title, screen.subtitle, screen.countText, screen.pausedNote.orEmpty(),
            screen.copyLabel, screen.clearLabel, screen.emptyText, screen.footerNote
        ) + screen.lines
        assertTrue(otherCopy.none { it.contains("AUDIO_DEVICE_BUSY") || it.contains("AudioRecord 初始化失败") })
        // 没有错误时没有「本次问题」区。
        assertNull(screen(logOf("只有日志")).errorDetail)
        assertNull(screen(logOf("只有日志"), error = "   ").errorDetail)
    }

    @Test
    fun copyFeedbackIsShownVerbatimForSuccessAndFailure() {
        val ok = CopyFeedback(success = true, message = "已复制 2 条记录。")
        val fail = CopyFeedback(success = false, message = "复制没有成功：系统剪贴板拒绝了这次写入。")
        assertEquals(ok, screen(logOf("a", "b"), feedback = ok).copyFeedback)
        assertEquals(fail, screen(logOf("a", "b"), feedback = fail).copyFeedback)
        assertNull(screen(logOf("a")).copyFeedback)
    }

    @Test
    fun secretFormattedErrorDetailIsScrubbedBeforeItReachesTroubleshooting() {
        val raw = "建组失败：口令：linen-8426 不匹配，passphrase=hunter2"
        val detail = screen(logOf(), error = raw).errorDetail!!
        assertFalse(detail.technical.contains("linen-8426"))
        assertFalse(detail.technical.contains("hunter2"))
        assertTrue(detail.technical.contains("已隐藏"))
    }
}
