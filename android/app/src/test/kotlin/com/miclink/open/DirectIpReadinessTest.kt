package com.miclink.open

import org.junit.Assert.*
import org.junit.Test

class DirectIpReadinessTest {
    private fun v4(name: String, addr: String) = P2pAddress(name, addr, isIpv4 = true)

    @Test fun onlyP2pGroupInterfacesQualify() {
        assertTrue(DirectIpReadiness.isGroupInterface("p2p0"))
        assertTrue(DirectIpReadiness.isGroupInterface("p2p-p2p0-0"))
        assertFalse(DirectIpReadiness.isGroupInterface("wlan0"))
        assertFalse(DirectIpReadiness.isGroupInterface(null))
        assertFalse(DirectIpReadiness.isGroupInterface(""))
    }

    @Test fun picksIpv4FromTheGroupInterface() {
        val addresses = listOf(v4("p2p-p2p0-0", "192.168.49.1"))
        assertEquals("192.168.49.1", DirectIpReadiness.select("p2p-p2p0-0", addresses))
    }

    @Test fun neverUsesRouterOrHotspotAddress() {
        // wlan0（路由器/热点）地址即使存在，也不能当作组地址
        val addresses = listOf(v4("wlan0", "192.168.2.4"), v4("p2p-p2p0-0", "192.168.49.1"))
        assertEquals("192.168.49.1", DirectIpReadiness.select("p2p-p2p0-0", addresses))
        // 组接口名给成 wlan0 时一律不就绪
        assertNull(DirectIpReadiness.select("wlan0", listOf(v4("wlan0", "192.168.2.4"))))
    }

    @Test fun loopsLinksAndAnyAreIgnored() {
        val addresses = listOf(
            P2pAddress("p2p0", "127.0.0.1", isIpv4 = true, isLoopback = true),
            P2pAddress("p2p0", "169.254.1.1", isIpv4 = true, isLinkLocal = true),
            P2pAddress("p2p0", "0.0.0.0", isIpv4 = true, isAnyLocal = true),
            v4("p2p0", "192.168.49.1")
        )
        assertEquals("192.168.49.1", DirectIpReadiness.select("p2p0", addresses))
    }

    @Test fun noIpv4YetIsNotReady() {
        assertNull(DirectIpReadiness.select("p2p0", listOf(P2pAddress("p2p0", "fe80::1", isIpv4 = false))))
        assertNull(DirectIpReadiness.select("p2p0", emptyList()))
        assertNull(DirectIpReadiness.select(null, listOf(v4("p2p0", "192.168.49.1"))))
    }
}
