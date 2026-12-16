package com.miclink.open

import org.junit.Assert.*
import org.junit.Test

class TransportSelectionTest {

    @Test fun upgradesPreserveTheOldNetworkPreparation() {
        // 旧 HOTSPOT 归 Wi-Fi，绝不悄悄变成直连。
        assertEquals(ConnectionMode.WIFI, TransportSelection.fromSaved("HOTSPOT").mode)
        assertEquals(ConnectionMode.WIFI, TransportSelection.fromSaved("WIFI").mode)
        // 旧蓝牙标记只在没有保存值时生效。
        assertEquals(ConnectionMode.BLUETOOTH, TransportSelection.fromSaved(null, legacyBluetooth = true).mode)
        assertEquals(ConnectionMode.USB, TransportSelection.fromSaved("USB", legacyBluetooth = true).mode)
        assertEquals(ConnectionMode.DIRECT, TransportSelection.fromSaved("DIRECT").mode)
        // 未知值归 Wi-Fi（即使旧蓝牙标记为 true）。
        assertEquals(ConnectionMode.WIFI, TransportSelection.fromSaved("unknown", legacyBluetooth = true).mode)
    }

    @Test fun upgradeKeepsTheSavedDirectDirection() {
        assertEquals(true, TransportSelection.fromSaved("DIRECT").directPhoneGo)
        assertFalse(TransportSelection.fromSaved("DIRECT", directPhoneGo = false).directPhoneGo)
        assertFalse(TransportSelection.fromSaved("WIFI", directPhoneGo = false).directPhoneGo)
        assertTrue(TransportSelection(ConnectionMode.DIRECT).directPhoneGo)
        // 方向先于/独立于方式保存时也不丢。
        val legacyHotspot = TransportSelection.fromSaved("HOTSPOT", legacyBluetooth = true, directPhoneGo = false)
        assertEquals(ConnectionMode.WIFI, legacyHotspot.mode)
        assertFalse(legacyHotspot.directPhoneGo)
    }

    @Test fun directUsesAnIpLinkButNeverAsksTheUserForAnAddress() {
        val direct = TransportSelection(ConnectionMode.DIRECT)
        assertFalse(direct.localOnly)
        assertFalse(direct.needsAddress)
        assertFalse(TransportSelection(ConnectionMode.DIRECT, directPhoneGo = false).needsAddress)
        assertTrue(TransportSelection(ConnectionMode.WIFI).needsAddress)
        assertTrue(TransportSelection(ConnectionMode.BLUETOOTH).localOnly)
        assertTrue(TransportSelection(ConnectionMode.USB).localOnly)
    }

    @Test fun directionHintsFollowTheSelectedDirection() {
        val phoneGo = TransportSelection(ConnectionMode.DIRECT, directPhoneGo = true)
        val join = TransportSelection(ConnectionMode.DIRECT, directPhoneGo = false)

        // 手机建组不能再提示“去搜索电脑”。
        assertTrue(phoneGo.stepHint().contains("建立直连组"))
        assertFalse(phoneGo.stepHint().contains("搜索电脑"))
        assertTrue(phoneGo.preparation().startsWith("手机建组："))
        assertTrue(phoneGo.preparation().contains("手机加入电脑组"))
        assertTrue(phoneGo.directionHint().contains("手机建组"))
        assertFalse(phoneGo.directionHint().contains("搜索并加入电脑"))

        // 手机加入电脑组提示搜索/加入电脑，不再自称手机建组。
        assertTrue(join.stepHint().contains("搜索电脑"))
        assertTrue(join.preparation().startsWith("手机加入电脑组："))
        assertFalse(join.preparation().startsWith("手机建组："))
        assertTrue(join.directionHint().contains("搜索并加入电脑"))
        assertTrue(join.directionHint().contains("手机加入电脑组"))

        // 其它方式保持原步骤提示。
        assertTrue(TransportSelection(ConnectionMode.WIFI).stepHint().contains("等待 Windows 连接"))
        assertTrue(TransportSelection(ConnectionMode.USB).stepHint().contains("等待 Windows 连接"))
    }

    @Test fun startRequestCarriesTheCompleteSelection() {
        for (mode in ConnectionMode.entries) {
            for (phoneGo in listOf(true, false)) {
                val selection = TransportSelection(mode, phoneGo)
                val extras = selection.startExtras()
                assertEquals(selection, TransportSelection.fromStartExtras(extras))
            }
        }
    }

    @Test fun incompleteOrUnknownStartRequestIsRejected() {
        val valid = TransportSelection(ConnectionMode.DIRECT, directPhoneGo = false).startExtras()
        assertNull(TransportSelection.fromStartExtras(emptyMap()))
        assertNull(TransportSelection.fromStartExtras(valid - TransportSelection.START_MODE))
        assertNull(TransportSelection.fromStartExtras(valid - TransportSelection.START_PHONE_GO))
        // 方向必须是布尔值，不接受缺省/字符串猜测。
        assertNull(TransportSelection.fromStartExtras(valid + (TransportSelection.START_PHONE_GO to "false")))
        assertNull(TransportSelection.fromStartExtras(valid + (TransportSelection.START_MODE to "HOTSPOT")))
    }
}
