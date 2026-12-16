package com.miclink.open

import android.content.Context

/** Persisted choice, shared by UI, permission planning and service startup. */
enum class ConnectionMode(val title: String, val preparation: String) {
    WIFI("Wi-Fi", "手机与电脑连接同一路由器，或让电脑连接手机热点。启动后，在 Windows 选择 Wi-Fi 并填写手机 IP。"),
    DIRECT("无线直连", "手机建组：保持 Wi-Fi 开启，点击启动后手机会建立直连组并显示组名与口令，在 Windows 用 2.4GHz 无线网卡加入。旧版 Android 可能需要定位开关。若要沿用旧方向（电脑建组、手机加入），在下方切换为「手机加入电脑组」。"),
    USB("USB", "先用数据线连接电脑，开启 USB 调试并允许这台电脑调试。启动后，在 Windows 选择 USB；无需填写手机 IP。"),
    BLUETOOTH("蓝牙", "先开启蓝牙，在系统设置中与电脑配对。启动后，在 Windows 选择蓝牙和已配对的手机；无需填写 IP。");

    val localOnly get() = this == USB || this == BLUETOOTH
    val needsAddress get() = this == WIFI
    companion object {
        private const val PREF_FILE = "transport"
        private const val KEY_MODE = "mode"
        private const val KEY_PHONE_GO = "direct_phone_go"

        fun read(context: Context): ConnectionMode {
            val prefs = context.getSharedPreferences(PREF_FILE, Context.MODE_PRIVATE)
            val saved = prefs.getString(KEY_MODE, null)
            return fromSaved(saved, prefs.getBoolean("bluetooth", false))
        }
        /** Old HOTSPOT preferences become ordinary Wi-Fi, never silently Direct. */
        fun fromSaved(saved: String?, legacyBluetooth: Boolean = false): ConnectionMode {
            return entries.firstOrNull { it.name == saved }
                ?: if (saved == null && legacyBluetooth) BLUETOOTH else WIFI
        }
        fun save(context: Context, mode: ConnectionMode) {
            context.getSharedPreferences(PREF_FILE, Context.MODE_PRIVATE).edit()
                .putString(KEY_MODE, mode.name).remove("bluetooth").apply()
        }
        /**
         * 无线直连方向：true = 手机建组（GO，本地已验证路径，默认）；false = 手机加入电脑组
         * （沿用旧 connect 路径，作为可回退对照）。仅在 DIRECT 下有意义。
         */
        fun phoneGo(context: Context): Boolean =
            context.getSharedPreferences(PREF_FILE, Context.MODE_PRIVATE).getBoolean(KEY_PHONE_GO, true)

        fun savePhoneGo(context: Context, enabled: Boolean) {
            context.getSharedPreferences(PREF_FILE, Context.MODE_PRIVATE).edit()
                .putBoolean(KEY_PHONE_GO, enabled).apply()
        }
    }
}
