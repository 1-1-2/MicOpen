package com.miclink.open

import android.content.Context
import java.io.Closeable
import java.net.InetAddress

/**
 * 兼容适配器：仅供 debug 探针 [DirectProbeActivity] 继续按旧接口使用“手机加入电脑组”
 * 方向。真正的流程、平台边界与规则都在 [DirectSession] / [DirectPlatform] 内；服务
 * 只依赖 [DirectSession]。
 */
class WifiDirectTransport(
    context: Context,
    private val ready: (InetAddress) -> Unit,
    private val message: (String) -> Unit,
    private val failed: (String) -> Unit
) : Closeable {
    private val session = DirectSession(
        platform = AndroidDirectPlatform(context),
        phoneGo = false,
        ready = ready,
        message = message,
        failed = failed,
        logSink = { text -> AppLog.i("WifiDirectTransport", text) }
    )

    val peers: List<DirectPeer> get() = session.peers
    val isDiscovering: Boolean get() = session.isDiscovering
    val isConnecting: Boolean get() = session.isConnecting

    fun start() = session.start()
    fun discover() = session.discover()
    fun connect(id: String) = session.connect(id)
    override fun close() = session.close()
}
