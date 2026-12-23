package com.miclink.open

import java.io.Closeable
import java.net.InetAddress
import java.util.concurrent.atomic.AtomicLong

/**
 * 唯一的 Wi-Fi Direct 会话：手机建组（GO）与手机加入电脑组（PC 为 GO）两条方向
 * 共用同一套前置检查、系统注册、方向流程、地址等待、一次性就绪交付、断线检测、
 * 取消/关闭、组归属与清理规则。
 *
 * 与手机系统打交道的部分全部经 [DirectPlatform]：生产用 [AndroidDirectPlatform]，
 * 测试用假手机系统 + 假时钟。旧的 DirectAttempt / DirectGoSession / DirectIpReadiness /
 * DirectGroupOwnership / WifiDirectBand 规则均收在本类内部，不再是测试的主要接缝。
 */
class DirectSession(
    private val platform: DirectPlatform,
    private val phoneGo: Boolean,
    private val ready: (InetAddress) -> Unit,
    private val message: (String) -> Unit,
    private val failed: (String) -> Unit,
    private val groupInfo: (DirectGroupCredential) -> Unit = {},
    private val logSink: (String) -> Unit = {}
) : Closeable {
    companion object {
        private val ids = AtomicLong()

        /** 组形成后等待真实组接口 IPv4（DHCP）的期限。 */
        private const val IP_TIMEOUT_MS = 20_000L
        /** 建组 / 连接等待系统回应的期限。 */
        private const val START_DEADLINE_MS = 90_000L
        /** 未就绪时的地址巡检间隔。 */
        private const val INSPECT_RETRY_MS = 300L
        /** 发现被系统停止后，手机加入方向重新发起搜索的延迟。 */
        private const val REDISCOVER_DELAY_MS = 15_000L
        /** 手机 GO 等待电脑期间发现停止后的快速续发延迟。 */
        private const val GO_REDISCOVER_DELAY_MS = 1_000L
        /** 关闭后通道保留时间（让清理回调有机会完成），随后释放。 */
        private const val CHANNEL_RELEASE_MS = 3_000L
        /** 组名已出现但系统尚未给出口令时的有限额外等待。 */
        private const val PASSPHRASE_WAIT_MS = 5_000L
        private const val OWNER_MASK = "02:00:00:00:00:00"
    }

    private enum class Phase { IDLE, CHECKING_EXISTING, CREATING, DISCOVERING, CONNECTING, WAITING_IP, READY, CLOSED }

    private enum class Band { TWO_GHZ, FIVE_GHZ, UNKNOWN }

    private val attemptId = ids.incrementAndGet()
    private val born = platform.now()

    private var phase = Phase.IDLE
    private var closed = false
    private var opened = false
    private var channelReleased = false

    /** 每次巡检递增；旧巡检的迟到回调因 token 不匹配而被忽略。 */
    private var inspection = 0L
    private var inspecting = false
    private var prepared = false
    private var discoveryRequested = false
    private var selectedPeer: String? = null
    private var joinedInterface: String? = null
    private var createdInSession = false
    private var createdInterface: String? = null
    private var delivered = false
    private var ipStartedAt: Long? = null
    private var lastSnapshot = ""

    private var bandHint = ""
    private var credentialName: String? = null
    private var credentialPublishedName: String? = null
    private var credentialPublishedWithPassphrase = false
    private var passphraseScheduled = false

    private var startDeadline: DirectTask? = null
    private var retryTask: DirectTask? = null
    private var rediscoverTask: DirectTask? = null
    private var goDiscoveryTask: DirectTask? = null
    private var passphraseTask: DirectTask? = null
    private var releaseTask: DirectTask? = null
    private var goDiscoveryRequested = false
    private var goDiscoveryNeeded = false

    /** 手机加入方向：当前搜索到的电脑（按组主优先、名称排序）。 */
    var peers: List<DirectPeer> = emptyList()
        private set
    var isDiscovering = false
        private set
    var isConnecting = false
        private set

    private fun log(text: String) =
        logSink("attempt=$attemptId +${platform.now() - born}ms phase=$phase $text")

    private fun snapshot(text: String) {
        if (text != lastSnapshot) {
            lastSnapshot = text
            log(text)
        }
    }

    // ------------------------------------------------------------------
    // 生命周期
    // ------------------------------------------------------------------

    fun start() {
        if (closed || phase != Phase.IDLE) return
        if (!platform.supportsWifiDirect) {
            fail("本手机不支持无线直连")
            return
        }
        if (!platform.wifiEnabled) {
            fail("请先开启 Wi-Fi，无需开启热点或连接路由器")
            return
        }
        try {
            if (!platform.open(::onSystemEvent)) {
                fail("无法访问无线直连服务")
                return
            }
            opened = true
            phase = Phase.CHECKING_EXISTING
            log("starting sdk=${platform.sdk} phoneGo=$phoneGo")
            if (phoneGo) {
                log("starting GO path staFreq=${platform.staFrequencyMhz()}MHz")
            }
            platform.requestGroupInfo { existing ->
                if (closed || phase != Phase.CHECKING_EXISTING) return@requestGroupInfo
                if (existing != null) {
                    // 既有组不接管：失败并关闭，且清理时不会移除它。
                    fail("已有其他直连会话，请先在系统中断开后启动")
                    return@requestGroupInfo
                }
                if (phoneGo) {
                    phase = Phase.CREATING
                    createGroup()
                } else {
                    prepared = true
                    phase = Phase.DISCOVERING
                    discover()
                }
            }
        } catch (_: SecurityException) {
            fail("请授予附近 Wi-Fi 设备权限；旧版 Android 还需定位权限及定位开关")
        } catch (e: RuntimeException) {
            fail("无线直连启动失败：${e.message}")
        }
    }

    private fun createGroup() {
        if (closed) return
        startDeadline?.cancel()
        startDeadline = platform.schedule(START_DEADLINE_MS) {
            fail("建组超时，请确认已开启 Wi-Fi 且未连接其他直连会话")
        }
        try {
            platform.createGroup { result ->
                if (closed || phase != Phase.CREATING) return@createGroup
                if (result.success) {
                    log("createGroup accepted by system; waiting for group owner role")
                    createdInSession = true
                    ipStartedAt = platform.now()
                    phase = Phase.WAITING_IP
                    message("已发起建组，正在等待组接口就绪…")
                    inspect()
                } else {
                    fail("系统未能建组：${reasonText(result.reason)}；请检查 Wi-Fi 与既有直连会话")
                }
            }
        } catch (_: SecurityException) {
            fail("建组权限已被撤销")
        } catch (e: RuntimeException) {
            fail("建组失败：${e.message}")
        }
    }

    /**
     * 手机 GO 建组后保持 Wi-Fi Direct 可发现，供 Windows AEP/GC 搜索。
     * Android 10 没有公开的 startListening，使用 discoverPeers；发现失败时延迟重试，
     * 不在普通 WPA2 加入路径中改变任何行为。
     */
    private fun makeGoDiscoverable() {
        if (!phoneGo || closed || !delivered || !goDiscoveryNeeded) return
        goDiscoveryRequested = true
        try {
            platform.discoverPeers { result ->
                if (closed || !phoneGo || !delivered || !goDiscoveryNeeded) return@discoverPeers
                if (result.success) {
                    log("GO peer discovery started")
                } else {
                    log("GO peer discovery failed reason=${result.reason}")
                    scheduleGoRediscover()
                }
            }
        } catch (_: SecurityException) {
            log("GO peer discovery permission denied")
            scheduleGoRediscover()
        } catch (e: RuntimeException) {
            log("GO peer discovery unavailable: ${e.javaClass.simpleName}")
            scheduleGoRediscover()
        }
    }

    private fun scheduleGoRediscover(delayMs: Long = REDISCOVER_DELAY_MS) {
        if (!phoneGo || closed || !delivered || !goDiscoveryNeeded) return
        goDiscoveryTask?.cancel()
        goDiscoveryTask = platform.schedule(delayMs) {
            goDiscoveryTask = null
            if (!closed && phoneGo && delivered && goDiscoveryNeeded) makeGoDiscoverable()
        }
    }

    /**
     * 电脑已连上控制通道：已经不再需要 GO 的 Wi‑Fi Direct 可发现性。
     *
     * discoverPeers 在 GO 上会让系统持续做 P2P Search（扫描 + 周期性短监听），
     * 每次离信道约 200ms，会周期性打断 2.4GHz 组内音频数据面。这里在首个
     * 电脑客户端接入时关掉发现，并让迟到的发现回调/系统事件不再把它重启。
     */
    fun stopGoDiscoveryForConnectedPeer() {
        if (!phoneGo || closed || !delivered || !goDiscoveryNeeded) return
        goDiscoveryNeeded = false
        goDiscoveryTask?.cancel()
        goDiscoveryTask = null
        if (goDiscoveryRequested) {
            try {
                platform.stopDiscovery()
            } catch (_: RuntimeException) {
                // Discovery already stopped / channel gone.
            }
            log("GO peer discovery stopped: computer connected")
        }
    }

    /** 电脑连接已清理、手机仍在等待：恢复 GO 可发现性，供下一次 WPS/直连加入。 */
    fun resumeGoDiscoverability() {
        if (!phoneGo || closed || !delivered || goDiscoveryNeeded) return
        goDiscoveryNeeded = true
        log("GO peer discovery resumed: waiting for computer")
        makeGoDiscoverable()
    }

    // ------------------------------------------------------------------
    // 手机加入电脑组：发现 / 连接 / 取消
    // ------------------------------------------------------------------

    fun discover() {
        if (phoneGo || closed || !prepared || selectedPeer != null) return
        if (isDiscovering) {
            refreshPeers()
            return
        }
        rediscoverTask?.cancel()
        rediscoverTask = null
        discoveryRequested = true
        try {
            platform.discoverPeers { result ->
                if (closed || selectedPeer != null) return@discoverPeers
                if (result.success) {
                    isDiscovering = true
                    message("正在搜索电脑，请先在 Windows 点击“等待连接”，然后在下面选择电脑")
                    refreshPeers()
                } else {
                    isDiscovering = false
                    message("搜索未启动：${reasonText(result.reason)}；可点击重新搜索")
                }
            }
        } catch (_: SecurityException) {
            fail("搜索权限不足，请检查附近 Wi-Fi 设备权限、定位权限及定位开关")
        } catch (e: RuntimeException) {
            fail("搜索失败：${e.message}")
        }
    }

    private fun refreshPeers() {
        if (phoneGo || closed) return
        try {
            platform.requestPeers { found ->
                if (closed) return@requestPeers
                peers = found
                    .take(64)
                    .map {
                        DirectPeer(
                            it.id,
                            it.name.takeIf(String::isNotBlank) ?: "未命名设备",
                            it.groupOwner
                        )
                    }
                    .sortedWith(compareByDescending<DirectPeer> { it.groupOwner }.thenBy { it.name })
                log("peers=${peers.size} groupOwners=${peers.count { it.groupOwner }}")
            }
        } catch (_: SecurityException) {
            fail("获取附近设备的权限已被撤销")
        } catch (e: RuntimeException) {
            fail("获取附近设备失败：${e.message}")
        }
    }

    fun connect(id: String) {
        if (phoneGo || closed || !prepared || selectedPeer != null) return
        if (peers.none { it.id == id }) {
            log("selected peer is no longer in current discovery results")
            return
        }
        log("selected peer groupOwner=${peers.first { it.id == id }.groupOwner}; submitting connect without explicit stopDiscovery")
        val started = platform.now()
        selectedPeer = id
        isConnecting = true
        isDiscovering = false
        phase = Phase.CONNECTING
        rediscoverTask?.cancel()
        rediscoverTask = null
        startDeadline?.cancel()
        startDeadline = platform.schedule(START_DEADLINE_MS) {
            fail("连接电脑超时，请检查电脑是否处于等待状态及两端系统配对提示")
        }
        message("正在连接所选电脑，请在电脑确认本手机的请求")
        try {
            platform.connect(id) { result ->
                if (closed) return@connect
                if (result.success) {
                    log("connect request accepted by system; waiting for group")
                    inspect()
                } else {
                    log("connect initiation rejected reason=${result.reason} elapsedMs=${platform.now() - started}")
                    fail("系统未接受连接请求：${reasonText(result.reason)}；请复制两端日志")
                }
            }
        } catch (_: SecurityException) {
            fail("连接权限已被撤销")
        } catch (e: RuntimeException) {
            fail("连接失败：${e.message}")
        }
    }

    /**
     * 手机建组后的显式「再读取一次」：只重新读取系统当前的组信息，不建组、不改角色、
     * 不动配对或持久组。系统这次给出口令就发布真实口令；仍然没有就明确说仍未提供，
     * 绝不用空串或编造值填充。关闭后才到的回调直接丢弃。
     */
    fun rereadGroupInfo() {
        if (!phoneGo || closed || !createdInSession) return
        if (phase != Phase.WAITING_IP && phase != Phase.READY) return
        try {
            platform.requestGroupInfo { group ->
                if (closed) return@requestGroupInfo
                if (group == null || group.networkName.isNullOrBlank()) {
                    log("reread: group info unavailable")
                    message("当前读不到直连组信息，请停止后重新建组")
                    return@requestGroupInfo
                }
                observeCredential(group, reread = true)
            }
        } catch (_: SecurityException) {
            message("读取直连组需要附近 Wi-Fi 设备权限，请检查权限后再试")
        } catch (e: RuntimeException) {
            message("读取直连组失败：${e.message}")
        }
    }

    // ------------------------------------------------------------------
    // 系统事件
    // ------------------------------------------------------------------

    private fun onSystemEvent(event: DirectSystemEvent) {
        if (closed) return
        when (event) {
            DirectSystemEvent.WifiDisabled ->
                fail("无线直连已关闭，请开启 Wi-Fi 后重试")
            DirectSystemEvent.ChannelLost ->
                fail("无线直连服务已断开，请重新启动")
            DirectSystemEvent.PeersChanged ->
                if (!phoneGo) refreshPeers()
            DirectSystemEvent.ConnectionChanged ->
                if (canInspect()) inspect()
            is DirectSystemEvent.DiscoveryChanged -> {
                log("discovery active=${event.active}")
                if (phoneGo) {
                    if (!event.active && goDiscoveryNeeded) scheduleGoRediscover(GO_REDISCOVER_DELAY_MS)
                    return
                }
                isDiscovering = event.active
                if (!event.active && selectedPeer == null && prepared) {
                    rediscoverTask?.cancel()
                    rediscoverTask = platform.schedule(REDISCOVER_DELAY_MS) {
                        if (!closed && prepared && selectedPeer == null) discover()
                    }
                }
            }
        }
    }

    // ------------------------------------------------------------------
    // 地址 / 组巡检
    // ------------------------------------------------------------------

    private fun canInspect(): Boolean =
        !closed && (phase == Phase.WAITING_IP || phase == Phase.READY ||
            (!phoneGo && phase == Phase.CONNECTING))

    private fun inspect() {
        if (closed || inspecting || !canInspect()) return
        inspecting = true
        val token = ++inspection
        retryTask?.cancel()
        retryTask = null
        try {
            platform.requestConnectionInfo { info ->
                if (closed || token != inspection || !inspecting) return@requestConnectionInfo
                snapshot("connectionInfo groupFormed=${info.groupFormed} isGroupOwner=${info.isGroupOwner} goAddress=${info.groupOwnerAddress}")
                if (!info.groupFormed) {
                    finishInspection(token)
                    if (delivered) {
                        fail(
                            if (phoneGo) "直连组已断开，请停止后重新建组"
                            else "电脑直连网络已断开，请停止后重新选择电脑"
                        )
                    }
                    return@requestConnectionInfo
                }
                if (phoneGo) {
                    if (!info.isGroupOwner) {
                        // 系统把手机判成组客户端：与 GO 方向不符，清理并报错。
                        finishInspection(token)
                        fail("系统本次把手机分配为组客户端，与此方向不一致；请停止后检查旧直连配对记录")
                        return@requestConnectionInfo
                    }
                    platform.requestGroupInfo { group ->
                        if (closed || token != inspection || !inspecting) return@requestGroupInfo
                        handleGoGroup(token, group)
                    }
                } else {
                    if (ipStartedAt == null) ipStartedAt = platform.now()
                    if (phase == Phase.CONNECTING) phase = Phase.WAITING_IP
                    platform.requestGroupInfo { group ->
                        if (closed || token != inspection || !inspecting) return@requestGroupInfo
                        handleJoinGroup(token, info, group)
                    }
                }
            }
        } catch (_: SecurityException) {
            finishInspection(token)
            fail("无线直连权限已被撤销")
        } catch (e: RuntimeException) {
            finishInspection(token)
            fail("读取直连组失败：${e.message}")
        }
    }

    private fun handleGoGroup(token: Long, group: DirectGroupInfo?) {
        if (group == null) {
            snapshot("groupInfo=null after groupFormed (GO)")
            if (ipTimedOut()) {
                finishInspection(token)
                fail("已建组，但系统未提供组接口，请复制日志")
            } else {
                retryInspection(token)
            }
            return
        }
        bandHint = goBandHint(group.frequencyMhz)
        observeCredential(group)
        if (!delivered) createdInterface = group.interfaceName
        val address = platform.groupIpv4(group.interfaceName)
        if (address == null) {
            if (delivered) {
                finishInspection(token)
                fail("直连网络的本机 IPv4 已丢失，请停止后重新建组")
                return
            }
            snapshot("waiting group IPv4 interface=${group.interfaceName}")
            if (ipTimedOut()) {
                finishInspection(token)
                fail("已建组，但 20 秒内未取得组接口 IPv4（DHCP），请复制日志")
            } else {
                retryInspection(token)
            }
            return
        }
        if (delivered) {
            finishInspection(token)
            return
        }
        delivered = true
        finishInspection(token)
        startDeadline?.cancel()
        startDeadline = null
        log("group owner ready interface=${group.interfaceName} local=$address; IPv4 ready")
        deliverReady(address)
        if (!closed) message("已建组，等待电脑加入并连接")
        goDiscoveryNeeded = true
        makeGoDiscoverable()
    }

    private fun handleJoinGroup(token: Long, info: DirectConnectionInfo, group: DirectGroupInfo?) {
        if (group == null) {
            if (delivered) {
                finishInspection(token)
                fail("直连组信息已丢失，请停止后重新连接")
                return
            }
            snapshot("groupInfo=null after groupFormed")
            if (ipTimedOut()) {
                finishInspection(token)
                fail("直连组已形成，但系统未提供组接口，请复制日志")
            } else {
                retryInspection(token)
            }
            return
        }
        log("groupInfo role=${if (info.isGroupOwner) "GO" else "GC"} interface=${group.interfaceName} clients=${group.clientCount} ownerMatches=${selectedPeer.equals(group.ownerAddress, true)}")
        if (foreign(selectedPeer, group.ownerAddress)) {
            finishInspection(token)
            fail("当前直连组不属于所选电脑，请先检查系统中的其他直连会话")
            return
        }
        joinedInterface = group.interfaceName
        if (info.isGroupOwner) {
            finishInspection(token)
            fail("系统本次把手机分配为组主，与此实验方向不一致；请停止后检查这对设备的旧直连配对记录")
            return
        }
        val address = platform.groupIpv4(group.interfaceName)
        if (address == null) {
            if (delivered) {
                finishInspection(token)
                fail("直连网络的本机 IPv4 已丢失，请停止后重新连接")
                return
            }
            snapshot("waiting IPv4 interface=${group.interfaceName}")
            if (ipTimedOut()) {
                finishInspection(token)
                fail("直连组已形成，但 20 秒内未取得本机 IPv4（DHCP），请复制日志")
            } else {
                retryInspection(token)
            }
            return
        }
        if (delivered) {
            finishInspection(token)
            return
        }
        delivered = true
        finishInspection(token)
        startDeadline?.cancel()
        startDeadline = null
        isConnecting = false
        log("group joined role=client interface=${group.interfaceName} local=$address; IPv4 ready")
        deliverReady(address)
        if (!closed) message("已加入电脑直连组，等待音频会话")
    }

    private fun retryInspection(token: Long) {
        if (token != inspection) return
        finishInspection(token)
        retryTask = platform.schedule(INSPECT_RETRY_MS) {
            if (!closed) inspect()
        }
    }

    /** 结束本次巡检并使它的任何迟到/重复回调失效。 */
    private fun finishInspection(token: Long) {
        if (token != inspection) return
        inspecting = false
        inspection++
        retryTask?.cancel()
        retryTask = null
    }

    private fun ipTimedOut(): Boolean {
        if (delivered) return false
        if (phase != Phase.WAITING_IP) return false
        val started = ipStartedAt ?: return false
        return platform.now() - started >= IP_TIMEOUT_MS
    }

    private fun deliverReady(address: String) {
        try {
            ready(InetAddress.getByName(address))
        } catch (e: Exception) {
            fail("无法解析直连地址：$address")
        }
    }

    // ------------------------------------------------------------------
    // 组凭证（仅手机建组）：组名 + 非空口令才发布；有限等待后明确兜底
    // ------------------------------------------------------------------

    private fun observeCredential(group: DirectGroupInfo, reread: Boolean = false) {
        val name = group.networkName?.takeIf { it.isNotBlank() } ?: return
        credentialName = name
        val pass = group.passphrase?.takeIf { it.isNotBlank() }
        if (pass != null) {
            passphraseTask?.cancel()
            passphraseTask = null
            passphraseScheduled = false
            if (credentialPublishedName == name && credentialPublishedWithPassphrase) {
                if (reread) log("reread: credential unchanged ssid=$name")
                return
            }
            credentialPublishedName = name
            credentialPublishedWithPassphrase = true
            // 日志只记 SSID 与频段提示，绝不记录口令。
            log((if (reread) "reread group announced" else "group announced") + " ssid=$name band=$bandHint")
            groupInfo(DirectGroupCredential(name, pass, bandHint))
            return
        }
        if (reread) {
            if (credentialPublishedName == name) {
                if (credentialPublishedWithPassphrase) {
                    // 已经发布过真实口令：系统这次没读出来，也不能把已知口令改成缺失。
                    log("reread: passphrase absent now; keeping announced credential ssid=$name")
                    return
                }
                log("reread: passphrase still unavailable ssid=$name")
                message("系统仍然没有提供口令，请到手机的 设置 › WLAN › 高级 › 无线直连 里查看这次建组的密码。")
                return
            }
            // 显式再读取仍拿不到口令：立刻给出缺失结论（有限等待不再延长），绝不伪造。
            passphraseTask?.cancel()
            passphraseTask = null
            passphraseScheduled = false
            credentialPublishedName = name
            credentialPublishedWithPassphrase = false
            log("reread: passphrase unavailable ssid=$name")
            message("系统未提供口令，请在手机 设置 › WLAN › 高级 › 无线直连 中查看这次建组的密码")
            groupInfo(DirectGroupCredential(name, null, bandHint))
            return
        }
        if (credentialPublishedName == name) return
        if (passphraseScheduled) return
        passphraseScheduled = true
        passphraseTask = platform.schedule(PASSPHRASE_WAIT_MS) {
            passphraseTask = null
            passphraseScheduled = false
            if (closed) return@schedule
            val pending = credentialName ?: return@schedule
            if (credentialPublishedName == pending) return@schedule
            credentialPublishedName = pending
            credentialPublishedWithPassphrase = false
            log("group passphrase unavailable after ${PASSPHRASE_WAIT_MS}ms; ssid=$pending")
            message("系统未提供口令，请在手机 设置 › WLAN › 高级 › 无线直连 中查看这次建组的密码")
            // 绝不把空字符串当口令发布：passphrase = null 表示系统未提供。
            groupInfo(DirectGroupCredential(pending, null, bandHint))
        }
    }

    // ------------------------------------------------------------------
    // 关闭与组清理
    // ------------------------------------------------------------------

    override fun close() {
        if (closed) return
        log("stopping; delivered=$delivered phase=$phase")
        closed = true
        phase = Phase.CLOSED
        goDiscoveryNeeded = false
        inspecting = false
        inspection++
        startDeadline?.cancel(); startDeadline = null
        retryTask?.cancel(); retryTask = null
        rediscoverTask?.cancel(); rediscoverTask = null
        goDiscoveryTask?.cancel(); goDiscoveryTask = null
        passphraseTask?.cancel(); passphraseTask = null
        passphraseScheduled = false
        peers = emptyList()
        isDiscovering = false
        isConnecting = false
        if (!opened) return
        try {
            platform.stopListening()
        } catch (_: RuntimeException) {
            // Receiver already gone.
        }
        if (phoneGo) {
            if (goDiscoveryRequested) {
                try {
                    platform.stopDiscovery()
                } catch (_: RuntimeException) {
                    // Discovery not active / channel gone.
                }
            }
            cleanupOwnGroup()
        } else {
            if (discoveryRequested) {
                try {
                    platform.stopDiscovery()
                } catch (_: RuntimeException) {
                    // Discovery not active / channel gone.
                }
            }
            cleanupJoinedGroup()
        }
        // 清理回调仍需要通道：保留约 3 秒后统一释放（即使回调没回来也不会永久占用）。
        releaseTask?.cancel()
        releaseTask = platform.schedule(CHANNEL_RELEASE_MS) { releaseChannel() }
    }

    private fun releaseChannel() {
        if (channelReleased) return
        channelReleased = true
        try {
            platform.closeChannel()
        } catch (_: RuntimeException) {
            // Channel already closed.
        }
    }

    /** GO：只移除本会话 createGroup 成功创建的组；既有组/无法确认归属的一律不动。 */
    private fun cleanupOwnGroup() {
        try {
            platform.requestGroupInfo { group ->
                if (channelReleased) return@requestGroupInfo
                if (mayRemoveCreated(group?.interfaceName)) {
                    try {
                        platform.removeGroup { result ->
                            if (!channelReleased && !result.success) log("removeGroup failed reason=${result.reason}")
                        }
                    } catch (_: RuntimeException) {
                        log("removeGroup call failed")
                    }
                } else {
                    log("removeGroup skipped: group not created by this session")
                }
            }
        } catch (_: RuntimeException) {
            log("requestGroupInfo for cleanup failed")
        }
    }

    /** 手机加入方向：取消未完成连接；只移除本会话可确认归属的组。 */
    private fun cleanupJoinedGroup() {
        if (selectedPeer != null && !delivered) {
            try {
                platform.cancelConnect { cleanupRemoveJoinedGroup() }
            } catch (_: RuntimeException) {
                cleanupRemoveJoinedGroup()
            }
        } else {
            cleanupRemoveJoinedGroup()
        }
    }

    private fun cleanupRemoveJoinedGroup() {
        if (channelReleased) return
        try {
            platform.requestGroupInfo { group ->
                if (channelReleased) return@requestGroupInfo
                if (mayLeave(selectedPeer, joinedInterface, group?.interfaceName, group?.ownerAddress)) {
                    try {
                        platform.removeGroup { result ->
                            if (!channelReleased && !result.success) log("leave group failed reason=${result.reason}")
                        }
                    } catch (_: RuntimeException) {
                        log("removeGroup call failed")
                    }
                } else {
                    log("leave skipped: group ownership unconfirmed or no group")
                }
            }
        } catch (_: RuntimeException) {
            log("requestGroupInfo for cleanup failed")
        }
    }

    private fun mayRemoveCreated(actualInterface: String?): Boolean {
        if (!createdInSession || actualInterface.isNullOrBlank()) return false
        if (createdInterface.isNullOrBlank()) return true
        return createdInterface == actualInterface
    }

    private fun usable(owner: String?): Boolean = !owner.isNullOrBlank() && owner != OWNER_MASK

    private fun foreign(selected: String?, owner: String?): Boolean =
        selected != null && usable(owner) && !selected.equals(owner, ignoreCase = true)

    private fun mayLeave(
        selected: String?,
        knownInterface: String?,
        actualInterface: String?,
        owner: String?
    ): Boolean {
        if (selected == null || actualInterface.isNullOrBlank() || foreign(selected, owner)) return false
        if (knownInterface != null) return knownInterface == actualInterface
        // 取消后迟到的加入需要正面归属证据。
        return usable(owner) && selected.equals(owner, ignoreCase = true)
    }

    // ------------------------------------------------------------------
    // 文本与平台常量
    // ------------------------------------------------------------------

    private fun fail(text: String) {
        if (!closed) {
            close()
            failed(text)
        }
    }

    private fun reasonText(reason: Int?): String = when (reason) {
        0 -> "系统内部错误（ERROR=0，未提供细分原因）"
        1 -> "设备不支持无线直连"
        2 -> "系统繁忙，请检查其他直连或热点会话"
        else -> "系统返回未知错误 $reason"
    }

    private fun classifyBand(frequencyMhz: Int?): Band = when {
        frequencyMhz == null || frequencyMhz <= 0 -> Band.UNKNOWN
        frequencyMhz in 2400..2500 -> Band.TWO_GHZ
        frequencyMhz in 4900..5900 -> Band.FIVE_GHZ
        else -> Band.UNKNOWN
    }

    /**
     * 建组后的真实频段提示（不含口令）。
     *
     * 优先读系统回报的实际组频段；拿不到时，如果平台成功请求了 2.4GHz 建组
     * （Android 10+ 的 2437），说明是优先请求；只有回退到跟随手机当前 Wi-Fi
     * 时才按 STA 频段提醒切换 2.4GHz。
     */
    private fun goBandHint(groupFrequencyMhz: Int?): String {
        when (classifyBand(groupFrequencyMhz)) {
            Band.TWO_GHZ -> return "已确认在 2.4GHz 建组，电脑用 2.4GHz 无线网卡即可。"
            Band.FIVE_GHZ -> return "当前组在 5GHz；如果电脑网卡只支持 2.4GHz，请先把手机改连 2.4GHz 网络后重新开始采集。"
            Band.UNKNOWN -> {}
        }
        if (classifyBand(platform.requestedGroupFrequencyMhz) == Band.TWO_GHZ)
            return "已优先在 2.4GHz 建组，电脑用 2.4GHz 无线网卡即可。"
        return when (classifyBand(platform.staFrequencyMhz())) {
            Band.TWO_GHZ -> "建组跟随手机当前 Wi-Fi（2.4GHz），电脑用 2.4GHz 无线网卡即可。"
            Band.FIVE_GHZ -> "当前组跟随手机 Wi-Fi（5GHz）；如果电脑网卡只支持 2.4GHz，请先把手机改连 2.4GHz 网络后重新开始采集。"
            Band.UNKNOWN -> "无法读取建组频段；如果电脑网卡只支持 2.4GHz，请先把手机改连 2.4GHz 网络后再试。"
        }
    }
}
