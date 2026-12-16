package com.miclink.open

import org.junit.Assert.*
import org.junit.Test

class DirectGoSessionTest {
    private fun session(clock: () -> Long = { 0L }) = DirectGoSession(DirectAttempt(clock))

    @Test fun createGroupSuccessReachesReadyOnlyAfterGroupIpv4() {
        val s = session()
        assertTrue(s.start())
        assertEquals(DirectGoSession.Stage.CHECKING_EXISTING, s.stage)
        assertTrue(s.createRequested())
        assertEquals(DirectGoSession.Stage.CREATING, s.stage)
        val token = s.createSucceeded()!!
        assertEquals(DirectGoSession.Stage.WAITING_IP, s.stage)
        // 组形成但地址未就绪时不得交付
        s.groupObserved(token, "p2p-p2p0-0")
        assertTrue(s.ready(token))
        assertEquals(DirectGoSession.Stage.READY, s.stage)
        // 重复就绪回调不能二次交付
        assertFalse(s.ready(token))
    }

    @Test fun existingGroupIsNeverTakenOver() {
        val s = session()
        assertTrue(s.start())
        assertTrue(s.existingGroupFound())
        assertEquals(DirectGoSession.Stage.CLOSED, s.stage)
        // 既有组未在本会话创建 → 不得移除
        assertFalse(s.mayRemoveCreated("p2p0"))
        assertFalse(s.createRequested())
    }

    @Test fun createGroupFailureCleansUp() {
        val s = session()
        s.start(); s.createRequested()
        assertTrue(s.createRejected())
        assertEquals(DirectGoSession.Stage.CLOSED, s.stage)
        assertFalse(s.createdInSession)
        assertFalse(s.mayRemoveCreated("p2p0"))
        assertNull(s.createSucceeded())
    }

    @Test fun roleMismatchClosesSession() {
        val s = session()
        s.start(); s.createRequested(); s.createSucceeded()
        assertTrue(s.roleRejected())
        assertEquals(DirectGoSession.Stage.CLOSED, s.stage)
    }

    @Test fun dhcpWaitTimesOutAfterTwentySeconds() {
        var clock = 100L
        val s = session { clock }
        s.start(); s.createRequested()
        val token = s.createSucceeded()!!
        s.groupObserved(token, "p2p0")
        clock += 19_999
        assertFalse(s.ipTimedOut(token))
        clock += 1
        assertTrue(s.ipTimedOut(token))
    }

    @Test fun lateCallbackAfterCloseCannotDeliver() {
        val s = session()
        s.start(); s.createRequested()
        val token = s.createSucceeded()!!
        s.close()
        assertFalse(s.ready(token))
        assertEquals(DirectGoSession.Stage.CLOSED, s.stage)
    }

    @Test fun removeOnlyGroupCreatedByThisSession() {
        val s = session()
        s.start(); s.createRequested(); s.createSucceeded()
        // createdInSession 为 true；未记录接口时当前组可移除
        assertTrue(s.mayRemoveCreated("p2p0"))
        // 记录过接口后，必须与当前接口一致才可移除
        val s2 = session()
        s2.start(); s2.createRequested()
        val t2 = s2.createSucceeded()!!
        s2.groupObserved(t2, "p2p0")
        assertTrue(s2.mayRemoveCreated("p2p0"))
        assertFalse(s2.mayRemoveCreated("p2p1"))
        // 无组（接口为空）时不移除
        assertFalse(s2.mayRemoveCreated(null))
    }
}
