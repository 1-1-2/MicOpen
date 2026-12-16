package com.miclink.open

import android.content.Context

/** The transport half of [TransportSelection]; persistence and hints live there. */
enum class ConnectionMode(val title: String) {
    WIFI("Wi-Fi"),
    DIRECT("无线直连"),
    USB("USB"),
    BLUETOOTH("蓝牙");

    val localOnly get() = this == USB || this == BLUETOOTH
    val needsAddress get() = this == WIFI

    companion object {
        /** Debug probe compatibility entry; storage rules stay owned by [TransportSelection]. */
        fun save(context: Context, mode: ConnectionMode) = TransportSelection.writeMode(context, mode)
    }
}
