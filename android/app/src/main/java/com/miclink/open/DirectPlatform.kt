package com.miclink.open

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.PackageManager
import android.net.wifi.WifiManager
import android.net.wifi.WpsInfo
import android.net.wifi.p2p.WifiP2pConfig
import android.net.wifi.p2p.WifiP2pDevice
import android.net.wifi.p2p.WifiP2pGroup
import android.net.wifi.p2p.WifiP2pManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import androidx.core.content.ContextCompat
import java.io.Closeable
import java.net.Inet4Address
import java.net.NetworkInterface
import java.security.SecureRandom

/** A Wi-Fi Direct peer shown to the user (join direction only). */
data class DirectPeer(val id: String, val name: String, val groupOwner: Boolean)

/** Snapshot of the system's current P2P group, taken through the platform boundary. */
data class DirectGroupInfo(
    val interfaceName: String?,
    val networkName: String?,
    val passphrase: String?,
    val ownerAddress: String?,
    val clientCount: Int = 0,
    /** Actual group frequency reported by the system; null/0 when unavailable. */
    val frequencyMhz: Int? = null
)

/** Snapshot of the system's current P2P connection info. */
data class DirectConnectionInfo(
    val groupFormed: Boolean,
    val isGroupOwner: Boolean,
    val groupOwnerAddress: String?
)

/** Result of a WifiP2pManager action (reason = WifiP2pManager failure code). */
data class DirectActionResult(val success: Boolean, val reason: Int? = null)

/** One local interface address, platform-free so the fake phone system can feed it. */
data class DirectAddress(
    val interfaceName: String,
    val hostAddress: String,
    val isIpv4: Boolean = true,
    val isLoopback: Boolean = false,
    val isLinkLocal: Boolean = false,
    val isAnyLocal: Boolean = false
)

/** Cancellable scheduled action. */
fun interface DirectTask {
    fun cancel()
}

/** Asynchronous system events that can affect a Direct session. */
sealed interface DirectSystemEvent {
    data object WifiDisabled : DirectSystemEvent
    data object ChannelLost : DirectSystemEvent
    data object PeersChanged : DirectSystemEvent
    data object ConnectionChanged : DirectSystemEvent
    data class DiscoveryChanged(val active: Boolean) : DirectSystemEvent
}

/**
 * Replaceable phone-system boundary for [DirectSession].
 *
 * Production uses [AndroidDirectPlatform] (real Wi-Fi Direct API, network interfaces,
 * main-thread handler and elapsed-realtime clock); tests use a fake phone system with
 * a fake clock. Scheduling and time are part of the boundary so the session owns all
 * deadlines without depending on Android.
 */
interface DirectPlatform {
    val sdk: Int
    val supportsWifiDirect: Boolean
    val wifiEnabled: Boolean

    /** Current STA frequency in MHz, or null when it cannot be read. */
    fun staFrequencyMhz(): Int?

    /**
     * Frequency this platform explicitly requested for a phone-created group
     * (MHz), or null when creation follows the phone's current Wi-Fi band.
     * Used only as a fallback hint when the system cannot report actual group
     * frequency after creation.
     */
    val requestedGroupFrequencyMhz: Int? get() = null

    /** Initialize the channel and system event callbacks; false when the service is unavailable. */
    fun open(onEvent: (DirectSystemEvent) -> Unit): Boolean

    /** Stop receiving system events (broadcast receiver / diagnostics). */
    fun stopListening()

    /** Close the P2P channel; idempotent. */
    fun closeChannel()

    fun requestGroupInfo(callback: (DirectGroupInfo?) -> Unit)
    fun createGroup(callback: (DirectActionResult) -> Unit)
    fun removeGroup(callback: (DirectActionResult) -> Unit)
    fun requestConnectionInfo(callback: (DirectConnectionInfo) -> Unit)
    fun discoverPeers(callback: (DirectActionResult) -> Unit)
    fun stopDiscovery()
    fun requestPeers(callback: (List<DirectPeer>) -> Unit)
    fun connect(peerId: String, callback: (DirectActionResult) -> Unit)
    fun cancelConnect(callback: () -> Unit)

    /** IPv4 on the given P2P group interface, or null when not ready yet. */
    fun groupIpv4(interfaceName: String?): String?

    fun now(): Long
    fun schedule(delayMs: Long, action: () -> Unit): DirectTask
}

/** Only P2P group interfaces (p2p0, p2p-p2p0-0) qualify; wlan0 is never a group address. */
internal fun isP2pGroupInterface(name: String?): Boolean =
    !name.isNullOrBlank() && name.startsWith("p2p", ignoreCase = true)

/** Pick a usable IPv4 from the P2P group interface itself (loopback/link-local/any ignored). */
internal fun selectP2pIpv4(interfaceName: String?, addresses: List<DirectAddress>): String? {
    if (!isP2pGroupInterface(interfaceName)) return null
    return addresses.firstOrNull { address ->
        address.interfaceName == interfaceName &&
            address.isIpv4 &&
            !address.isLoopback &&
            !address.isLinkLocal &&
            !address.isAnyLocal
    }?.hostAddress
}

/** Real Android implementation: WifiP2pManager, broadcast receiver, interfaces and main-thread handler. */
class AndroidDirectPlatform(private val context: Context) : DirectPlatform {
    private val tag = "DirectPlatform"
    private val handler = Handler(Looper.getMainLooper())
    private var manager: WifiP2pManager? = null
    private var channel: WifiP2pManager.Channel? = null
    private var receiverRegistered = false
    private var diagnostics: Closeable? = null
    private var listener: ((DirectSystemEvent) -> Unit)? = null
    @Volatile private var requestedGroupFrequencyMhzValue: Int? = null

    override val requestedGroupFrequencyMhz: Int? get() = requestedGroupFrequencyMhzValue

    override val sdk: Int get() = Build.VERSION.SDK_INT

    override val supportsWifiDirect: Boolean
        get() = context.packageManager.hasSystemFeature(PackageManager.FEATURE_WIFI_DIRECT)

    override val wifiEnabled: Boolean
        get() = try {
            context.getSystemService(WifiManager::class.java)?.isWifiEnabled == true
        } catch (_: RuntimeException) {
            false
        }

    override fun staFrequencyMhz(): Int? = try {
        @Suppress("DEPRECATION")
        context.getSystemService(WifiManager::class.java)?.connectionInfo?.frequency?.takeIf { it > 0 }
    } catch (_: RuntimeException) {
        null
    }

    override fun now(): Long = SystemClock.elapsedRealtime()

    override fun schedule(delayMs: Long, action: () -> Unit): DirectTask {
        val runnable = Runnable { action() }
        handler.postDelayed(runnable, delayMs)
        return DirectTask { handler.removeCallbacks(runnable) }
    }

    override fun open(onEvent: (DirectSystemEvent) -> Unit): Boolean {
        if (Looper.myLooper() != Looper.getMainLooper()) {
            throw IllegalStateException("DirectPlatform must be opened on the main thread")
        }
        val m = context.getSystemService(WifiP2pManager::class.java) ?: return false
        manager = m
        listener = onEvent
        try {
            val ch = m.initialize(context, Looper.getMainLooper()) {
                listener?.invoke(DirectSystemEvent.ChannelLost)
            }
            channel = ch
            ContextCompat.registerReceiver(context, receiver, IntentFilter().apply {
                addAction(WifiP2pManager.WIFI_P2P_STATE_CHANGED_ACTION)
                addAction(WifiP2pManager.WIFI_P2P_THIS_DEVICE_CHANGED_ACTION)
                addAction(WifiP2pManager.WIFI_P2P_PEERS_CHANGED_ACTION)
                addAction(WifiP2pManager.WIFI_P2P_CONNECTION_CHANGED_ACTION)
                addAction(WifiP2pManager.WIFI_P2P_DISCOVERY_CHANGED_ACTION)
            }, ContextCompat.RECEIVER_EXPORTED)
            receiverRegistered = true
            if (Build.VERSION.SDK_INT >= 35) {
                try {
                    diagnostics = DirectDiagnostics35(
                        m,
                        context.mainExecutor,
                        { event -> log(event) },
                        { listener?.invoke(DirectSystemEvent.ConnectionChanged) }
                    )
                } catch (e: RuntimeException) {
                    log("API35 diagnostics unavailable: ${e.javaClass.simpleName}")
                }
            }
            return true
        } catch (t: RuntimeException) {
            stopListening()
            closeChannel()
            throw t
        }
    }

    override fun stopListening() {
        listener = null
        try {
            diagnostics?.close()
        } catch (e: RuntimeException) {
            log("diagnostics unregister: ${e.javaClass.simpleName}")
        }
        diagnostics = null
        if (receiverRegistered) {
            try {
                context.unregisterReceiver(receiver)
            } catch (_: IllegalArgumentException) {
                // Already unregistered.
            }
            receiverRegistered = false
        }
    }

    override fun closeChannel() {
        handler.removeCallbacksAndMessages(null)
        try {
            channel?.close()
        } catch (_: RuntimeException) {
            // Channel already gone.
        }
        channel = null
        manager = null
    }

    override fun requestGroupInfo(callback: (DirectGroupInfo?) -> Unit) {
        val m = manager ?: return
        val ch = channel ?: return
        m.requestGroupInfo(ch) { group -> callback(group?.toInfo()) }
    }

    override fun createGroup(callback: (DirectActionResult) -> Unit) {
        val m = manager ?: return
        val ch = channel ?: return
        requestedGroupFrequencyMhzValue = null
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            try {
                // Keep the phone GO on a 2.4 GHz social channel so Wi-Fi Direct
                // peers (including 2.4 GHz-only adapters) can find it and pair
                // over WPS. Credentials are fresh for this group; the Builder
                // defaults to a temporary group with no persistent record.
                val rng = SecureRandom()
                val networkName = "DIRECT-" + buildString(8) {
                    repeat(8) { append("0123456789abcdef"[rng.nextInt(16)]) }
                }
                val passphrase = buildString(16) {
                    repeat(16) {
                        append("ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnpqrstuvwxyz23456789"[rng.nextInt(56)])
                    }
                }
                val config = WifiP2pConfig.Builder()
                    .setNetworkName(networkName)
                    .setPassphrase(passphrase)
                    .setGroupOperatingFrequency(2437)
                    .build()
                requestedGroupFrequencyMhzValue = 2437
                m.createGroup(ch, config, actionListener(callback))
                return
            } catch (e: RuntimeException) {
                requestedGroupFrequencyMhzValue = null
                log("createGroup(freq=2437) failed: ${e.javaClass.simpleName}: ${e.message}")
            }
        }
        // Fallback: GO frequency follows the phone's current Wi-Fi.
        m.createGroup(ch, actionListener(callback))
    }

    override fun removeGroup(callback: (DirectActionResult) -> Unit) {
        val m = manager ?: return
        val ch = channel ?: return
        m.removeGroup(ch, actionListener(callback))
    }

    override fun requestConnectionInfo(callback: (DirectConnectionInfo) -> Unit) {
        val m = manager ?: return
        val ch = channel ?: return
        m.requestConnectionInfo(ch) { info ->
            callback(
                DirectConnectionInfo(
                    groupFormed = info.groupFormed,
                    isGroupOwner = info.isGroupOwner,
                    groupOwnerAddress = info.groupOwnerAddress?.hostAddress
                )
            )
        }
    }

    override fun discoverPeers(callback: (DirectActionResult) -> Unit) {
        val m = manager ?: return
        val ch = channel ?: return
        m.discoverPeers(ch, actionListener(callback))
    }

    override fun stopDiscovery() {
        val m = manager ?: return
        val ch = channel ?: return
        try {
            m.stopPeerDiscovery(ch, null)
        } catch (_: RuntimeException) {
            // Discovery not active / channel gone.
        }
    }

    override fun requestPeers(callback: (List<DirectPeer>) -> Unit) {
        val m = manager ?: return
        val ch = channel ?: return
        m.requestPeers(ch) { found ->
            if (listener == null) return@requestPeers
            val devices = found.deviceList
            val peers = devices
                .filter { it.status != WifiP2pDevice.UNAVAILABLE && it.status != WifiP2pDevice.FAILED }
                .take(64)
                .map {
                    DirectPeer(
                        id = it.deviceAddress,
                        name = it.deviceName?.takeIf(String::isNotBlank) ?: "未命名设备",
                        groupOwner = it.isGroupOwner
                    )
                }
            log("peers=${peers.size} groupOwners=${peers.count { it.groupOwner }}")
            devices.take(64).forEachIndexed { index, d ->
                log("peer[$index] status=${d.status} groupOwner=${d.isGroupOwner} pbc=${d.wpsPbcSupported()} display=${d.wpsDisplaySupported()} keypad=${d.wpsKeypadSupported()}")
            }
            callback(peers)
        }
    }

    override fun connect(peerId: String, callback: (DirectActionResult) -> Unit) {
        val m = manager ?: return
        val ch = channel ?: return
        val config = WifiP2pConfig().apply {
            deviceAddress = peerId
            groupOwnerIntent = 0
            wps.setup = WpsInfo.PBC
        }
        m.connect(ch, config, actionListener(callback))
    }

    override fun cancelConnect(callback: () -> Unit) {
        val m = manager ?: return
        val ch = channel ?: return
        m.cancelConnect(ch, object : WifiP2pManager.ActionListener {
            override fun onSuccess() { callback() }
            override fun onFailure(reason: Int) { callback() }
        })
    }

    override fun groupIpv4(interfaceName: String?): String? {
        val iface = interfaceName ?: return null
        val candidates = try {
            NetworkInterface.getByName(iface)?.inetAddresses?.toList().orEmpty()
        } catch (_: Exception) {
            emptyList()
        }
        val mapped = candidates.map { address ->
            DirectAddress(
                interfaceName = iface,
                hostAddress = address.hostAddress ?: "",
                isIpv4 = address is Inet4Address,
                isLoopback = address.isLoopbackAddress,
                isLinkLocal = address.isLinkLocalAddress,
                isAnyLocal = address.isAnyLocalAddress
            )
        }
        return selectP2pIpv4(iface, mapped)
    }

    private fun actionListener(callback: (DirectActionResult) -> Unit) = object : WifiP2pManager.ActionListener {
        override fun onSuccess() { callback(DirectActionResult(true, null)) }
        override fun onFailure(reason: Int) { callback(DirectActionResult(false, reason)) }
    }

    private fun log(text: String) = AppLog.i(tag, text)

    private val receiver = object : BroadcastReceiver() {
        override fun onReceive(c: Context, intent: Intent) {
            if (listener == null) return
            when (intent.action) {
                WifiP2pManager.WIFI_P2P_STATE_CHANGED_ACTION -> {
                    if (intent.getIntExtra(WifiP2pManager.EXTRA_WIFI_STATE, -1) == WifiP2pManager.WIFI_P2P_STATE_DISABLED) {
                        listener?.invoke(DirectSystemEvent.WifiDisabled)
                    }
                }
                WifiP2pManager.WIFI_P2P_THIS_DEVICE_CHANGED_ACTION -> {
                    @Suppress("DEPRECATION")
                    val device = intent.getParcelableExtra<WifiP2pDevice>(WifiP2pManager.EXTRA_WIFI_P2P_DEVICE)
                    log("this device status=${device?.status} (0=CONNECTED 1=INVITED 2=FAILED 3=AVAILABLE 4=UNAVAILABLE)")
                }
                WifiP2pManager.WIFI_P2P_PEERS_CHANGED_ACTION -> listener?.invoke(DirectSystemEvent.PeersChanged)
                WifiP2pManager.WIFI_P2P_CONNECTION_CHANGED_ACTION -> listener?.invoke(DirectSystemEvent.ConnectionChanged)
                WifiP2pManager.WIFI_P2P_DISCOVERY_CHANGED_ACTION -> {
                    val active = intent.getIntExtra(WifiP2pManager.EXTRA_DISCOVERY_STATE, -1) ==
                        WifiP2pManager.WIFI_P2P_DISCOVERY_STARTED
                    listener?.invoke(DirectSystemEvent.DiscoveryChanged(active))
                }
            }
        }
    }
}

private fun WifiP2pGroup.toInfo(): DirectGroupInfo {
    val iface = try { `interface` } catch (_: SecurityException) { null }
    val name = try { networkName } catch (_: SecurityException) { null }
    val pass = try { passphrase } catch (_: SecurityException) { null }
    val owner = try { owner?.deviceAddress } catch (_: SecurityException) { null }
    val clients = try { clientList?.size ?: 0 } catch (_: RuntimeException) { 0 }
    val groupFrequency = try { frequency } catch (_: RuntimeException) { 0 }
    return DirectGroupInfo(
        interfaceName = iface,
        networkName = name,
        passphrase = pass,
        ownerAddress = owner,
        clientCount = clients,
        frequencyMhz = groupFrequency.takeIf { it > 0 }
    )
}
