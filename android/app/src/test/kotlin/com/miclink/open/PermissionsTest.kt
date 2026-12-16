package com.miclink.open

import android.Manifest
import org.junit.Assert.*
import org.junit.Test

class PermissionsTest {
    private val audio = Manifest.permission.RECORD_AUDIO
    private val notifications = Manifest.permission.POST_NOTIFICATIONS
    private val localNetwork = LocalNetworkPermission.NAME
    private val nearby = Manifest.permission.NEARBY_WIFI_DEVICES
    private val location = Manifest.permission.ACCESS_FINE_LOCATION
    private val bluetooth = Manifest.permission.BLUETOOTH_CONNECT
    private val captureOnly = setOf(audio, notifications)

    private fun missing(
        mode: ConnectionMode,
        sdk: Int,
        granted: Set<String>,
        phoneGo: Boolean = true
    ): List<String> = Permissions.missing(TransportSelection(mode, phoneGo), sdk, granted)

    @Test fun localNetworkPermissionIsGatedByApiAndTransport() {
        for (sdk in listOf(26, 29, 33, 35, 36)) assertFalse(LocalNetworkPermission.required(sdk, true))
        assertTrue(LocalNetworkPermission.required(37, true))
        assertFalse(LocalNetworkPermission.required(37, false))

        // 只有 Wi-Fi / 无线直连在 Android 17 需要本地网络权限。
        assertTrue(missing(ConnectionMode.WIFI, 37, captureOnly).contains(localNetwork))
        assertTrue(missing(ConnectionMode.DIRECT, 37, captureOnly + nearby).contains(localNetwork))
        assertFalse(missing(ConnectionMode.USB, 37, captureOnly).contains(localNetwork))
        assertFalse(missing(ConnectionMode.BLUETOOTH, 37, captureOnly + bluetooth).contains(localNetwork))
        // Android 16 及以下不需要本地网络权限。
        assertFalse(missing(ConnectionMode.WIFI, 36, captureOnly).contains(localNetwork))
        assertFalse(missing(ConnectionMode.DIRECT, 36, captureOnly + nearby).contains(localNetwork))
    }

    @Test fun directNeedsNearbyWifiOrLocationByApi() {
        assertTrue(missing(ConnectionMode.DIRECT, 37, captureOnly + localNetwork).contains(nearby))
        assertTrue(missing(ConnectionMode.DIRECT, 33, captureOnly).contains(nearby))
        assertFalse(missing(ConnectionMode.DIRECT, 33, captureOnly + nearby).contains(location))
        // Android 12 及以下用定位权限发现直连设备。
        assertTrue(missing(ConnectionMode.DIRECT, 32, captureOnly).contains(location))
        assertFalse(missing(ConnectionMode.DIRECT, 32, captureOnly + location).contains(nearby))
        // 方向不影响权限需求。
        assertEquals(
            missing(ConnectionMode.DIRECT, 37, captureOnly, phoneGo = true),
            missing(ConnectionMode.DIRECT, 37, captureOnly, phoneGo = false)
        )
    }

    @Test fun bluetoothNeedsConnectOnApi31AndLater() {
        assertTrue(missing(ConnectionMode.BLUETOOTH, 31, captureOnly).contains(bluetooth))
        assertTrue(missing(ConnectionMode.BLUETOOTH, 37, captureOnly).contains(bluetooth))
        assertFalse(missing(ConnectionMode.BLUETOOTH, 30, captureOnly).contains(bluetooth))
        assertFalse(missing(ConnectionMode.WIFI, 37, captureOnly).contains(bluetooth))
    }

    @Test fun usbNeedsOnlyCaptureAndNotificationPermissions() {
        assertEquals(emptyList<String>(), missing(ConnectionMode.USB, 37, captureOnly))
        assertEquals(emptyList<String>(), missing(ConnectionMode.USB, 30, captureOnly))
    }

    @Test fun missingIsDerivedFromSelectionSdkAndGrantedSet() {
        for (mode in ConnectionMode.entries) {
            for (sdk in listOf(26, 30, 31, 32, 33, 36, 37)) {
                val selection = TransportSelection(mode)
                val required = selection.requiredPermissions(sdk)
                assertEquals(emptyList<String>(), Permissions.missing(selection, sdk, required.toSet()))
                assertTrue(Permissions.allGranted(selection, sdk, required.toSet()))
                val grantedWithoutAudio = required.toSet() - audio
                assertEquals(listOf(audio), Permissions.missing(selection, sdk, grantedWithoutAudio))
                assertFalse(Permissions.allGranted(selection, sdk, grantedWithoutAudio))
            }
        }
        // 麦克风与 Android 13+ 通知始终在需求内。
        assertTrue(TransportSelection(ConnectionMode.USB).requiredPermissions(33).containsAll(listOf(audio, notifications)))
        assertFalse(TransportSelection(ConnectionMode.USB).requiredPermissions(32).contains(notifications))
    }

    @Test fun describeMissingUsesReadableNames() {
        val missing = Permissions.missing(TransportSelection(ConnectionMode.WIFI), 37, captureOnly)
        val described = Permissions.describeMissing(missing)
        assertTrue(described.startsWith("缺少权限："))
        assertTrue(described.contains("本地网络"))
        assertEquals("权限已就绪", Permissions.describeMissing(emptyList()))
    }
}
