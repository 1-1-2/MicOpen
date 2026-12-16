package com.miclink.open

import org.junit.Assert.*
import org.junit.Test

class DirectGroupOwnershipTest {
    private val chosen = "02:ab:cd:44:ee:55"
    @Test fun unrelatedGroupCannotBeRemovedEvenIfInterfaceWasReused() {
        assertFalse(DirectGroupOwnership.mayLeave(chosen, "p2p0", "p2p0", "02:99:88:77:66:55"))
        assertFalse(DirectGroupOwnership.mayLeave(null, "p2p0", "p2p0", chosen))
        assertFalse(DirectGroupOwnership.mayLeave(chosen, "p2p0", "p2p1", chosen))
    }
    @Test fun lateCompletionRequiresPositivePeerIdentity() {
        assertTrue(DirectGroupOwnership.mayLeave(chosen, null, "p2p0", chosen.uppercase()))
        assertFalse(DirectGroupOwnership.mayLeave(chosen, null, "p2p0", "02:00:00:00:00:00"))
        assertFalse(DirectGroupOwnership.mayLeave(chosen, null, "p2p0", null))
    }
    @Test fun knownSessionCanBeReleasedWhenPlatformMasksOwner() {
        assertTrue(DirectGroupOwnership.mayLeave(chosen, "p2p0", "p2p0", "02:00:00:00:00:00"))
        assertFalse(DirectGroupOwnership.foreign(chosen, "02:00:00:00:00:00"))
        assertTrue(DirectGroupOwnership.foreign(chosen, "02:99:88:77:66:55"))
    }
    @Test fun goModeOnlyRemovesGroupsCreatedByThisSession() {
        // 未在本会话创建（既有组 / 无法确认归属）一律不移除
        assertFalse(DirectGroupOwnership.mayRemoveCreated(false, null, "p2p0"))
        assertFalse(DirectGroupOwnership.mayRemoveCreated(false, "p2p0", "p2p0"))
        // 本会话创建、未记录接口：当前组是唯一候选，可移除
        assertTrue(DirectGroupOwnership.mayRemoveCreated(true, null, "p2p-p2p0-0"))
        // 记录接口后必须一致，避免误删其它会话占用过的组
        assertTrue(DirectGroupOwnership.mayRemoveCreated(true, "p2p-p2p0-0", "p2p-p2p0-0"))
        assertFalse(DirectGroupOwnership.mayRemoveCreated(true, "p2p0", "p2p1"))
        // 没有当前组时不移除
        assertFalse(DirectGroupOwnership.mayRemoveCreated(true, "p2p0", null))
    }
}
