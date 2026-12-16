package com.miclink.open

/**
 * 真实 P2P 组接口自身的 IPv4 就绪判定（纯逻辑，脱离 Android framework 便于单元测试）。
 *
 * 防误判：只有**组接口**（p2p0 / p2p-p2p0-0）上的非环回、非链路本地 IPv4 才算组地址；
 * 手机 wlan0（路由器/热点）地址即使也是 IPv4 也绝不能被当成组地址（契约 §4.1 / §6.1）。
 */
data class P2pAddress(
    val interfaceName: String,
    val hostAddress: String,
    val isIpv4: Boolean = true,
    val isLoopback: Boolean = false,
    val isLinkLocal: Boolean = false,
    val isAnyLocal: Boolean = false
)

object DirectIpReadiness {
    /** P2P 组接口名形如 p2p0、p2p-p2p0-0；路由器/热点网卡（wlan0）不是组接口。 */
    fun isGroupInterface(name: String?): Boolean =
        !name.isNullOrBlank() && name.startsWith("p2p", ignoreCase = true)

    /**
     * 从候选地址里挑出组接口自身的本机 IPv4；没有就绪返回 null（调用方继续等待或超时）。
     */
    fun select(groupInterface: String?, addresses: List<P2pAddress>): String? {
        if (!isGroupInterface(groupInterface)) return null
        return addresses.firstOrNull { address ->
            address.interfaceName == groupInterface &&
                address.isIpv4 &&
                !address.isLoopback &&
                !address.isLinkLocal &&
                !address.isAnyLocal
        }?.hostAddress
    }
}
