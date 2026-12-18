package com.miclink.open

import android.Manifest
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.junit.runners.JUnit4

/** 同一份权限规划的纯 JVM 测试：按方式、系统版本与调试音设置派生。 */
@RunWith(JUnit4::class)
class PermissionPlanTest {
    private val audio = Manifest.permission.RECORD_AUDIO
    private val notifications = Manifest.permission.POST_NOTIFICATIONS
    private val localNetwork = LocalNetworkPermission.NAME
    private val nearby = Manifest.permission.NEARBY_WIFI_DEVICES
    private val location = Manifest.permission.ACCESS_FINE_LOCATION
    private val bluetooth = Manifest.permission.BLUETOOTH_CONNECT

    private fun plan(mode: ConnectionMode, sdk: Int, debugTone: Boolean = false): PermissionPlan =
        PermissionPlanner.plan(TransportSelection(mode), debugTone = debugTone, sdk = sdk)

    @Test
    fun planSeparatesBlockingPermissionsFromOptionalNotification() {
        val wifi = plan(ConnectionMode.WIFI, 37)
        assertEquals(listOf(audio, localNetwork), wifi.blocking)
        assertEquals(listOf(notifications), wifi.optional)
        assertEquals(listOf(audio, notifications, localNetwork), wifi.all)
        assertEquals(listOf(audio, localNetwork), wifi.missingBlocking(setOf(notifications)))
        assertEquals(listOf(notifications), wifi.missingOptional(setOf(audio, localNetwork)))

        val mic = wifi.requirement(audio)!!
        assertEquals("麦克风", mic.label)
        assertTrue(mic.blocking)
        assertTrue(mic.why.contains("采不到声音"))

        val notification = wifi.requirement(notifications)!!
        assertEquals("通知", notification.label)
        assertFalse(notification.blocking)
        assertTrue(notification.why.contains("也能采集"))
    }

    @Test
    fun planFollowsModeAndSdk() {
        val direct37 = plan(ConnectionMode.DIRECT, 37)
        assertTrue(direct37.blocking.containsAll(listOf(audio, localNetwork, nearby)))
        assertEquals(listOf(notifications), direct37.optional)

        val direct32 = plan(ConnectionMode.DIRECT, 32)
        assertTrue(direct32.blocking.contains(location))
        assertFalse(direct32.blocking.contains(nearby))
        assertFalse(direct32.all.contains(notifications))
        assertFalse(direct32.all.contains(localNetwork))

        val bluetooth37 = plan(ConnectionMode.BLUETOOTH, 37)
        assertTrue(bluetooth37.blocking.containsAll(listOf(audio, bluetooth)))
        assertFalse(bluetooth37.blocking.contains(nearby))
        assertFalse(bluetooth37.blocking.contains(localNetwork))
        assertTrue(bluetooth37.all.contains(bluetooth))

        val bluetooth30 = plan(ConnectionMode.BLUETOOTH, 30)
        assertFalse(bluetooth30.all.contains(bluetooth))

        val usb37 = plan(ConnectionMode.USB, 37)
        assertEquals(listOf(audio), usb37.blocking)
        assertEquals(listOf(notifications), usb37.optional)
        assertEquals(listOf(audio), plan(ConnectionMode.USB, 30).all)
    }

    @Test
    fun debugToneDropsMicrophoneRequirement() {
        val wifiDebug = plan(ConnectionMode.WIFI, 37, debugTone = true)
        assertFalse(wifiDebug.all.contains(audio))
        assertEquals(listOf(localNetwork), wifiDebug.blocking)
        assertEquals(listOf(notifications), wifiDebug.optional)

        // 旧接口（不感知调试音的严格需求集合）保持不变：既有测试与旧调用方依赖它。
        assertEquals(
            listOf(audio, notifications, localNetwork),
            TransportSelection(ConnectionMode.WIFI).requiredPermissions(37)
        )
        assertTrue(
            Permissions.missing(TransportSelection(ConnectionMode.WIFI), 37, setOf(notifications))
                .contains(audio)
        )
    }
}
