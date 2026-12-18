package com.miclink.open

import android.bluetooth.BluetoothManager
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.net.wifi.WifiManager
import android.os.Build
import android.provider.Settings

/**
 * Android 侧实读准备条件（WLAN / 蓝牙 / USB 数据线 / USB 调试）。
 *
 * 只读、不修改任何系统网络或开关；读不到（权限不足、系统不提供）一律返回 null，
 * 由 [Preparation] 显示“无法判断”，不猜测。处理入口是真实系统设置页，返回后由
 * [MainActivity.onResume] 再读一次，检查随之通过。
 */
class PreparationConditionsReader(private val context: Context) {

    fun read(): PreparationConditions {
        val wlanEnabled = try {
            context.getSystemService(WifiManager::class.java)?.isWifiEnabled
        } catch (_: Throwable) {
            null
        }

        val adapter = try {
            context.getSystemService(BluetoothManager::class.java)?.adapter
        } catch (_: Throwable) {
            null
        }
        val bluetoothAvailable = adapter != null
        val bluetoothEnabled = try {
            adapter?.isEnabled
        } catch (_: Throwable) {
            null
        }
        val pairedDevices = try {
            adapter?.bondedDevices?.size
        } catch (_: Throwable) {
            null
        }

        val usbConnected = readUsbConnected()
        val usbDebuggingEnabled = try {
            Settings.Global.getInt(context.contentResolver, Settings.Global.ADB_ENABLED, 0) == 1
        } catch (_: Throwable) {
            null
        }

        return PreparationConditions(
            wlanEnabled = wlanEnabled,
            bluetoothAvailable = bluetoothAvailable,
            bluetoothEnabled = bluetoothEnabled,
            pairedDevices = pairedDevices,
            usbConnected = usbConnected,
            usbDebuggingEnabled = usbDebuggingEnabled
        )
    }

    /**
     * 手机作为 USB 设备插到主机（电脑）时，UsbManager.deviceList 是空的（那是主机模式下
     * 的外设列表）。系统 USB 状态粘性广播的 connected/configured 才表示数据线已接到主机；
     * 适配器没有该广播时返回 null（无法判断）。
     */
    private fun readUsbConnected(): Boolean? {
        return try {
            val filter = IntentFilter(ACTION_USB_STATE)
            val sticky = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                context.registerReceiver(null, filter, Context.RECEIVER_NOT_EXPORTED)
            } else {
                @Suppress("UnspecifiedRegisterReceiverFlag")
                context.registerReceiver(null, filter)
            } ?: return null
            sticky.getBooleanExtra(EXTRA_USB_CONNECTED, false) ||
                sticky.getBooleanExtra(EXTRA_USB_CONFIGURED, false)
        } catch (_: Throwable) {
            null
        }
    }

    private companion object {
        const val ACTION_USB_STATE = "android.hardware.usb.action.USB_STATE"
        const val EXTRA_USB_CONNECTED = "connected"
        const val EXTRA_USB_CONFIGURED = "configured"
    }
}
