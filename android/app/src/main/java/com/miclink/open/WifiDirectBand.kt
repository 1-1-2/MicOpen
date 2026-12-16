package com.miclink.open

/**
 * GO 频段判定（纯逻辑，脱离 Android framework 便于单元测试）。
 *
 * 本地已验证事实：手机无参 [android.net.wifi.p2p.WifiP2pManager.createGroup] 建组时，
 * GO 频段跟随手机自身 STA 连接的 Wi-Fi 频段；带 WifiP2pConfig 的重载与
 * setGroupOwnerBand 反射在 EMUI 上均失败，因此「跟随手机当前 Wi-Fi」是唯一可行手段。
 * 本类只负责把手机当前频段翻译成判定与提示，不承诺 API 强制频段。
 */
object WifiDirectBand {
    enum class Band { TWO_GHZ, FIVE_GHZ, UNKNOWN }

    /** 2.4GHz 信道 1–13 对应 2412–2472MHz；5GHz 常见 4900–5900MHz。 */
    fun classify(frequencyMhz: Int?): Band = when {
        frequencyMhz == null || frequencyMhz <= 0 -> Band.UNKNOWN
        frequencyMhz in 2400..2500 -> Band.TWO_GHZ
        frequencyMhz in 4900..5900 -> Band.FIVE_GHZ
        else -> Band.UNKNOWN
    }

    /** 手机 STA 连在 2.4GHz 时，无参建组的 GO 才会预计落在 2.4GHz。 */
    fun follows2Ghz(staFrequencyMhz: Int?): Boolean = classify(staFrequencyMhz) == Band.TWO_GHZ

    /** 给用户看的频段提示（不含口令等凭据）。 */
    fun hint(staFrequencyMhz: Int?): String = when (classify(staFrequencyMhz)) {
        Band.TWO_GHZ -> "手机当前 Wi-Fi 在 2.4GHz，建组预计落在 2.4GHz，电脑用 2.4GHz 无线网卡可加入。"
        Band.FIVE_GHZ -> "手机当前 Wi-Fi 在 5GHz，建组可能落在 5GHz；建议先在系统设置改连 2.4GHz 网络再建组。"
        Band.UNKNOWN -> "无法读取手机当前 Wi-Fi 频段；建组频段跟随手机当前 Wi-Fi，建议连接 2.4GHz 网络。"
    }
}
