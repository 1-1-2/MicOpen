package com.miclink.open

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.PackageManager
import android.net.wifi.WifiManager
import android.net.wifi.p2p.WifiP2pGroup
import android.net.wifi.p2p.WifiP2pManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import androidx.core.content.ContextCompat
import java.io.Closeable
import java.net.Inet4Address
import java.net.InetAddress
import java.net.NetworkInterface
import java.util.concurrent.atomic.AtomicLong

/** 手机侧 GO 建组展示信息（SSID / 口令 / 建组频段提示）；不含任何凭据落盘。 */
data class DirectGroupCredential(
    val networkName: String,
    val passphrase: String,
    val bandHint: String
)

/**
 * 手机做 GO 的建组路径：公开 API **无参** [WifiP2pManager.createGroup] 建组，
 * GO 频段跟随手机当前 Wi-Fi（手机连 2.4GHz 时落 2.4GHz），真实 P2P 组接口自身
 * IPv4 就绪后回调 [ready]。
 *
 * 与 [WifiDirectTransport]（手机做组客户端 connect 到电脑）是**并存的两条方向**：
 * 本类只新增 GO 方向，不改写旧 connect 路径与其历史。归属/清理沿用
 * [DirectGoSession] + [DirectGroupOwnership]。
 */
class WifiDirectGoTransport(
    private val context: Context,
    private val ready: (InetAddress) -> Unit,
    private val message: (String) -> Unit,
    private val failed: (String) -> Unit,
    private val groupInfo: (DirectGroupCredential) -> Unit = {}
) : Closeable {
    companion object { private val ids = AtomicLong() }
    private val attemptId = ids.incrementAndGet()
    private val born = SystemClock.elapsedRealtime()
    private val attempt = DirectAttempt { SystemClock.elapsedRealtime() }
    private val session = DirectGoSession(attempt)
    private var lastSnapshot = ""
    private val poll = Runnable { inspect() }
    private val handler = Handler(Looper.getMainLooper())
    private var manager: WifiP2pManager? = null
    private var channel: WifiP2pManager.Channel? = null
    private var registered = false
    private var closed = false
    private var delivered = false
    private var announced = false
    private val deadline = Runnable { error("建组超时，请确认已开启 Wi-Fi 且未连接其他直连会话") }
    private fun log(text: String) =
        AppLog.i("WifiDirectGoTransport", "attempt=$attemptId +${SystemClock.elapsedRealtime() - born}ms stage=${session.stage} $text")
    private fun snapshot(text: String) { if (text != lastSnapshot) { lastSnapshot = text; log(text) } }

    private val receiver = object : BroadcastReceiver() {
        override fun onReceive(c: Context, intent: Intent) {
            if (closed) return
            when (intent.action) {
                WifiP2pManager.WIFI_P2P_STATE_CHANGED_ACTION -> {
                    if (intent.getIntExtra(WifiP2pManager.EXTRA_WIFI_STATE, -1) == WifiP2pManager.WIFI_P2P_STATE_DISABLED)
                        error("无线直连已关闭，请开启 Wi-Fi 后重试")
                }
                WifiP2pManager.WIFI_P2P_CONNECTION_CHANGED_ACTION -> inspect()
            }
        }
    }

    /** 读取手机当前 STA 连接频段（MHz；读不到返回 0），用于可见频段提示，不强制频段。 */
    private fun staFrequencyMhz(): Int = try {
        @Suppress("DEPRECATION")
        val info = context.getSystemService(WifiManager::class.java)?.connectionInfo
        info?.frequency ?: 0
    } catch (_: RuntimeException) { 0 }

    fun start() {
        check(Looper.myLooper() == Looper.getMainLooper())
        if (!context.packageManager.hasSystemFeature(PackageManager.FEATURE_WIFI_DIRECT)) {
            error("本手机不支持 Wi-Fi Direct"); return
        }
        if (context.getSystemService(WifiManager::class.java)?.isWifiEnabled != true) {
            error("请先开启 Wi-Fi，无需开启热点或连接路由器"); return
        }
        val m = context.getSystemService(WifiP2pManager::class.java)
            ?: run { error("无法访问无线直连服务"); return }
        manager = m
        val ch = m.initialize(context, Looper.getMainLooper()) {
            if (!closed) error("无线直连服务已断开，请重新启动")
        }
        channel = ch
        try {
            ContextCompat.registerReceiver(context, receiver, IntentFilter().apply {
                addAction(WifiP2pManager.WIFI_P2P_STATE_CHANGED_ACTION)
                addAction(WifiP2pManager.WIFI_P2P_CONNECTION_CHANGED_ACTION)
            }, ContextCompat.RECEIVER_EXPORTED)
            registered = true
            session.start()
            log("starting GO path sdk=${Build.VERSION.SDK_INT} staFreq=${staFrequencyMhz()}MHz permissions=${Permissions.describeMissing(context)}")
            message(WifiDirectBand.hint(staFrequencyMhz()))
            // 建组前 requestGroupInfo：已存在组则不接管，报错提示先在系统断开（沿用保守策略）。
            m.requestGroupInfo(ch) { existing ->
                if (closed) return@requestGroupInfo
                if (existing != null) {
                    session.existingGroupFound()
                    error("已有其他直连会话，请先在系统中断开后启动")
                    return@requestGroupInfo
                }
                if (!session.createRequested()) return@requestGroupInfo
                createGroup(m, ch)
            }
        } catch (_: SecurityException) {
            error("请授予附近 Wi-Fi 设备权限；旧版 Android 还需定位权限及定位开关")
        } catch (e: RuntimeException) {
            error("无线直连启动失败：${e.message}")
        }
    }

    private fun createGroup(m: WifiP2pManager, ch: WifiP2pManager.Channel) {
        if (closed) return
        handler.postDelayed(deadline, 90_000)
        try {
            // 公开 API 无参建组：GO 频段跟随手机当前 Wi-Fi（本地已验证唯一可行手段）。
            m.createGroup(ch, object : WifiP2pManager.ActionListener {
                override fun onSuccess() {
                    if (closed) return
                    log("createGroup accepted by system; waiting for group owner role")
                    val token = session.createSucceeded()
                    if (token == null) { if (!closed) error("建组状态异常，请重试"); return }
                    message("已发起建组，正在等待组接口就绪…")
                    inspect()
                }
                override fun onFailure(reason: Int) {
                    if (closed) return
                    session.createRejected()
                    error("系统未能建组：${reasonText(reason)}；请检查 Wi-Fi 与既有直连会话")
                }
            })
        } catch (_: SecurityException) { error("建组权限已被撤销") }
        catch (e: RuntimeException) { error("建组失败：${e.message}") }
    }

    private fun inspect() {
        val m = manager ?: return
        val ch = channel ?: return
        if (closed) return
        val token = when (session.stage) {
            DirectGoSession.Stage.WAITING_IP, DirectGoSession.Stage.READY -> attempt.inspect()
            else -> return
        } ?: return
        handler.removeCallbacks(poll)
        try {
            m.requestConnectionInfo(ch) { info ->
                if (closed || !attempt.current(token)) return@requestConnectionInfo
                snapshot("connectionInfo groupFormed=${info.groupFormed} isGroupOwner=${info.isGroupOwner}")
                if (!info.groupFormed) {
                    attempt.inspected(token)
                    if (delivered) error("直连组已断开，请停止后重新建组")
                    return@requestConnectionInfo
                }
                if (!info.isGroupOwner) {
                    // 系统把手机判成组客户端：与 GO 方向不一致，清理并报错。
                    session.roleRejected()
                    error("系统本次把手机分配为组客户端，与此方向不一致；请停止后检查旧直连配对记录")
                    return@requestConnectionInfo
                }
                m.requestGroupInfo(ch) { group ->
                    if (closed || !attempt.current(token)) return@requestGroupInfo
                    if (group == null) {
                        snapshot("groupInfo=null after groupFormed (GO)")
                        if (session.ipTimedOut(token)) error("已建组，但系统未提供组接口，请复制日志")
                        else retryInspection(token)
                        return@requestGroupInfo
                    }
                    reportGroup(group)
                    session.groupObserved(token, group.`interface`)
                    val address = readGroupIpv4(group)
                    if (address == null) {
                        if (delivered) { error("直连网络的本机 IPv4 已丢失，请停止后重新建组"); return@requestGroupInfo }
                        snapshot("waiting group IPv4 interface=${group.`interface`}")
                        if (session.ipTimedOut(token)) error("已建组，但 20 秒内未取得组接口 IPv4（DHCP），请复制日志")
                        else retryInspection(token)
                    } else if (session.ready(token)) {
                        delivered = true
                        handler.removeCallbacks(deadline)
                        log("group owner ready interface=${group.`interface`} local=${address.hostAddress}; IPv4 ready")
                        ready(address)
                        if (!closed) message("已建组，等待电脑加入并连接")
                    }
                    // 释放本次检查占用，保持后续 CONNECTION_CHANGED 能再次巡检（断线检测）。
                    attempt.inspected(token)
                }
            }
        } catch (_: SecurityException) { error("无线直连权限已被撤销") }
        catch (e: RuntimeException) { error("读取直连组失败：${e.message}") }
    }

    private fun retryInspection(token: Long) {
        attempt.inspected(token)
        if (closed || !attempt.current(token)) return
        handler.removeCallbacks(poll)
        handler.postDelayed(poll, 300)
    }

    /** 从真实 P2P 组接口读本机 IPv4（绝不用 wlan0 / 不存在于 WifiP2pGroup 的 GO 地址属性）。 */
    private fun readGroupIpv4(group: WifiP2pGroup): InetAddress? {
        val iface = group.`interface`
        val candidates = try {
            NetworkInterface.getByName(iface)?.inetAddresses?.toList().orEmpty()
        } catch (_: Exception) { emptyList() }
        val mapped = candidates.map { a ->
            P2pAddress(
                interfaceName = iface ?: "",
                hostAddress = a.hostAddress ?: "",
                isIpv4 = a is Inet4Address,
                isLoopback = a.isLoopbackAddress,
                isLinkLocal = a.isLinkLocalAddress,
                isAnyLocal = a.isAnyLocalAddress
            )
        }
        val host = DirectIpReadiness.select(iface, mapped) ?: return null
        return candidates.filterIsInstance<Inet4Address>().firstOrNull { it.hostAddress == host }
    }

    private fun reportGroup(group: WifiP2pGroup) {
        if (announced) return
        val name = group.networkName ?: return
        val pass = group.passphrase ?: ""
        announced = true
        // 只在界面展示 SSID / 口令，日志仅记录 SSID 与频段提示，绝不记录口令。
        log("group announced ssid=$name band=${WifiDirectBand.hint(staFrequencyMhz())}")
        groupInfo(DirectGroupCredential(name, pass, WifiDirectBand.hint(staFrequencyMhz())))
    }

    private fun error(text: String) { if (!closed) { close(); failed(text) } }

    override fun close() {
        if (closed) return
        log("stopping; delivered=$delivered stage=${session.stage}")
        closed = true
        session.close()
        handler.removeCallbacksAndMessages(null)
        if (registered) { context.unregisterReceiver(receiver); registered = false }
        val m = manager ?: return
        val ch = channel ?: return
        handler.postDelayed({ finishChannel() }, 5_000)
        // 只移除本会话 createGroup 成功创建的组；既有组 / 无法确认归属的一律不动。
        try {
            m.requestGroupInfo(ch) { group ->
                if (channel !== ch) return@requestGroupInfo
                if (session.mayRemoveCreated(group?.`interface`)) {
                    m.removeGroup(ch, object : WifiP2pManager.ActionListener {
                        override fun onSuccess() { finishChannel() }
                        override fun onFailure(reason: Int) { log("removeGroup failed reason=$reason"); finishChannel() }
                    })
                } else { log("removeGroup skipped: group not created by this session"); finishChannel() }
            }
        } catch (_: RuntimeException) { finishChannel() }
    }

    private fun finishChannel() {
        handler.removeCallbacksAndMessages(null)
        channel?.close(); channel = null; manager = null
    }

    private fun reasonText(reason: Int) = when (reason) {
        WifiP2pManager.ERROR -> "系统内部错误（ERROR=0，未提供细分原因）"
        WifiP2pManager.P2P_UNSUPPORTED -> "设备不支持 Wi-Fi Direct"
        WifiP2pManager.BUSY -> "系统繁忙，请检查其他直连或热点会话"
        else -> "系统返回未知错误 $reason"
    }
}
