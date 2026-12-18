package com.miclink.open

import android.Manifest
import android.os.Build

/** 权限类别：界面文案、拒绝说明与调试音替代路径都按类别取，不按原始权限字符串分叉。 */
enum class PermissionKind {
    MICROPHONE,
    NOTIFICATION,
    LOCAL_NETWORK,
    BLUETOOTH_CONNECT,
    NEARBY_WIFI_DEVICES,
    LOCATION
}

data class PermissionRequirement(
    val permission: String,
    val kind: PermissionKind,
    /** 给用户看的短名称（不带 Manifest 原文，例如“麦克风”）。 */
    val label: String,
    /** 被拒时说明：为什么需要、影响是什么。 */
    val why: String,
    /** true = 没有它不能开始采集；false = 可选（通知被拒不阻断采集）。 */
    val blocking: Boolean
)

/** 一次连接选择 + 设置 + 系统版本对应的唯一权限规划。 */
data class PermissionPlan(
    val requirements: List<PermissionRequirement>
) {
    /** 可能被申请的全部权限（顺序稳定，供调试与批量申请）。 */
    val all: List<String> get() = requirements.map { it.permission }

    /** 阻断采集的必需权限。 */
    val blocking: List<String> get() = requirements.filter { it.blocking }.map { it.permission }

    /** 可选权限（目前只有通知）。 */
    val optional: List<String> get() = requirements.filterNot { it.blocking }.map { it.permission }

    fun requirement(permission: String): PermissionRequirement? =
        requirements.firstOrNull { it.permission == permission }

    fun missingAll(granted: Set<String>): List<String> =
        all.filterNot { it in granted }

    fun missingBlocking(granted: Set<String>): List<String> =
        blocking.filterNot { it in granted }

    fun missingOptional(granted: Set<String>): List<String> =
        optional.filterNot { it in granted }
}

/**
 * 权限规划的唯一 owner。
 *
 * 旧接口 [TransportSelection.requiredPermissions] 与 [Permissions.missing] 仍表示
 * “界面可申请的全部权限 + 通知”（历史严格集合）；运行时启动与按需申请改用
 * [PermissionPlanner.plan] 的 blocking/optional 分类，通知被拒不再阻断采集，
 * 调试音开启后也不再要求麦克风。
 */
object PermissionPlanner {

    fun plan(
        selection: TransportSelection,
        debugTone: Boolean = false,
        sdk: Int
    ): PermissionPlan {
        val mode = selection.mode
        val result = mutableListOf<PermissionRequirement>()

        if (!debugTone) {
            result += PermissionRequirement(
                permission = Manifest.permission.RECORD_AUDIO,
                kind = PermissionKind.MICROPHONE,
                label = "麦克风",
                why = "没有它，手机采不到声音。允许后再点一次「开始采集」；也可以先用调试音试试连接。",
                blocking = true
            )
        }
        if (sdk >= Build.VERSION_CODES.TIRAMISU) {
            result += PermissionRequirement(
                permission = Manifest.permission.POST_NOTIFICATIONS,
                kind = PermissionKind.NOTIFICATION,
                label = "通知",
                why = "没有通知也能采集；它只用来显示正在采集的常驻入口。",
                blocking = false
            )
        }
        if (LocalNetworkPermission.required(sdk, mode == ConnectionMode.WIFI || mode == ConnectionMode.DIRECT)) {
            result += PermissionRequirement(
                permission = LocalNetworkPermission.NAME,
                kind = PermissionKind.LOCAL_NETWORK,
                label = "本地网络",
                why = "在这个 Android 版本上，通过 Wi-Fi 或无线直连等待电脑连接需要本地网络权限。",
                blocking = true
            )
        }
        if (sdk >= Build.VERSION_CODES.S && mode == ConnectionMode.BLUETOOTH) {
            result += PermissionRequirement(
                permission = Manifest.permission.BLUETOOTH_CONNECT,
                kind = PermissionKind.BLUETOOTH_CONNECT,
                label = "附近的蓝牙设备",
                why = "连接蓝牙电脑时，系统需要先允许 MicLink 访问附近的蓝牙设备。",
                blocking = true
            )
        }
        if (mode == ConnectionMode.DIRECT) {
            if (sdk >= Build.VERSION_CODES.TIRAMISU) {
                result += PermissionRequirement(
                    permission = Manifest.permission.NEARBY_WIFI_DEVICES,
                    kind = PermissionKind.NEARBY_WIFI_DEVICES,
                    label = "附近的 Wi-Fi 设备",
                    why = "建立无线直连组时，系统需要先允许 MicLink 查找附近的 Wi-Fi 设备。",
                    blocking = true
                )
            } else {
                result += PermissionRequirement(
                    permission = Manifest.permission.ACCESS_FINE_LOCATION,
                    kind = PermissionKind.LOCATION,
                    label = "定位",
                    why = "在这个 Android 版本上，建立无线直连组需要允许定位。",
                    blocking = true
                )
            }
        }
        return PermissionPlan(result)
    }
}
