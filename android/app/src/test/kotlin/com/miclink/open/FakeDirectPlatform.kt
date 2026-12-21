package com.miclink.open

/**
 * 假手机系统 + 假时钟：实现 [DirectPlatform] 边界，供 [DirectSession] 做纯 JVM 演练。
 *
 * 操作结果、组/连接状态、地址、发现列表都由测试脚本配置；回调默认同步返回，
 * 打开 [deferCallbacks] 后改为排队，用来模拟“关闭后才到的迟到回调”。
 */
class FakeDirectPlatform : DirectPlatform {
    override var sdk: Int = 37
    override var supportsWifiDirect: Boolean = true
    override var wifiEnabled: Boolean = true
    var staFrequencyValue: Int? = 2412
    var requestedGroupFrequencyValue: Int? = null
    var openResult: Boolean = true

    /** 假时钟（毫秒）。 */
    var clock: Long = 0L
    override fun now(): Long = clock

    private class Entry(val due: Long, val order: Long, val action: () -> Unit) {
        var cancelled = false
    }

    private val scheduled = mutableListOf<Entry>()
    private var scheduleOrder = 0L
    private val pending = ArrayDeque<Pair<String, () -> Unit>>()

    override fun schedule(delayMs: Long, action: () -> Unit): DirectTask {
        val entry = Entry(clock + delayMs, ++scheduleOrder, action)
        scheduled.add(entry)
        return DirectTask { entry.cancelled = true }
    }

    /** 推进假时钟并执行到期的已安排动作。 */
    fun advance(ms: Long) {
        val target = clock + ms
        while (true) {
            val next = scheduled
                .filter { !it.cancelled && it.due <= target }
                .minWithOrNull(compareBy<Entry> { it.due }.thenBy { it.order })
                ?: break
            scheduled.remove(next)
            if (next.due > clock) clock = next.due
            next.action()
        }
        if (target > clock) clock = target
    }

    /** 当前未执行的计划任务数（用于确认关闭已取消巡检/期限）。 */
    fun liveScheduled(): Int = scheduled.count { !it.cancelled }

    // 可观察的调用记录
    var openCount = 0
    var listening = false
    var closeChannelCalls = 0
    var channelClosed = false
    var createGroupCount = 0
    var removeGroupCount = 0
    var discoverCount = 0
    var stopDiscoveryCount = 0
    var cancelConnectCount = 0
    var requestGroupInfoCount = 0
    val connectCalls = mutableListOf<String>()
    val calls = mutableListOf<String>()

    // 假系统当前状态
    var group: DirectGroupInfo? = null
    var connection: DirectConnectionInfo = DirectConnectionInfo(false, false, null)
    var peers: List<DirectPeer> = emptyList()
    var addresses: List<DirectAddress> = emptyList()

    // 可脚本化的操作结果（action 可在返回结果前改变系统状态）
    var onCreateGroup: (FakeDirectPlatform) -> DirectActionResult = { DirectActionResult(true, null) }
    var onConnect: (FakeDirectPlatform, String) -> DirectActionResult = { _, _ -> DirectActionResult(true, null) }
    var onRemoveGroup: (FakeDirectPlatform) -> DirectActionResult = { DirectActionResult(true, null) }
    var onDiscover: (FakeDirectPlatform) -> DirectActionResult = { DirectActionResult(true, null) }

    // 迟到回调队列
    var deferCallbacks: Boolean = false
    /** 让每个平台回调重复到达两次，模拟重复观察/重复广播。 */
    var duplicateCallbacks: Boolean = false
    val pendingCount: Int get() = pending.size
    val pendingLabels: List<String> get() = pending.map { it.first }
    fun runNext() { pending.removeFirst().second() }
    fun runAllPending() { while (pending.isNotEmpty()) runNext() }

    private fun deliver(label: String, action: () -> Unit) {
        repeat(if (duplicateCallbacks) 2 else 1) {
            if (deferCallbacks) pending.addLast(label to action) else action()
        }
    }

    private var listener: ((DirectSystemEvent) -> Unit)? = null
    fun emit(event: DirectSystemEvent) { listener?.invoke(event) }

    override fun staFrequencyMhz(): Int? = staFrequencyValue
    override val requestedGroupFrequencyMhz: Int? get() = requestedGroupFrequencyValue

    override fun open(onEvent: (DirectSystemEvent) -> Unit): Boolean {
        openCount++
        calls.add("open")
        if (!openResult) return false
        listener = onEvent
        listening = true
        return true
    }

    override fun stopListening() {
        calls.add("stopListening")
        listening = false
        listener = null
    }

    override fun closeChannel() {
        calls.add("closeChannel")
        closeChannelCalls++
        channelClosed = true
        listening = false
        listener = null
    }

    override fun requestGroupInfo(callback: (DirectGroupInfo?) -> Unit) {
        requestGroupInfoCount++
        calls.add("requestGroupInfo")
        val snapshot = group
        deliver("requestGroupInfo") { callback(snapshot) }
    }

    override fun createGroup(callback: (DirectActionResult) -> Unit) {
        createGroupCount++
        calls.add("createGroup")
        val result = onCreateGroup(this)
        deliver("createGroup") { callback(result) }
    }

    override fun removeGroup(callback: (DirectActionResult) -> Unit) {
        removeGroupCount++
        calls.add("removeGroup")
        val result = onRemoveGroup(this)
        deliver("removeGroup") { callback(result) }
    }

    override fun requestConnectionInfo(callback: (DirectConnectionInfo) -> Unit) {
        calls.add("requestConnectionInfo")
        val snapshot = connection
        deliver("requestConnectionInfo") { callback(snapshot) }
    }

    override fun discoverPeers(callback: (DirectActionResult) -> Unit) {
        discoverCount++
        calls.add("discoverPeers")
        val result = onDiscover(this)
        deliver("discoverPeers") { callback(result) }
    }

    override fun stopDiscovery() {
        stopDiscoveryCount++
        calls.add("stopDiscovery")
    }

    override fun requestPeers(callback: (List<DirectPeer>) -> Unit) {
        calls.add("requestPeers")
        val snapshot = peers
        deliver("requestPeers") { callback(snapshot) }
    }

    override fun connect(peerId: String, callback: (DirectActionResult) -> Unit) {
        connectCalls.add(peerId)
        calls.add("connect:$peerId")
        val result = onConnect(this, peerId)
        deliver("connect") { callback(result) }
    }

    override fun cancelConnect(callback: () -> Unit) {
        cancelConnectCount++
        calls.add("cancelConnect")
        deliver("cancelConnect") { callback() }
    }

    override fun groupIpv4(interfaceName: String?): String? = selectP2pIpv4(interfaceName, addresses)
}
