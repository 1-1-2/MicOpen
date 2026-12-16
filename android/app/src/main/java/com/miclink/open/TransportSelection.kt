package com.miclink.open

import android.Manifest
import android.content.Context
import android.os.Build

/**
 * 连接选择（连接方式 + 无线直连方向）的唯一 owner。
 *
 * - 从旧设置结构读入并保持升级兼容：旧 `HOTSPOT` 归 Wi-Fi；旧 `bluetooth` 标记只在
 *   没有保存值时生效；未知值归 Wi-Fi；直连方向默认手机建组。旧方向值（`direct_phone_go`）
 *   原样保留，升级不丢选择。
 * - 向旧设置结构写出兼容数据（继续使用原设置键，并移除旧蓝牙标记）。
 * - 派生方向提示、所需权限与启动输入；界面、权限规划、服务启动都只从这里取答案。
 */
data class TransportSelection(
    val mode: ConnectionMode,
    val directPhoneGo: Boolean = true
) {
    val localOnly: Boolean get() = mode.localOnly
    val needsAddress: Boolean get() = mode.needsAddress

    /** 准备说明（与当前方向一致，不再在手机加入电脑组时提示手机建组）。 */
    fun preparation(): String = when (mode) {
        ConnectionMode.WIFI ->
            "手机与电脑连接同一路由器，或让电脑连接手机热点。启动后，在 Windows 选择 Wi-Fi 并填写手机 IP。"
        ConnectionMode.DIRECT ->
            if (directPhoneGo)
                "手机建组：保持 Wi-Fi 开启，点击启动后手机会建立直连组并显示组名与口令，在 Windows 用 2.4GHz 无线网卡加入。旧版 Android 可能需要定位开关。若要沿用旧方向（电脑建组、手机加入），在下方切换为「手机加入电脑组」。"
            else
                "手机加入电脑组：电脑先建组并等待，手机点击启动后搜索并加入电脑。旧版 Android 可能需要定位开关。若要改用手机建组（电脑加入手机组），在下方切换为「手机建组」。"
        ConnectionMode.USB ->
            "先用数据线连接电脑，开启 USB 调试并允许这台电脑调试。启动后，在 Windows 选择 USB；无需填写手机 IP。"
        ConnectionMode.BLUETOOTH ->
            "先开启蓝牙，在系统设置中与电脑配对。启动后，在 Windows 选择蓝牙和已配对的手机；无需填写 IP。"
    }

    /** 直连方向说明（与选择一致）。 */
    fun directionHint(): String = if (directPhoneGo)
        "手机建组：保持 Wi-Fi 开启，点下方“启动”后手机建立直连组并显示组名与口令，电脑用 2.4GHz 无线网卡加入。"
    else
        "手机加入电脑组（旧方向，可回退对照）：电脑先建组并等待，手机点“启动”后搜索并加入电脑。"

    /** 启动步骤提示（与选择一致；手机建组不应再提示去搜索电脑）。 */
    fun stepHint(): String = when {
        mode == ConnectionMode.DIRECT && directPhoneGo ->
            "2. 点击下方“启动”建立直连组，组名与口令就绪后显示，等待电脑加入。"
        mode == ConnectionMode.DIRECT ->
            "2. 电脑进入等待状态后，点击下方“启动”搜索电脑。"
        else ->
            "2. 准备完成后点击下方“启动”，等待 Windows 连接。"
    }

    /** 当前选择所需的运行时权限（按系统版本；与已授予集合无关）。 */
    fun requiredPermissions(sdk: Int): List<String> {
        val required = mutableListOf<String>()
        required.add(Manifest.permission.RECORD_AUDIO)
        if (sdk >= Build.VERSION_CODES.TIRAMISU) {
            required.add(Manifest.permission.POST_NOTIFICATIONS)
        }
        if (LocalNetworkPermission.required(sdk, mode == ConnectionMode.WIFI || mode == ConnectionMode.DIRECT)) {
            required.add(LocalNetworkPermission.NAME)
        }
        if (sdk >= Build.VERSION_CODES.S && mode == ConnectionMode.BLUETOOTH) {
            required.add(Manifest.permission.BLUETOOTH_CONNECT)
        }
        if (mode == ConnectionMode.DIRECT) {
            required.add(
                if (sdk >= Build.VERSION_CODES.TIRAMISU) Manifest.permission.NEARBY_WIFI_DEVICES
                else Manifest.permission.ACCESS_FINE_LOCATION
            )
        }
        return required
    }

    /** 启动服务请求携带的完整选择（方式 + 方向）。 */
    fun startExtras(): Map<String, Any> = mapOf(
        START_MODE to mode.name,
        START_PHONE_GO to directPhoneGo
    )

    /** 写入旧设置结构（键名不变）。 */
    fun save(context: Context) {
        context.getSharedPreferences(PREF_FILE, Context.MODE_PRIVATE).edit()
            .putString(KEY_MODE, mode.name)
            .remove(KEY_LEGACY_BLUETOOTH)
            .putBoolean(KEY_PHONE_GO, directPhoneGo)
            .apply()
    }

    companion object {
        private const val PREF_FILE = "transport"
        private const val KEY_MODE = "mode"
        private const val KEY_LEGACY_BLUETOOTH = "bluetooth"
        private const val KEY_PHONE_GO = "direct_phone_go"

        /** 启动请求 extra：完整选择（mode 名称 + 方向）。 */
        const val START_MODE = "extra.selection_mode"
        const val START_PHONE_GO = "extra.selection_phone_go"

        fun read(context: Context): TransportSelection {
            val prefs = context.getSharedPreferences(PREF_FILE, Context.MODE_PRIVATE)
            return fromSaved(
                savedMode = prefs.getString(KEY_MODE, null),
                legacyBluetooth = prefs.getBoolean(KEY_LEGACY_BLUETOOTH, false),
                directPhoneGo = prefs.getBoolean(KEY_PHONE_GO, true)
            )
        }

        fun save(context: Context, selection: TransportSelection) = selection.save(context)

        /**
         * 旧设置兼容规则：旧 HOTSPOT 归 Wi-Fi（未知值亦归 Wi-Fi）；旧蓝牙标记只在
         * 无保存值时生效；直连方向默认手机建组。
         */
        fun fromSaved(
            savedMode: String?,
            legacyBluetooth: Boolean = false,
            directPhoneGo: Boolean = true
        ): TransportSelection {
            val mode = ConnectionMode.entries.firstOrNull { it.name == savedMode }
                ?: if (savedMode == null && legacyBluetooth) ConnectionMode.BLUETOOTH else ConnectionMode.WIFI
            return TransportSelection(mode, directPhoneGo)
        }

        /** 解析启动请求；缺少任一部分或方式未知时返回 null（不猜默认值）。 */
        fun fromStartExtras(extras: Map<String, Any?>): TransportSelection? {
            val mode = ConnectionMode.entries.firstOrNull { it.name == extras[START_MODE] } ?: return null
            val phoneGo = extras[START_PHONE_GO] as? Boolean ?: return null
            return TransportSelection(mode, phoneGo)
        }

        /**
         * 调试探针仍经 `ConnectionMode.save(this, mode)` 写入方式；持久化键规则只在
         * 这里维护，旧蓝牙标记随写入移除，方向值保持不变。
         */
        internal fun writeMode(context: Context, mode: ConnectionMode) {
            context.getSharedPreferences(PREF_FILE, Context.MODE_PRIVATE).edit()
                .putString(KEY_MODE, mode.name)
                .remove(KEY_LEGACY_BLUETOOTH)
                .apply()
        }
    }
}
