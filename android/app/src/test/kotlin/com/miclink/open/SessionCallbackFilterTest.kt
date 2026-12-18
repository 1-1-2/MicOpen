package com.miclink.open

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.junit.runners.JUnit4

/**
 * 会话代次过滤（纯 JVM）：停止后立即再次开始，旧会话的迟到/重复回调不能交付新会话；
 * 从后台返回时以重新绑定的服务快照为准，不沿用界面里的旧成功状态。
 */
@RunWith(JUnit4::class)
class SessionCallbackFilterTest {

    @Test
    fun lateCallbackFromOldSessionIsRejectedAfterImmediateRestart() {
        val filter = SessionCallbackFilter()
        assertTrue(filter.adoptBound(0L))
        assertEquals(0L, filter.currentToken)

        filter.beginStart(2L)
        assertEquals(2L, filter.currentToken)
        assertTrue(filter.accept(2L))
        assertFalse(filter.accept(1L))
        assertFalse(filter.accept(0L))

        // 停止完成，立刻开始下一次（新代次 3）。
        filter.finish()
        filter.beginStart(3L)
        assertFalse(filter.accept(2L)) // 旧会话迟到的停止/错误/电平
        assertFalse(filter.accept(1L))
        assertTrue(filter.accept(3L))
        assertEquals(3L, filter.currentToken)
    }

    @Test
    fun completedSessionCallbacksCannotReviveAfterStop() {
        val filter = SessionCallbackFilter()
        filter.beginStart(2L)
        filter.finish()
        assertEquals(0L, filter.currentToken)
        assertFalse(filter.accept(2L))
        assertFalse(filter.accept(1L))
        // 空闲服务自身的 0 代次回调是合法的「已停止」。
        assertTrue(filter.accept(0L))
    }

    @Test
    fun duplicateCallbacksForTheSameSessionStayIdempotent() {
        val filter = SessionCallbackFilter()
        filter.beginStart(5L)
        assertTrue(filter.accept(5L))
        assertTrue(filter.accept(5L))
        assertTrue(filter.accept(5L))
        assertEquals(5L, filter.currentToken)
    }

    @Test
    fun bindingAfterBackgroundAdoptsTheServiceTruthAndRejectsOldToken() {
        val filter = SessionCallbackFilter()
        // 后台里服务被杀又重建为空闲实例：重新绑定到的 0 代次是权威事实。
        filter.beginStart(4L)
        assertTrue(filter.accept(4L))
        assertTrue(filter.adoptBound(0L))
        assertEquals(0L, filter.currentToken)
        assertFalse(filter.accept(4L)) // 旧会话的迟到回调不能把成功写回来
        assertTrue(filter.accept(0L))
    }

    @Test
    fun bindingToStillRunningServiceAdoptsItsTokenAfterActivityRecreation() {
        val filter = SessionCallbackFilter()
        // 新 ViewModel 没有旧代次；重新绑定到仍在推流的服务，以服务代次为准。
        assertTrue(filter.adoptBound(7L))
        assertEquals(7L, filter.currentToken)
        assertTrue(filter.accept(7L))
        assertFalse(filter.accept(6L))
        // 再次绑定到明显更新的服务代次（例如重复绑定）也采纳服务的权威值。
        assertTrue(filter.adoptBound(8L))
        assertEquals(8L, filter.currentToken)
        assertFalse(filter.accept(7L))
    }

    @Test
    fun pendingStartIgnoresStaleBindSnapshotUntilItsOwnCallbackArrives() {
        val filter = SessionCallbackFilter()
        assertTrue(filter.adoptBound(0L))
        filter.beginStart(5L)
        assertEquals(5L, filter.awaitingStartToken)
        // 启动请求还在路上，此时绑定快照仍是旧的 0 或旧代次 4：不能把乐观的 STARTING 打回去。
        assertFalse(filter.adoptBound(0L))
        assertFalse(filter.adoptBound(4L))
        assertEquals(5L, filter.currentToken)
        assertFalse(filter.accept(4L))
        // 新会话自己的第一条回调恢复采纳。
        assertTrue(filter.accept(5L))
        assertNull(filter.awaitingStartToken)
        assertTrue(filter.adoptBound(5L))
    }

    @Test
    fun waitingStartDoesNotAcceptMismatchedTokenAsFirstCallback() {
        val filter = SessionCallbackFilter()
        filter.beginStart(5L)
        assertFalse(filter.accept(4L))
        assertFalse(filter.accept(0L))
        assertEquals(5L, filter.awaitingStartToken)
        assertTrue(filter.accept(5L))
        assertNull(filter.awaitingStartToken)
    }

    @Test
    fun finishClearsAwaitingStart() {
        val filter = SessionCallbackFilter()
        filter.beginStart(5L)
        filter.finish()
        assertNull(filter.awaitingStartToken)
        assertEquals(0L, filter.currentToken)
        assertFalse(filter.accept(5L))
    }
}
