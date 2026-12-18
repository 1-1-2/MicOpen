package com.miclink.open

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import android.os.Build
import androidx.core.content.ContextCompat

/**
 * Permissions -- 权限需求与运行时申请。
 *
 * 权限需求是“连接选择 + 系统版本 + 已授予集合”的纯函数：界面提示、权限申请与
 * 服务启动校验共用同一规则（需求清单由 [TransportSelection.requiredPermissions] 派生）。
 * Android 侧只负责把已授予集合读出来。
 *
 * 申请动作统一走 Activity Result API（`ActivityResultContracts.RequestMultiplePermissions`）：
 * 由调用方注册 launcher 并发起，结果回调里重新检查 [allGranted] 判定成败
 * （不信任回调 Map 本身，兼容"用户直接划掉对话框"等返回空 Map 的行为）。
 */
object Permissions {

    /** 可能被要求授予的全部权限（用于把系统已授予集合读成集合）。 */
    private val knownPermissions: List<String> = listOf(
        Manifest.permission.RECORD_AUDIO,
        Manifest.permission.POST_NOTIFICATIONS,
        Manifest.permission.BLUETOOTH_CONNECT,
        Manifest.permission.NEARBY_WIFI_DEVICES,
        Manifest.permission.ACCESS_FINE_LOCATION,
        LocalNetworkPermission.NAME
    )

    /**
     * 纯函数：选择 + 调试音设置 + SDK 决定的完整权限规划（唯一规划入口）。
     * 运行时按 blocking/optional 判断；[required]/[missing]/[allGranted] 是保留给
     * 既有选择/权限测试与旧调用方的历史严格集合（含通知、不感知调试音）。
     */
    fun plan(selection: TransportSelection, debugTone: Boolean, sdk: Int = Build.VERSION.SDK_INT): PermissionPlan =
        PermissionPlanner.plan(selection, debugTone, sdk)

    /** 纯函数：选择 + SDK 决定的可申请权限（顺序稳定；历史严格集合）。 */
    fun required(selection: TransportSelection, sdk: Int = Build.VERSION.SDK_INT): List<String> =
        PermissionPlanner.plan(selection, debugTone = false, sdk = sdk).all

    /** 纯函数：选择 + SDK + 已授予集合 -> 尚未授予的权限（历史严格集合，含通知）。 */
    fun missing(selection: TransportSelection, sdk: Int = Build.VERSION.SDK_INT, granted: Set<String>): List<String> =
        PermissionPlanner.plan(selection, debugTone = false, sdk = sdk).missingAll(granted)

    /** 纯函数：历史严格集合是否全部已授予（按需启动请用 [plan] 的 blocking）。 */
    fun allGranted(selection: TransportSelection, sdk: Int = Build.VERSION.SDK_INT, granted: Set<String>): Boolean =
        missing(selection, sdk, granted).isEmpty()

    /** 系统已授予集合（Android 侧读取；不参与规则判断）。 */
    fun granted(context: Context): Set<String> =
        knownPermissions.filter {
            ContextCompat.checkSelfPermission(context, it) == PackageManager.PERMISSION_GRANTED
        }.toSet()

    /** 当前选择下缺少的权限（界面申请与服务启动校验共用）。 */
    fun missing(context: Context, selection: TransportSelection): List<String> =
        missing(selection, Build.VERSION.SDK_INT, granted(context))

    fun allGranted(context: Context, selection: TransportSelection): Boolean =
        missing(context, selection).isEmpty()

    /** 给用户看的权限说明（被拒绝时展示）。 */
    fun describeMissing(missing: List<String>): String {
        if (missing.isEmpty()) {
            return "权限已就绪"
        }
        val names = missing.map { nameOf(it) }
        return "缺少权限：${names.joinToString("、")}"
    }

    fun describeMissing(selection: TransportSelection, sdk: Int, granted: Set<String>): String =
        describeMissing(missing(selection, sdk, granted))

    fun describeMissing(context: Context, selection: TransportSelection): String =
        describeMissing(missing(context, selection))

    /** 权限 -> 中文名（避免把 Manifest.permission.* 原文丢给用户）。 */
    fun nameOf(permission: String): String = when (permission) {
        Manifest.permission.RECORD_AUDIO -> "麦克风（RECORD_AUDIO）"
        Manifest.permission.POST_NOTIFICATIONS -> "通知（POST_NOTIFICATIONS）"
        Manifest.permission.NEARBY_WIFI_DEVICES -> "附近的 Wi-Fi 设备"
        Manifest.permission.ACCESS_FINE_LOCATION -> "定位（无线直连发现设备所需）"
        Manifest.permission.BLUETOOTH_CONNECT -> "附近的蓝牙设备"
        LocalNetworkPermission.NAME -> "本地网络（连接电脑所需）"
        else -> permission
    }
}
