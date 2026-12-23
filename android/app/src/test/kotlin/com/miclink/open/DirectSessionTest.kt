package com.miclink.open

import org.junit.Assert.*
import org.junit.Test

/**
 * Direct 会话演练：驱动真实 [DirectSession] 状态机，手机系统换成 [FakeDirectPlatform]，
 * 时间换成假时钟。旧 DirectAttempt / DirectGoSession / DirectIpReadiness /
 * DirectGroupOwnership / WifiDirectBand 的规则用例都从这里穿过会话入口验证。
 */
class DirectSessionTest {

    private class Harness(fake: FakeDirectPlatform, phoneGo: Boolean) {
        val fake: FakeDirectPlatform = fake
        val readyAddresses = mutableListOf<String>()
        val messages = mutableListOf<String>()
        val failures = mutableListOf<String>()
        val credentials = mutableListOf<DirectGroupCredential>()
        val logs = mutableListOf<String>()
        val session = DirectSession(
            platform = fake,
            phoneGo = phoneGo,
            ready = { address -> readyAddresses.add(address.hostAddress ?: "") },
            message = { text -> messages.add(text) },
            failed = { text -> failures.add(text) },
            groupInfo = { credential -> credentials.add(credential) },
            logSink = { text -> logs.add(text) }
        )

        fun start() = session.start()
        fun close() = session.close()
    }

    private fun harness(phoneGo: Boolean, configure: FakeDirectPlatform.() -> Unit = {}): Harness =
        Harness(FakeDirectPlatform().apply(configure), phoneGo)

    private fun FakeDirectPlatform.configureGoCreate(
        name: String? = "MicLink-GO",
  passphrase: String? = "12345678",
  interfaceName: String? = "p2p-p2p0-0",
  ownerAddress: String? = null,
  withAddress: Boolean = true,
  frequencyMhz: Int? = null
  ) {
  onCreateGroup = { f ->
  f.group = DirectGroupInfo(interfaceName, name, passphrase, ownerAddress, frequencyMhz = frequencyMhz)
            f.connection = DirectConnectionInfo(groupFormed = true, isGroupOwner = true, groupOwnerAddress = null)
            if (withAddress && interfaceName != null) {
                f.addresses = listOf(DirectAddress(interfaceName, "192.168.49.1"))
            }
            DirectActionResult(true, null)
        }
    }

    private fun FakeDirectPlatform.configureJoin(
        peerId: String = "aa",
        ownerAddress: String = peerId,
        interfaceName: String = "p2p-p2p0-0",
        address: String? = "192.168.49.2",
        isGroupOwner: Boolean = false,
        passphrase: String = "pc-secret-1"
    ) {
        peers = listOf(DirectPeer(peerId, "PC-A", true))
        onConnect = { f, _ ->
            f.group = DirectGroupInfo(interfaceName, "PC-GO", passphrase, ownerAddress, 1)
            f.connection = DirectConnectionInfo(
                groupFormed = true,
                isGroupOwner = isGroupOwner,
                groupOwnerAddress = "192.168.49.1"
            )
            f.addresses = if (address != null) listOf(DirectAddress(interfaceName, address)) else emptyList()
            DirectActionResult(true, null)
        }
    }

    // ------------------------------------------------------------------
    // 手机建组（GO）
    // ------------------------------------------------------------------

    @Test fun goCreatesGroupWaitsForGroupAddressThenDeliversOnce() {
        val h = harness(true) {
            staFrequencyValue = 2412
            configureGoCreate(withAddress = false)
        }
        h.start()

        assertEquals(1, h.fake.createGroupCount)
        // 建组成功且组信息已可读：口令非空即可展示，但地址未就绪绝不交付。
        assertEquals(listOf("12345678"), h.credentials.map { it.passphrase })
        assertTrue(h.credentials.single().bandHint.contains("2.4GHz"))
        assertTrue(h.readyAddresses.isEmpty())
        assertTrue(h.failures.isEmpty())

        // 组接口 IPv4 就绪后：单次交付。
        h.fake.addresses = listOf(DirectAddress("p2p-p2p0-0", "192.168.49.1"))
        h.fake.advance(300)
        assertEquals(listOf("192.168.49.1"), h.readyAddresses)
        assertTrue(h.messages.contains("已建组，等待电脑加入并连接"))
        assertEquals(1, h.credentials.size)

        // 重复的系统事件 / 重复巡检不能二次交付，也不能重复发布组凭证。
        repeat(3) { h.fake.emit(DirectSystemEvent.ConnectionChanged) }
        h.fake.advance(90_000)
        assertEquals(1, h.readyAddresses.size)
        assertEquals(1, h.credentials.size)
        assertTrue(h.failures.isEmpty())
    }

    @Test fun goStartsDiscoveryAfterReadyAndStopsOnClose() {
        val h = harness(true) { configureGoCreate() }
        h.start()
        assertEquals(1, h.fake.discoverCount)
        h.session.close()
        assertEquals(1, h.fake.stopDiscoveryCount)
    }

    @Test fun goDiscoveryFailureRetriesAfterDelay() {
        val h = harness(true) {
            configureGoCreate()
            onDiscover = { DirectActionResult(false, 2) }
        }
        h.start()
        assertEquals(1, h.fake.discoverCount)
        h.fake.advance(15_000)
        assertEquals(2, h.fake.discoverCount)
    }

    @Test fun goDiscoveryStoppedBySystemRestartsWhileWaitingForComputer() {
        val h = harness(true) { configureGoCreate() }
        h.start()
        assertEquals(1, h.fake.discoverCount)
        h.fake.emit(DirectSystemEvent.DiscoveryChanged(active = false))
        h.fake.advance(1_000)
        assertEquals(2, h.fake.discoverCount)
        h.session.close()
    }

    @Test fun goStopsDiscoveryWhenComputerConnectsAndIgnoresLaterOffEvents() {
        val h = harness(true) { configureGoCreate() }
        h.start()
        assertEquals(1, h.fake.discoverCount)
        h.session.stopGoDiscoveryForConnectedPeer()
        assertEquals(1, h.fake.stopDiscoveryCount)
        // 系统在 stopDiscovery 后还会补发 DiscoveryChanged(false)；不能把发现重新拉起来。
        h.fake.emit(DirectSystemEvent.DiscoveryChanged(active = false))
        h.fake.emit(DirectSystemEvent.DiscoveryChanged(active = true))
        h.fake.emit(DirectSystemEvent.DiscoveryChanged(active = false))
        h.fake.advance(30_000)
        assertEquals(1, h.fake.discoverCount)
        assertEquals(1, h.fake.stopDiscoveryCount)
        // 重复通知幂等：不能反复调用 stopDiscovery，也不能破坏已停止状态。
        h.session.stopGoDiscoveryForConnectedPeer()
        assertEquals(1, h.fake.stopDiscoveryCount)
        h.session.close()
    }

    @Test fun goResumesDiscoveryAfterComputerDisconnectsWhileWaiting() {
        val h = harness(true) { configureGoCreate() }
        h.start()
        h.session.stopGoDiscoveryForConnectedPeer()
        h.fake.advance(30_000)
        assertEquals(1, h.fake.discoverCount)
        h.session.resumeGoDiscoverability()
        assertEquals(2, h.fake.discoverCount)
        // 恢复后系统再报 inactive，必须重新进入 1s 后重试路径。
        h.fake.emit(DirectSystemEvent.DiscoveryChanged(active = false))
        h.fake.advance(1_000)
        assertEquals(3, h.fake.discoverCount)
        // 已在发现中时重复恢复是幂等的。
        h.session.resumeGoDiscoverability()
        assertEquals(3, h.fake.discoverCount)
        h.session.close()
    }

    @Test fun goCreateAckAloneDoesNotDeliverUntilGroupIsFormedAndAddressReady() {
        val h = harness(true) {
            onCreateGroup = { f ->
                f.group = DirectGroupInfo("p2p0", "MicLink-GO", "12345678", null)
                f.connection = DirectConnectionInfo(groupFormed = false, isGroupOwner = false, groupOwnerAddress = null)
                DirectActionResult(true, null)
            }
        }
        h.start()
        assertEquals(1, h.fake.createGroupCount)
        assertTrue(h.readyAddresses.isEmpty())
        assertTrue(h.credentials.isEmpty())
        h.fake.advance(5_000)
        assertTrue(h.readyAddresses.isEmpty())
        assertTrue(h.failures.isEmpty())

        // 组稍后形成，地址就绪后才交付。
        h.fake.addresses = listOf(DirectAddress("p2p0", "192.168.49.1"))
        h.fake.connection = DirectConnectionInfo(groupFormed = true, isGroupOwner = true, groupOwnerAddress = null)
        h.fake.emit(DirectSystemEvent.ConnectionChanged)
        assertEquals(listOf("192.168.49.1"), h.readyAddresses)
        assertEquals(listOf("12345678"), h.credentials.map { it.passphrase })
    }

    @Test fun existingGroupIsNeverTakenOverOrRemoved() {
        val h = harness(true) {
            group = DirectGroupInfo("p2p0", "Other-Group", "otherpass", null)
        }
        h.start()

        assertEquals(listOf("已有其他直连会话，请先在系统中断开后启动"), h.failures)
        assertEquals(0, h.fake.createGroupCount)
        assertEquals(0, h.fake.removeGroupCount)
        assertTrue(h.credentials.isEmpty())
        assertTrue(h.readyAddresses.isEmpty())

        h.fake.advance(2_999)
        assertFalse(h.fake.channelClosed)
        h.fake.advance(1)
        assertTrue(h.fake.channelClosed)
        assertEquals(1, h.fake.closeChannelCalls)
    }

    @Test fun createGroupFailureEndsSessionWithoutRemovingAnything() {
        val h = harness(true) {
            onCreateGroup = { DirectActionResult(false, 2) }
        }
        h.start()

        assertEquals(1, h.failures.size)
        assertTrue(h.failures.single().startsWith("系统未能建组："))
        assertTrue(h.failures.single().contains("系统繁忙"))
        assertEquals(1, h.fake.createGroupCount)
        assertEquals(0, h.fake.removeGroupCount)
        assertTrue(h.readyAddresses.isEmpty())

        h.fake.advance(3_000)
        assertTrue(h.fake.channelClosed)
    }

    @Test fun goRoleMismatchRejectsAndCleansGroupCreatedByThisSession() {
        val h = harness(true) {
            onCreateGroup = { f ->
                f.group = DirectGroupInfo("p2p0", "Peer-GO", "12345678", null)
                f.connection = DirectConnectionInfo(groupFormed = true, isGroupOwner = false, groupOwnerAddress = "192.168.49.1")
                DirectActionResult(true, null)
            }
        }
        h.start()

        assertEquals(1, h.failures.size)
        assertTrue(h.failures.single().contains("组客户端"))
        assertEquals(1, h.fake.removeGroupCount)
        assertTrue(h.credentials.isEmpty())
        assertTrue(h.readyAddresses.isEmpty())
    }

    @Test fun goCreateWaitHasItsOwnNinetySecondDeadline() {
        val h = harness(true) {
            onCreateGroup = { DirectActionResult(true, null) }
            connection = DirectConnectionInfo(groupFormed = false, isGroupOwner = false, groupOwnerAddress = null)
        }
        h.start()
        h.fake.advance(89_999)
        assertTrue(h.failures.isEmpty())
        h.fake.advance(1)
        assertEquals(listOf("建组超时，请确认已开启 Wi-Fi 且未连接其他直连会话"), h.failures)
    }

    @Test fun goAddressWaitTimesOutAfterTwentySeconds() {
        val h = harness(true) {
            configureGoCreate(withAddress = false)
            // wlan0（路由器/热点）地址即使存在，也绝不能当成组地址。
            addresses = listOf(DirectAddress("wlan0", "192.168.2.4"))
        }
        h.start()
        // 组信息已读出口令，但组接口没有可用 IPv4：先等待，不交付。
        assertEquals(listOf("12345678"), h.credentials.map { it.passphrase })
        assertTrue(h.readyAddresses.isEmpty())

        h.fake.advance(19_999)
        assertTrue(h.failures.isEmpty())
        h.fake.advance(101)
        assertEquals(1, h.failures.size)
        assertTrue(h.failures.single().contains("20 秒内未取得组接口 IPv4"))
        assertTrue(h.readyAddresses.isEmpty())
        // 关闭只移除本会话 createGroup 创建的组。
        assertEquals(1, h.fake.removeGroupCount)
    }

    @Test fun groupAddressMustComeFromP2pGroupInterfaceAndIgnoreUnusableAddresses() {
        val h = harness(true) {
            configureGoCreate(withAddress = false)
            addresses = listOf(
                DirectAddress("wlan0", "192.168.2.4"),
                DirectAddress("p2p-p2p0-0", "127.0.0.1", isLoopback = true),
                DirectAddress("p2p-p2p0-0", "169.254.1.1", isLinkLocal = true),
                DirectAddress("p2p-p2p0-0", "0.0.0.0", isAnyLocal = true),
                DirectAddress("p2p-p2p0-0", "fe80::1", isIpv4 = false),
                DirectAddress("p2p-p2p0-0", "192.168.49.1")
            )
        }
        h.start()
        assertEquals(listOf("192.168.49.1"), h.readyAddresses)
    }

    @Test fun goBandHintUsesActualGroupBandThenRequestedBandThenStaFallback() {
        fun run(sta: Int?, groupFrequency: Int?, requested: Int? = null): Harness {
            val h = harness(true) {
                staFrequencyValue = sta
                requestedGroupFrequencyValue = requested
                configureGoCreate(frequencyMhz = groupFrequency)
            }
            h.start()
            return h
        }

        // 系统回报实际是 2.4GHz：即使手机 STA 在 5GHz，也如实告诉用户已确认 2.4GHz。
        val actual24 = run(5200, 2437)
        assertTrue(actual24.credentials.single().bandHint.contains("已确认在 2.4GHz"))
        assertFalse(actual24.credentials.single().bandHint.contains("5GHz"))
        assertTrue(actual24.messages.none { it.contains("5GHz") })

        // 系统回报实际是 5GHz：实际值优先于请求或 STA 推断。
        val actual5 = run(2412, 5200)
        assertTrue(actual5.credentials.single().bandHint.contains("当前组在 5GHz"))
        assertTrue(actual5.credentials.single().bandHint.contains("重新开始采集"))

        // 系统没有回报实际频率，但平台成功请求 2437：如实说“已优先在 2.4GHz 建组”。
        val pinned = run(5200, null, 2437)
        assertTrue(pinned.credentials.single().bandHint.contains("已优先在 2.4GHz"))
        assertFalse(pinned.credentials.single().bandHint.contains("5GHz"))
        assertTrue(pinned.messages.none { it.contains("5GHz") })

        // 回退路径（旧 Android 或指定频率抛异常）：跟随手机当前 Wi-Fi，只有这时才建议切 2.4GHz。
        val fallback5 = run(5200, null)
        assertTrue(fallback5.credentials.single().bandHint.contains("跟随手机 Wi-Fi（5GHz）"))
        assertTrue(fallback5.credentials.single().bandHint.contains("2.4GHz"))
        assertTrue(fallback5.credentials.single().bandHint.contains("重新开始采集"))
        assertTrue(fallback5.messages.none { it.contains("5GHz") })

        val fallback24 = run(2412, null)
        assertTrue(fallback24.credentials.single().bandHint.contains("2.4GHz"))
        assertFalse(fallback24.credentials.single().bandHint.contains("5GHz"))

        for (unknown in listOf(null, 0, 3000)) {
            val h = run(unknown, null)
            assertTrue(h.credentials.single().bandHint.contains("无法读取建组频段"))
            assertTrue(h.credentials.single().bandHint.contains("2.4GHz"))
        }
    }

    // ------------------------------------------------------------------
    // 组凭证就绪（口令）
    // ------------------------------------------------------------------

    @Test fun credentialRequiresBothGroupNameAndNonEmptyPassphrase() {
        val h = harness(true) {
            configureGoCreate(name = "   ", passphrase = "12345678")
        }
        h.start()
        assertTrue(h.credentials.isEmpty())
        assertEquals(listOf("192.168.49.1"), h.readyAddresses)

        h.fake.group = h.fake.group!!.copy(networkName = "MicLink-GO")
        h.fake.emit(DirectSystemEvent.ConnectionChanged)
        assertEquals(1, h.credentials.size)
        assertEquals("MicLink-GO", h.credentials.single().networkName)
        assertEquals("12345678", h.credentials.single().passphrase)
    }

    @Test fun passphraseArrivingLateIsAwaitedThenPublishedOnce() {
        val h = harness(true) {
            configureGoCreate(passphrase = null)
        }
        h.start()
        assertEquals(listOf("192.168.49.1"), h.readyAddresses)
        assertTrue(h.credentials.isEmpty())

        // 有限等待期内只等不发布。
        h.fake.advance(1_000)
        assertTrue(h.credentials.isEmpty())
        assertFalse(h.messages.any { it.contains("系统未提供口令") })

        // 口令迟到：到达后发布一次。
        h.fake.group = h.fake.group!!.copy(passphrase = "late-pass")
        h.fake.emit(DirectSystemEvent.ConnectionChanged)
        assertEquals(1, h.credentials.size)
        assertEquals("late-pass", h.credentials.single().passphrase)

        // 重复观察不重复发布；也不会在兜底期限触发“未提供口令”。
        repeat(3) { h.fake.emit(DirectSystemEvent.ConnectionChanged) }
        h.fake.advance(10_000)
        assertEquals(1, h.credentials.size)
        assertFalse(h.messages.any { it.contains("系统未提供口令") })
        assertTrue(h.failures.isEmpty())
    }

    @Test fun passphraseNeverArrivingFallsBackExplicitlyAfterBoundedWait() {
        val h = harness(true) {
            configureGoCreate(passphrase = "")
        }
        h.start()
        assertEquals(listOf("192.168.49.1"), h.readyAddresses)
        assertTrue(h.credentials.isEmpty())

        h.fake.advance(4_999)
        assertTrue(h.credentials.isEmpty())
        assertFalse(h.messages.any { it.contains("系统未提供口令") })

        // 有限等待结束：明确说明系统未提供口令，绝不把空串当口令。
        h.fake.advance(1)
        assertEquals(1, h.credentials.size)
        val fallback = h.credentials.single()
        assertEquals("MicLink-GO", fallback.networkName)
        assertNull(fallback.passphrase)
        assertTrue(h.messages.any { it.contains("系统未提供口令") })

        // 不再无限等待：继续观察不会重复发布，也不会有新期限。
        h.fake.advance(60_000)
        repeat(3) { h.fake.emit(DirectSystemEvent.ConnectionChanged) }
        assertEquals(1, h.credentials.size)

        // 若口令最终到达，仅补全一次（不是空串，也不重复）。
        h.fake.group = h.fake.group!!.copy(passphrase = "later-pass")
        h.fake.emit(DirectSystemEvent.ConnectionChanged)
        assertEquals(2, h.credentials.size)
        assertEquals("later-pass", h.credentials.last().passphrase)
        repeat(3) { h.fake.emit(DirectSystemEvent.ConnectionChanged) }
        assertEquals(2, h.credentials.size)
    }

    @Test fun rereadWithPassphraseStillMissingKeepsMissingAndNeverFabricates() {
        val h = harness(true) {
            configureGoCreate(passphrase = null)
        }
        h.start()
        h.fake.advance(5_000)
        assertEquals(1, h.credentials.size)
        assertNull(h.credentials.single().passphrase)
        assertEquals("MicLink-GO", h.credentials.single().networkName)

        h.session.rereadGroupInfo()

        // 系统仍没有给出口令：不发布空串，也不编造另一个“口令”，只明确告知仍未提供。
        assertEquals(1, h.credentials.size)
        assertNull(h.credentials.single().passphrase)
        assertTrue(h.messages.any { it.contains("仍然没有提供口令") })
        assertTrue(h.credentials.none { it.passphrase == "" || it.passphrase?.isBlank() == true })
        h.fake.advance(60_000)
        assertEquals(1, h.credentials.size)
        assertNull(h.credentials.single().passphrase)
        assertTrue(h.failures.isEmpty())
        // 再读取只读系统状态：不重复建组，也不移除任何组。
        assertEquals(1, h.fake.createGroupCount)
        assertEquals(0, h.fake.removeGroupCount)
    }

    @Test fun rereadPublishesTheRealPassphraseOnceAndKeepsItOutOfLogs() {
        val secret = "ReRead-Secret-64"
        val h = harness(true) {
            configureGoCreate(passphrase = null)
        }
        h.start()
        h.fake.advance(5_000)
        assertNull(h.credentials.single().passphrase)

        // 系统后来在组信息里给出了真实口令：再读取一次只读系统，不编造。
        h.fake.group = h.fake.group!!.copy(passphrase = secret)
        h.session.rereadGroupInfo()

        assertEquals(2, h.credentials.size)
        assertEquals("MicLink-GO", h.credentials.last().networkName)
        assertEquals(secret, h.credentials.last().passphrase)
        assertTrue(h.messages.none { it.contains(secret) })
        assertTrue(h.logs.none { it.contains(secret) })

        // 口令没变时再点一次不会重复发布。
        h.session.rereadGroupInfo()
        assertEquals(2, h.credentials.size)
        assertTrue(h.failures.isEmpty())
        assertEquals(1, h.fake.createGroupCount)
        assertEquals(0, h.fake.removeGroupCount)
    }

    @Test fun rereadWithoutCurrentGroupReportsFactAndPublishesNothing() {
        val h = harness(true) {
            configureGoCreate(passphrase = null)
        }
        h.start()
        h.fake.advance(5_000)
        h.fake.group = null
        h.session.rereadGroupInfo()

        assertEquals(1, h.credentials.size)
        assertNull(h.credentials.single().passphrase)
        assertTrue(h.messages.any { it.contains("读不到直连组信息") })
        assertTrue(h.failures.isEmpty())
        assertEquals(1, h.fake.createGroupCount)
        assertEquals(0, h.fake.removeGroupCount)
    }

    @Test fun rereadReturningNoPassphraseDoesNotEraseOneAlreadyAnnounced() {
        val h = harness(true) {
            configureGoCreate(passphrase = "Known-Pass-56")
        }
        h.start()
        assertEquals(1, h.credentials.size)
        assertEquals("Known-Pass-56", h.credentials.single().passphrase)

        h.fake.group = h.fake.group!!.copy(passphrase = null)
        h.session.rereadGroupInfo()

        // 系统这次没读出口令：不得把已拿到的真实口令改成缺失或空口令。
        assertEquals(1, h.credentials.size)
        assertEquals("Known-Pass-56", h.credentials.single().passphrase)
        assertTrue(h.logs.none { it.contains("Known-Pass-56") })
        assertTrue(h.failures.isEmpty())
    }

    @Test fun rereadCallbackArrivingAfterCloseCannotPublishOrReviveSession() {
        val secret = "Closed-Late-Secret-77"
        val h = harness(true) {
            configureGoCreate(passphrase = null)
        }
        h.start()
        h.fake.advance(5_000)
        assertEquals(1, h.credentials.size)

        h.fake.deferCallbacks = true
        h.fake.group = h.fake.group!!.copy(passphrase = secret)
        h.session.rereadGroupInfo()
        assertEquals(1, h.fake.pendingCount)
        h.session.close()
        h.fake.runAllPending()

        // 关闭后迟到的再读取回调不能把口令带进界面，也不能复活旧会话。
        assertEquals(1, h.credentials.size)
        assertNull(h.credentials.single().passphrase)
        assertTrue(h.logs.none { it.contains(secret) })
        assertTrue(h.failures.isEmpty())
        h.fake.emit(DirectSystemEvent.ConnectionChanged)
        assertEquals(1, h.readyAddresses.size)
        // 关闭只移除本次 createGroup 创建、归属可确认的组。
        assertEquals(1, h.fake.removeGroupCount)
        h.fake.advance(3_000)
        assertTrue(h.fake.channelClosed)
    }

    @Test fun logsAndMessagesNeverContainThePassphrase() {
        val goSecret = "GoSecret-Pass-987"
        val go = harness(true) {
            configureGoCreate(passphrase = goSecret)
        }
        go.start()
        assertEquals(goSecret, go.credentials.single().passphrase)
        assertTrue(go.logs.isNotEmpty())
        assertTrue(go.logs.none { it.contains(goSecret) })
        assertTrue(go.messages.none { it.contains(goSecret) })

        val joinSecret = "JoinSecret-Pass-654"
        val join = harness(false) {
            configureJoin(passphrase = joinSecret)
        }
        join.start()
        join.session.connect("aa")
        assertEquals(listOf("192.168.49.2"), join.readyAddresses)
        assertTrue(join.credentials.isEmpty())
        assertTrue(join.logs.none { it.contains(joinSecret) })
        assertTrue(join.messages.none { it.contains(joinSecret) })
    }

    // ------------------------------------------------------------------
    // 手机加入电脑组（PC 为 GO）
    // ------------------------------------------------------------------

    @Test fun joinDiscoversConnectsAndDeliversOnce() {
        val h = harness(false) {
            configureJoin(passphrase = "JoinSecret-Pass-654")
            peers = listOf(DirectPeer("bb", "Phone-B", false), DirectPeer("aa", "PC-A", true))
        }
        h.start()

        assertEquals(1, h.fake.discoverCount)
        assertTrue(h.session.isDiscovering)
        assertTrue(h.messages.any { it.contains("正在搜索电脑") })
        // 组主优先、名称排序；会话可以按 peer id 连接。
        assertEquals(listOf("aa", "bb"), h.session.peers.map { it.id })

        h.session.connect("aa")
        assertEquals(listOf("aa"), h.fake.connectCalls)
        assertEquals(listOf("192.168.49.2"), h.readyAddresses)
        assertTrue(h.messages.contains("正在连接所选电脑，请在电脑确认本手机的请求"))
        assertTrue(h.messages.contains("已加入电脑直连组，等待音频会话"))
        assertFalse(h.session.isConnecting)
        assertTrue(h.credentials.isEmpty())

        repeat(3) { h.fake.emit(DirectSystemEvent.ConnectionChanged) }
        h.fake.advance(90_000)
        assertEquals(1, h.readyAddresses.size)
        assertTrue(h.failures.isEmpty())

        // 关闭：停止自己的搜索，并移除可确认归属的joined组（接口一致）。
        h.session.close()
        assertEquals(1, h.fake.stopDiscoveryCount)
        assertEquals(1, h.fake.removeGroupCount)
        assertFalse(h.session.isDiscovering)
        assertTrue(h.logs.none { it.contains("JoinSecret-Pass-654") })
    }

    @Test fun joinForeignGroupIsRejectedAndNeverRemoved() {
        val h = harness(false) {
            configureJoin(peerId = "aa", ownerAddress = "bb")
        }
        h.start()
        h.session.connect("aa")

        assertEquals(1, h.failures.size)
        assertTrue(h.failures.single().contains("不属于所选电脑"))
        assertEquals(1, h.fake.cancelConnectCount)
        assertEquals(0, h.fake.removeGroupCount)
        assertTrue(h.readyAddresses.isEmpty())
    }

    @Test fun joinRoleMismatchRejectsAndCleansAttributableGroup() {
        val h = harness(false) {
            configureJoin(peerId = "aa", ownerAddress = "aa", isGroupOwner = true)
        }
        h.start()
        h.session.connect("aa")

        assertEquals(1, h.failures.size)
        assertTrue(h.failures.single().contains("组主"))
        assertEquals(1, h.fake.cancelConnectCount)
        assertEquals(1, h.fake.removeGroupCount)
        assertTrue(h.readyAddresses.isEmpty())
    }

    @Test fun joinCloseCancelsUnfinishedConnectionAndStopsOwnDiscovery() {
        val h = harness(false) {
            configureJoin(address = null)
            peers = listOf(DirectPeer("aa", "PC-A", true))
            onConnect = { _, _ -> DirectActionResult(true, null) } // 连接请求被接受，但组尚未形成
        }
        h.start()
        h.session.connect("aa")
        assertTrue(h.session.isConnecting)
        assertTrue(h.readyAddresses.isEmpty())

        h.fake.deferCallbacks = true
        h.session.close()
        assertEquals(1, h.fake.cancelConnectCount)
        assertEquals(1, h.fake.stopDiscoveryCount)
        assertFalse(h.session.isConnecting)
        assertFalse(h.session.isDiscovering)

        // 取消后的迟到回调没有组可清理，也不移除任何组。
        h.fake.runAllPending()
        assertEquals(0, h.fake.removeGroupCount)

        h.fake.advance(3_000)
        assertTrue(h.fake.channelClosed)
    }

    @Test fun joinAddressWaitStartsWhenGroupFormsAndTimesOutAtTwentySeconds() {
        val h = harness(false) {
            peers = listOf(DirectPeer("aa", "PC-A", true))
            onConnect = { _, _ -> DirectActionResult(true, null) }
            connection = DirectConnectionInfo(groupFormed = false, isGroupOwner = false, groupOwnerAddress = null)
        }
        h.start()
        h.session.connect("aa")
        // 连接请求已接受但组未形成：地址期限还没开始。
        h.fake.advance(10_000)
        assertTrue(h.failures.isEmpty())

        // 组形成但组接口没有 IPv4：从组形成起算 20 秒。
        h.fake.group = DirectGroupInfo("p2p-p2p0-0", "PC-GO", "pc-secret-1", "aa", 1)
        h.fake.connection = DirectConnectionInfo(groupFormed = true, isGroupOwner = false, groupOwnerAddress = "192.168.49.1")
        h.fake.emit(DirectSystemEvent.ConnectionChanged)
        h.fake.advance(19_999)
        assertTrue(h.failures.isEmpty())
        h.fake.advance(101)
        assertEquals(1, h.failures.size)
        assertTrue(h.failures.single().contains("20 秒内未取得本机 IPv4"))
        assertTrue(h.readyAddresses.isEmpty())
        // 未加入成功就关闭：取消连接并清理可确认归属的组。
        assertEquals(1, h.fake.cancelConnectCount)
        assertEquals(1, h.fake.removeGroupCount)
    }

    @Test fun joinCloseReleasesJoinedGroupWhenInterfaceKnownEvenIfOwnerIsMasked() {
        val h = harness(false) {
            configureJoin(peerId = "aa", ownerAddress = "02:00:00:00:00:00")
        }
        h.start()
        h.session.connect("aa")
        assertEquals(listOf("192.168.49.2"), h.readyAddresses)
        assertTrue(h.failures.isEmpty())

        h.session.close()
        assertEquals(1, h.fake.removeGroupCount)
    }

    @Test fun lateJoinAfterCancelNeedsPositiveOwnerEvidence() {
        fun lateJoin(owner: String): Harness {
            val h = harness(false) {
                peers = listOf(DirectPeer("aa", "PC-A", true))
                onConnect = { _, _ -> DirectActionResult(true, null) }
                connection = DirectConnectionInfo(groupFormed = false, isGroupOwner = false, groupOwnerAddress = null)
            }
            h.start()
            h.session.connect("aa")
            h.fake.deferCallbacks = true
            h.session.close()
            // 关闭后组才出现（取消后的迟到加入）。
            h.fake.group = DirectGroupInfo("p2p0", "PC-GO", "pc-secret-1", owner, 1)
            h.fake.runAllPending()
            return h
        }

        // 平台屏蔽了 owner（全零/无正面证据）：不得移除。
        assertEquals(0, lateJoin("02:00:00:00:00:00").fake.removeGroupCount)
        assertEquals(0, lateJoin("").fake.removeGroupCount)
        // owner 与所选电脑一致（忽略大小写）：可确认归属，可移除。
        assertEquals(1, lateJoin("AA").fake.removeGroupCount)
        assertEquals(1, lateJoin("aa").fake.removeGroupCount)
    }

    // ------------------------------------------------------------------
    // 关闭、归属与迟到回调
    // ------------------------------------------------------------------

    @Test fun goCloseRemovesOnlyTheGroupCreatedByThisSession() {
        // 本会话创建、未记录接口：当前组是唯一候选，可移除。
        val noInterface = harness(true) {
            onCreateGroup = { f ->
                f.group = DirectGroupInfo("p2p0", "MicLink-GO", "12345678", null)
                f.connection = DirectConnectionInfo(groupFormed = false, isGroupOwner = false, groupOwnerAddress = null)
                DirectActionResult(true, null)
            }
        }
        noInterface.start()
        noInterface.close()
        assertEquals(1, noInterface.fake.removeGroupCount)

        // 记录过接口后，接口变了（被其它会话占用）就不得移除。
        val reusedInterface = harness(true) {
            configureGoCreate(withAddress = false)
        }
        reusedInterface.start()
        reusedInterface.fake.group = DirectGroupInfo("p2p1", "MicLink-GO", "12345678", null)
        reusedInterface.close()
        assertEquals(0, reusedInterface.fake.removeGroupCount)
    }

    @Test fun closeKeepsChannelForAboutThreeSecondsThenReleases() {
        val h = harness(true) {
            configureGoCreate()
        }
        h.start()
        assertFalse(h.fake.channelClosed)
        h.session.close()
        assertFalse(h.fake.channelClosed)
        h.fake.advance(2_999)
        assertFalse(h.fake.channelClosed)
        h.fake.advance(1)
        assertTrue(h.fake.channelClosed)
        assertEquals(1, h.fake.closeChannelCalls)
        // 关闭后释放巡检/期限计划，不再有遗留任务。
        assertEquals(0, h.fake.liveScheduled())
    }

    @Test fun lateCallbackAfterCloseCannotDeliverOrFail() {
        val h = harness(true) {
            configureGoCreate()
            deferCallbacks = true
        }
        h.start()
        assertEquals(1, h.fake.openCount)
        // requestGroupInfo(existing) -> createGroup -> createGroup ack -> inspect(connectionInfo)
        h.fake.runNext()
        h.fake.runNext()
        h.fake.runNext()
        assertTrue(h.readyAddresses.isEmpty())
        assertTrue(h.credentials.isEmpty())

        // 关闭会让尚未到达的地址/组回调失效。
        h.session.close()
        h.fake.runAllPending()
        assertTrue(h.readyAddresses.isEmpty())
        assertTrue(h.failures.isEmpty())
        assertTrue(h.credentials.isEmpty())
        // 关闭后迟到的系统事件也不能复活会话。
        h.fake.emit(DirectSystemEvent.ConnectionChanged)
        h.fake.emit(DirectSystemEvent.PeersChanged)
        h.fake.emit(DirectSystemEvent.WifiDisabled)
        assertTrue(h.readyAddresses.isEmpty())
        assertTrue(h.failures.isEmpty())
        h.fake.advance(3_000)
        assertTrue(h.fake.channelClosed)
    }

    @Test fun duplicateCallbacksCannotDeliverTwiceOrPublishTwice() {
        val h = harness(true) {
            configureGoCreate()
            duplicateCallbacks = true
        }
        h.start()
        assertEquals(listOf("192.168.49.1"), h.readyAddresses)
        assertEquals(1, h.readyAddresses.size)
        assertEquals(1, h.credentials.size)
        assertTrue(h.failures.isEmpty())
    }
}
