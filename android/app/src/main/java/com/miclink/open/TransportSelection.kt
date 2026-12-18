package com.miclink.open

import android.content.Context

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

    /**
     * 当前选择可申请的运行时权限（历史严格集合：含通知，不感知调试音）。
     *
     * 实际规则由 [PermissionPlanner.plan] 维护：运行时启动按 blocking/optional
     * 分类判断，不再把通知当作阻断项。此方法保留给旧调用方与既有测试。
     */
    fun requiredPermissions(sdk: Int): List<String> =
        PermissionPlanner.plan(this, debugTone = false, sdk = sdk).all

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
         * 普通界面使用的恢复规则：没有保存过的方式时返回 null（未选），绝不预选 Wi-Fi。
         * 旧版真实存在的值继续兼容：`HOTSPOT` 归 Wi-Fi；无保存值但有旧蓝牙标记时归蓝牙。
         * 未知脏值不猜成 Wi-Fi。
         */
        fun fromSavedOrNull(
            savedMode: String?,
            legacyBluetooth: Boolean = false,
            directPhoneGo: Boolean = true
        ): TransportSelection? {
            val mode: ConnectionMode? = when (savedMode) {
                null -> if (legacyBluetooth) ConnectionMode.BLUETOOTH else null
                "HOTSPOT" -> ConnectionMode.WIFI
                else -> ConnectionMode.entries.firstOrNull { it.name == savedMode }
            }
            return mode?.let { TransportSelection(it, directPhoneGo) }
        }

        /**
         * 旧设置兼容规则：旧 HOTSPOT 归 Wi-Fi（未知值亦归 Wi-Fi）；旧蓝牙标记只在
         * 无保存值时生效；直连方向默认手机建组。
         *
         * 保留给旧调用方（调试探针等）；普通界面改用 [ConnectionMemory.restore] 与
         * [fromSavedOrNull]，没有记忆时保持未选。
         */
        fun fromSaved(
            savedMode: String?,
            legacyBluetooth: Boolean = false,
            directPhoneGo: Boolean = true
        ): TransportSelection =
            fromSavedOrNull(savedMode, legacyBluetooth, directPhoneGo)
                ?: TransportSelection(ConnectionMode.WIFI, directPhoneGo)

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

        /** 普通界面的记忆读取：没有记住的方式时返回 null，不预选 Wi-Fi。 */
        fun readRemembered(context: Context): TransportSelection? {
            val prefs = context.getSharedPreferences(PREF_FILE, Context.MODE_PRIVATE)
            return ConnectionMemory(
                savedMode = prefs.getString(KEY_MODE, null),
                legacyBluetooth = prefs.getBoolean(KEY_LEGACY_BLUETOOTH, false)
            ).restore()
        }

        /** 普通界面记住连接方式；直连方向固定为“手机建组、电脑加入”。 */
        fun saveRemembered(context: Context, selection: TransportSelection) {
            val memory = ConnectionMemory().remember(selection)
            context.getSharedPreferences(PREF_FILE, Context.MODE_PRIVATE).edit()
                .putString(KEY_MODE, memory.savedMode)
                .remove(KEY_LEGACY_BLUETOOTH)
                .putBoolean(KEY_PHONE_GO, true)
                .apply()
        }

        /** 手动清空偏好：移除保存的方式与旧兼容键，下次打开回到未选状态。 */
        fun clearRemembered(context: Context) {
            context.getSharedPreferences(PREF_FILE, Context.MODE_PRIVATE).edit()
                .remove(KEY_MODE)
                .remove(KEY_LEGACY_BLUETOOTH)
                .remove(KEY_PHONE_GO)
                .apply()
        }
    }
}

/**
 * 连接方式偏好记忆（纯 JVM 值对象，SharedPreferences 的镜像）。
 *
 * 只记住“上次选的方式”；不记住是否运行、静音或正在采集。恢复只是偏好，
 * 不会自动开始采集；清空后回到未选状态。
 */
data class ConnectionMemory(
    val savedMode: String? = null,
    val legacyBluetooth: Boolean = false
) {
    /** 恢复选择；没有记忆时为 null。普通界面只恢复正式的手机建组方向。 */
    fun restore(): TransportSelection? =
        TransportSelection.fromSavedOrNull(savedMode, legacyBluetooth, directPhoneGo = true)

    /** 记住用户刚选择的方式；旧方向统一收敛为手机建组。 */
    fun remember(selection: TransportSelection): ConnectionMemory =
        ConnectionMemory(savedMode = selection.mode.name, legacyBluetooth = false)

    /** 手动清空偏好。 */
    fun clear(): ConnectionMemory = ConnectionMemory()
}
