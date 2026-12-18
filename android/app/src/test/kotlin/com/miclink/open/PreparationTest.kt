package com.miclink.open

import android.Manifest
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.junit.runners.JUnit4

/**
 * 04 准备态的纯 JVM 行为测试：连接方式选择、记忆、准备检查与按需权限。
 *
 * 只测展示派生与启动决定（公开接缝 [Preparation.screen] / [Preparation.decide] /
 * [ConnectionMemory] / [PermissionPlanner]），不触达 Compose 或 Android 系统服务。
 */
@RunWith(JUnit4::class)
class PreparationTest {

    // ------------------------------------------------------------------
    // 记忆：无记忆 = 未选；选择记住但不自动开始；清空回到未选
    // ------------------------------------------------------------------

    @Test
    fun freshInstallHasNoRememberedMode() {
        assertNull(ConnectionMemory().restore())
        assertNull(TransportSelection.fromSavedOrNull(null))
        // 旧版已有保存值仍按升级规则恢复，不能把老用户的选择丢掉。
        assertEquals(ConnectionMode.WIFI, ConnectionMemory("HOTSPOT").restore()?.mode)
        assertEquals(ConnectionMode.BLUETOOTH, ConnectionMemory(null, legacyBluetooth = true).restore()?.mode)
        assertEquals(ConnectionMode.USB, ConnectionMemory("USB").restore()?.mode)
        // 非法脏值不猜成 Wi-Fi。
        assertNull(ConnectionMemory("not-a-mode").restore())
    }

    @Test
    fun rememberingAndClearingTheMode() {
        val remembered = ConnectionMemory().remember(TransportSelection(ConnectionMode.DIRECT, directPhoneGo = false))
        val restored = remembered.restore()
        assertNotNull(restored)
        assertEquals(ConnectionMode.DIRECT, restored!!.mode)
        // 普通界面只恢复正式的“手机建组、电脑加入”方向，不恢复旧方向。
        assertTrue(restored.directPhoneGo)
        val restoredScreen = Preparation.screen(
            PreparationInput(
                selection = restored,
                sdk = 37,
                conditions = PreparationConditions(wlanEnabled = true),
                rememberedMode = restored.mode
            )
        )
        assertTrue(restoredScreen.memoryHint!!.contains("无线直连"))
        assertTrue(restoredScreen.memoryHint!!.contains("不会自己开麦"))
        // 清空偏好后回到未选状态。
        val cleared = remembered.clear().restore()
        assertNull(cleared)
        val clearedScreen = Preparation.screen(
            PreparationInput(
                selection = cleared,
                sdk = 37,
                rememberedMode = null
            )
        )
        assertEquals("请选择一个连接方式", clearedScreen.heading)
        assertNull(clearedScreen.memoryHint)
        assertTrue(clearedScreen.summary.isEmpty())
    }

    @Test
    fun unselectedPreparationDoesNotPreselectWifiOrShowModeDetails() {
        val input = PreparationInput(selection = null, sdk = 37)
        val screen = Preparation.screen(input)

        assertEquals("请选择一个连接方式", screen.heading)
        assertEquals(
            listOf(ConnectionMode.WIFI, ConnectionMode.DIRECT, ConnectionMode.BLUETOOTH, ConnectionMode.USB),
            screen.modes.map { it.mode }
        )
        assertEquals(4, screen.modes.size)
        assertTrue(screen.modes.none { it.selected })
        assertNull(screen.methodTitle)
        assertNull(screen.description)
        assertTrue(screen.checks.isEmpty())
        assertTrue(screen.summary.isEmpty())
        assertTrue(screen.notices.isEmpty())
        assertNull(screen.memoryHint)
        assertTrue(screen.blocked)
        assertTrue(screen.note.contains("还不能开始"))
        assertTrue(screen.note.contains("请选择方式"))
        assertEquals("开始采集", screen.primaryLabel)

        val decision = Preparation.decide(input)
        assertTrue(decision is StartDecision.Blocked)
        decision as StartDecision.Blocked
        assertEquals("请选择方式。", decision.reason)
        assertNull(decision.checkId)
    }

    // ------------------------------------------------------------------
    // 已选状态：只显示当前方式的说明、检查与摘要
    // ------------------------------------------------------------------

    @Test
    fun selectedModeShowsOnlyItsOwnDescriptionChecksAndSummary() {
        val wifi = Preparation.screen(
            PreparationInput(
                selection = TransportSelection(ConnectionMode.WIFI),
                sdk = 37,
                conditions = PreparationConditions(wlanEnabled = true)
            )
        )
        assertEquals("已选择 · Wi-Fi", wifi.heading)
        assertEquals(ConnectionMode.WIFI, wifi.modes.single { it.selected }.mode)
        assertEquals("同一个 Wi-Fi 就好", wifi.methodTitle)
        assertTrue(wifi.description!!.contains("同一个 Wi-Fi"))
        assertEquals(listOf(PreparationCheckId.WLAN), wifi.checks.map { it.id })
        assertEquals("已开启", wifi.checks.single().stateText)
        assertEquals(PreparationCheckTone.READY, wifi.checks.single().tone)
        assertEquals("1 / 1 已就绪", wifi.checkProgress)
        assertFalse(wifi.blocked)
        assertEquals(listOf("声音来自", "系统处理"), wifi.summary.map { it.key })
        assertTrue(wifi.summary.first().value.contains("默认"))
        assertEquals("全部关闭", wifi.summary.last().value)

        val direct = Preparation.screen(
            PreparationInput(
                selection = TransportSelection(ConnectionMode.DIRECT),
                sdk = 37,
                conditions = PreparationConditions(wlanEnabled = true)
            )
        )
        assertEquals("已选择 · 无线直连", direct.heading)
        assertEquals("手机建组，电脑加入", direct.methodTitle)
        assertTrue(direct.description!!.contains("无线直连组"))
        assertFalse(direct.description!!.contains("手机加入电脑组"))
        assertEquals(
            listOf(PreparationCheckId.WLAN, PreparationCheckId.NEARBY_DEVICES_INFO),
            direct.checks.map { it.id }
        )
        assertTrue(direct.checks.none { it.id == PreparationCheckId.BLUETOOTH })

        val bluetooth = Preparation.screen(
            PreparationInput(
                selection = TransportSelection(ConnectionMode.BLUETOOTH),
                sdk = 37,
                conditions = PreparationConditions(bluetoothEnabled = true, pairedDevices = 1)
            )
        )
        assertEquals("已选择 · 蓝牙", bluetooth.heading)
        assertEquals(
            listOf(
                PreparationCheckId.BLUETOOTH,
                PreparationCheckId.PAIRED_DEVICES,
                PreparationCheckId.BLUETOOTH_PERMISSION_INFO
            ),
            bluetooth.checks.map { it.id }
        )
        assertEquals(PreparationCheckTone.READY, bluetooth.checks[0].tone)
        assertEquals(PreparationCheckTone.READY, bluetooth.checks[1].tone)
        assertEquals(PreparationCheckTone.INFO, bluetooth.checks[2].tone)

        val usb = Preparation.screen(
            PreparationInput(
                selection = TransportSelection(ConnectionMode.USB),
                sdk = 37,
                conditions = PreparationConditions(usbConnected = true, usbDebuggingEnabled = true)
            )
        )
        assertEquals("已选择 · USB", usb.heading)
        assertEquals(
            listOf(
                PreparationCheckId.USB_CABLE,
                PreparationCheckId.USB_DEBUGGING,
                PreparationCheckId.USB_AUTHORIZATION_INFO
            ),
            usb.checks.map { it.id }
        )
        assertTrue(usb.checks.none { it.id == PreparationCheckId.WLAN })
        assertEquals("2 / 2 已就绪", usb.checkProgress)
    }

    // ------------------------------------------------------------------
    // 准备检查的缺失原因与处理后的恢复
    // ------------------------------------------------------------------

    @Test
    fun wifiOffBlocksWithReasonAndPassesAfterEnabled() {
        val blockedInput = PreparationInput(
            selection = TransportSelection(ConnectionMode.WIFI),
            sdk = 37,
            conditions = PreparationConditions(wlanEnabled = false)
        )
        val screen = Preparation.screen(blockedInput)
        val check = screen.checks.single()
        assertEquals(PreparationCheckTone.TODO, check.tone)
        assertEquals("未开启", check.stateText)
        assertEquals("去开启", check.actionLabel)
        assertEquals(PreparationFix.OPEN_WIFI_SETTINGS, check.fix)
        assertEquals("先开启无线局域网。", check.blockingReason)
        assertTrue(screen.blocked)
        assertEquals("还不能开始：先开启无线局域网。", screen.note)
        assertEquals(
            StartDecision.Blocked("先开启无线局域网。", PreparationCheckId.WLAN),
            Preparation.decide(blockedInput)
        )

        val fixedInput = blockedInput.copy(conditions = PreparationConditions(wlanEnabled = true))
        val fixed = Preparation.screen(fixedInput)
        assertEquals(PreparationCheckTone.READY, fixed.checks.single().tone)
        assertEquals("已开启", fixed.checks.single().stateText)
        assertNull(fixed.checks.single().actionLabel)
        assertFalse(fixed.blocked)
        assertFalse(Preparation.decide(fixedInput) is StartDecision.Blocked)
    }

    @Test
    fun bluetoothOffOrUnpairedBlocksWithReasonAndPassesAfterHandled() {
        val base = PreparationInput(
            selection = TransportSelection(ConnectionMode.BLUETOOTH),
            sdk = 37,
            conditions = PreparationConditions(bluetoothEnabled = false, pairedDevices = 0)
        )
        val off = Preparation.screen(base)
        assertEquals("先打开蓝牙。", off.checks.first().blockingReason)
        assertEquals("去开启", off.checks.first().actionLabel)
        assertEquals(
            StartDecision.Blocked("先打开蓝牙。", PreparationCheckId.BLUETOOTH),
            Preparation.decide(base)
        )

        val unpairedInput = base.copy(
            conditions = PreparationConditions(bluetoothEnabled = true, pairedDevices = 0)
        )
        val unpaired = Preparation.screen(unpairedInput)
        val pairCheck = unpaired.checks.single { it.id == PreparationCheckId.PAIRED_DEVICES }
        assertEquals(PreparationCheckTone.TODO, pairCheck.tone)
        assertEquals("还没有配对", pairCheck.stateText)
        assertEquals("去配对", pairCheck.actionLabel)
        assertEquals(PreparationFix.OPEN_BLUETOOTH_SETTINGS, pairCheck.fix)
        assertEquals(
            StartDecision.Blocked("先在系统设置里和电脑配对。", PreparationCheckId.PAIRED_DEVICES),
            Preparation.decide(unpairedInput)
        )

        val pairedInput = unpairedInput.copy(
            conditions = PreparationConditions(bluetoothEnabled = true, pairedDevices = 2)
        )
        val paired = Preparation.screen(pairedInput)
        assertEquals("2 / 2 已就绪", paired.checkProgress)
        assertFalse(paired.blocked)
        assertFalse(Preparation.decide(pairedInput) is StartDecision.Blocked)
    }

    @Test
    fun usbMissingCableOrDebuggingExplainsExactMissingCondition() {
        val neitherInput = PreparationInput(
            selection = TransportSelection(ConnectionMode.USB),
            sdk = 37,
            conditions = PreparationConditions(usbConnected = false, usbDebuggingEnabled = false)
        )
        val neither = Preparation.screen(neitherInput)
        val cable = neither.checks.first { it.id == PreparationCheckId.USB_CABLE }
        assertEquals("没有检测到数据线", cable.stateText)
        assertEquals("重新检查", cable.actionLabel)
        assertEquals(PreparationFix.RECHECK, cable.fix)
        assertEquals("先用 USB 数据线把手机连到电脑。", cable.blockingReason)
        assertEquals(
            StartDecision.Blocked("先用 USB 数据线把手机连到电脑。", PreparationCheckId.USB_CABLE),
            Preparation.decide(neitherInput)
        )

        val debugOffInput = neitherInput.copy(
            conditions = PreparationConditions(usbConnected = true, usbDebuggingEnabled = false)
        )
        val debugOff = Preparation.screen(debugOffInput)
        val debug = debugOff.checks.first { it.id == PreparationCheckId.USB_DEBUGGING }
        assertEquals("未开启", debug.stateText)
        assertEquals("去开启", debug.actionLabel)
        assertEquals(PreparationFix.OPEN_DEVELOPER_SETTINGS, debug.fix)
        assertEquals(
            StartDecision.Blocked("先打开 USB 调试。", PreparationCheckId.USB_DEBUGGING),
            Preparation.decide(debugOffInput)
        )

        val readyInput = debugOffInput.copy(
            conditions = PreparationConditions(usbConnected = true, usbDebuggingEnabled = true)
        )
        val ready = Preparation.screen(readyInput)
        assertEquals("2 / 2 已就绪", ready.checkProgress)
        assertFalse(ready.blocked)
        assertFalse(Preparation.decide(readyInput) is StartDecision.Blocked)
    }

    @Test
    fun unknownConditionsAreReportedAsUnknownInsteadOfMissing() {
        val wifi = Preparation.screen(
            PreparationInput(
                selection = TransportSelection(ConnectionMode.WIFI),
                sdk = 37,
                conditions = PreparationConditions(wlanEnabled = null)
            )
        )
        val wlan = wifi.checks.single()
        assertEquals(PreparationCheckTone.INFO, wlan.tone)
        assertTrue(wlan.stateText.contains("无法判断"))
        assertNull(wlan.actionLabel)
        assertNull(wlan.blockingReason)
        assertFalse(wifi.blocked)

        val usbInput = PreparationInput(
            selection = TransportSelection(ConnectionMode.USB),
            sdk = 37,
            conditions = PreparationConditions(usbConnected = null, usbDebuggingEnabled = null)
        )
        val usb = Preparation.screen(usbInput)
        assertTrue(
            usb.checks.filter {
                it.id == PreparationCheckId.USB_CABLE || it.id == PreparationCheckId.USB_DEBUGGING
            }.all { it.tone == PreparationCheckTone.INFO && it.blockingReason == null }
        )
        assertFalse(usb.blocked)
        assertNull(usb.checkProgress)
        assertFalse(Preparation.decide(usbInput) is StartDecision.Blocked)
    }

    // ------------------------------------------------------------------
    // “声音来自 / 系统处理”摘要来自真实设置
    // ------------------------------------------------------------------

    @Test
    fun summaryFollowsCaptureSettingsAndDebugTone() {
        val input = PreparationInput(
            selection = TransportSelection(ConnectionMode.WIFI),
            sdk = 37,
            debugTone = false,
            capture = CaptureSettings(noiseSuppressor = true, echoCanceler = true, gainControl = false),
            conditions = PreparationConditions(wlanEnabled = true)
        )
        val normal = Preparation.screen(input)
        val sound = normal.summary.first { it.key == "声音来自" }
        val processing = normal.summary.first { it.key == "系统处理" }
        assertTrue(sound.value.contains("默认"))
        assertTrue(sound.value.contains("跟随系统"))
        assertEquals("降噪 · 回声消除", processing.value)

        val debug = Preparation.screen(input.copy(debugTone = true))
        val debugSound = debug.summary.first { it.key == "声音来自" }
        val debugProcessing = debug.summary.first { it.key == "系统处理" }
        assertEquals("调试音 · 440 Hz", debugSound.value)
        assertTrue(debugSound.detail!!.contains("不打开麦克风"))
        assertTrue(debugSound.detail!!.contains("不经过系统效果"))
        assertEquals("不使用系统效果", debugProcessing.value)
    }

    // ------------------------------------------------------------------
    // 按需权限：只在点“开始采集”时按当前方式与设置决定
    // ------------------------------------------------------------------

    @Test
    fun enteringThePageShowsNoPermissionRequestUntilStart() {
        val input = PreparationInput(
            selection = TransportSelection(ConnectionMode.WIFI),
            sdk = 37,
            conditions = PreparationConditions(wlanEnabled = true)
        )
        // 进入准备页不展示拒绝/申请提示；权限只在 decide 里按需变为待申请。
        assertTrue(Preparation.screen(input).notices.isEmpty())
        assertEquals(
            StartDecision.NeedsPermissions(
                listOf(Manifest.permission.RECORD_AUDIO, LocalNetworkPermission.NAME),
                listOf(Manifest.permission.POST_NOTIFICATIONS)
            ),
            Preparation.decide(input)
        )

        // 阻断权限已授予后，首次只顺带申请一次通知；通知被拒后不再重复询问也不阻断。
        val blockingGranted = input.copy(
            granted = setOf(Manifest.permission.RECORD_AUDIO, LocalNetworkPermission.NAME)
        )
        assertEquals(
            StartDecision.NeedsPermissions(
                emptyList(),
                listOf(Manifest.permission.POST_NOTIFICATIONS)
            ),
            Preparation.decide(blockingGranted)
        )
        assertEquals(
            StartDecision.Ready,
            Preparation.decide(blockingGranted.copy(denied = setOf(Manifest.permission.POST_NOTIFICATIONS)))
        )
        assertEquals(
            StartDecision.Ready,
            Preparation.decide(
                input.copy(
                    granted = setOf(
                        Manifest.permission.RECORD_AUDIO,
                        Manifest.permission.POST_NOTIFICATIONS,
                        LocalNetworkPermission.NAME
                    )
                )
            )
        )
    }

    @Test
    fun debugToneDoesNotRequireMicrophonePermission() {
        val input = PreparationInput(
            selection = TransportSelection(ConnectionMode.WIFI),
            debugTone = true,
            sdk = 34,
            conditions = PreparationConditions(wlanEnabled = true),
            granted = setOf(Manifest.permission.POST_NOTIFICATIONS),
            denied = setOf(Manifest.permission.RECORD_AUDIO)
        )
        assertEquals(StartDecision.Ready, Preparation.decide(input))
        val plan = PermissionPlanner.plan(input.selection!!, debugTone = true, sdk = input.sdk)
        assertFalse(plan.blocking.contains(Manifest.permission.RECORD_AUDIO))
        assertTrue(Preparation.screen(input).notices.isEmpty())
    }

    @Test
    fun microphoneDenialExplainsImpactAndOffersReauthorizationOrDebugTone() {
        val deniedInput = PreparationInput(
            selection = TransportSelection(ConnectionMode.USB),
            sdk = 32,
            conditions = PreparationConditions(usbConnected = true, usbDebuggingEnabled = true),
            denied = setOf(Manifest.permission.RECORD_AUDIO)
        )
        val notice = Preparation.screen(deniedInput).notices.single()
        assertEquals(Manifest.permission.RECORD_AUDIO, notice.permission)
        assertEquals("麦克风", notice.label)
        assertTrue(notice.title.contains("麦克风"))
        assertTrue(notice.title.contains("还没有打开"))
        assertTrue(notice.text.contains("采不到声音"))
        assertTrue(notice.text.contains("调试音"))
        assertTrue(notice.canSwitchToDebugTone)
        assertFalse(notice.optional)
        assertEquals(
            StartDecision.NeedsPermissions(listOf(Manifest.permission.RECORD_AUDIO), emptyList()),
            Preparation.decide(deniedInput)
        )

        // 改用调试音：麦克风不再需要，拒绝提示随之消失，可以开始。
        val debugInput = deniedInput.copy(debugTone = true)
        assertTrue(Preparation.screen(debugInput).notices.isEmpty())
        assertEquals(StartDecision.Ready, Preparation.decide(debugInput))

        // 重新授权成功后提示消失，恢复可以开始。
        val grantedInput = deniedInput.copy(granted = setOf(Manifest.permission.RECORD_AUDIO))
        assertTrue(Preparation.screen(grantedInput).notices.isEmpty())
        assertEquals(StartDecision.Ready, Preparation.decide(grantedInput))
    }

    @Test
    fun notificationDenialDoesNotBlockCapture() {
        val input = PreparationInput(
            selection = TransportSelection(ConnectionMode.USB),
            sdk = 34,
            conditions = PreparationConditions(usbConnected = true, usbDebuggingEnabled = true),
            granted = setOf(Manifest.permission.RECORD_AUDIO),
            denied = setOf(Manifest.permission.POST_NOTIFICATIONS)
        )
        assertEquals(StartDecision.Ready, Preparation.decide(input))
        val notice = Preparation.screen(input).notices.single()
        assertEquals(Manifest.permission.POST_NOTIFICATIONS, notice.permission)
        assertTrue(notice.optional)
        assertFalse(notice.canSwitchToDebugTone)
        assertTrue(notice.text.contains("也能采集"))
        // 通知被拒后不会因为点开始采集而反复弹出；重新授权并授予后提示消失。
        assertTrue(Preparation.decide(input).let { it is StartDecision.Ready })
        assertTrue(Preparation.screen(input.copy(granted = setOf(
            Manifest.permission.RECORD_AUDIO,
            Manifest.permission.POST_NOTIFICATIONS
        ))).notices.isEmpty())
    }

    @Test
    fun nearbyDenialAppliesOnlyToTheModesThatNeedIt() {
        val directInput = PreparationInput(
            selection = TransportSelection(ConnectionMode.DIRECT),
            sdk = 37,
            conditions = PreparationConditions(wlanEnabled = true),
            granted = setOf(Manifest.permission.RECORD_AUDIO, LocalNetworkPermission.NAME),
            denied = setOf(Manifest.permission.NEARBY_WIFI_DEVICES)
        )
        val notice = Preparation.screen(directInput).notices.single()
        assertEquals(Manifest.permission.NEARBY_WIFI_DEVICES, notice.permission)
        assertEquals("附近的 Wi-Fi 设备", notice.label)
        assertFalse(notice.optional)
        assertFalse(notice.canSwitchToDebugTone)
        assertTrue(notice.text.contains("无线直连"))
        assertTrue(Preparation.decide(directInput) is StartDecision.NeedsPermissions)

        // 切到不需要它的 Wi-Fi 后不再显示这项拒绝。
        val wifiInput = directInput.copy(selection = TransportSelection(ConnectionMode.WIFI))
        assertTrue(Preparation.screen(wifiInput).notices.isEmpty())

        // Android 12 及以下无线直连使用定位权限。
        val oldDirect = PreparationInput(
            selection = TransportSelection(ConnectionMode.DIRECT),
            sdk = 32,
            conditions = PreparationConditions(wlanEnabled = true),
            granted = setOf(Manifest.permission.RECORD_AUDIO),
            denied = setOf(Manifest.permission.ACCESS_FINE_LOCATION)
        )
        assertTrue(Preparation.screen(oldDirect).notices.single().title.contains("定位"))

        // 一旦授予，即使拒绝记录还在也不再显示。
        val grantedInput = directInput.copy(
            granted = directInput.granted + Manifest.permission.NEARBY_WIFI_DEVICES
        )
        assertTrue(Preparation.screen(grantedInput).notices.isEmpty())
    }
}
