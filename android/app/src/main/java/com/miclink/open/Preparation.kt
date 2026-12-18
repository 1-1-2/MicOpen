package com.miclink.open

/** 系统准备条件（Android 侧读取；未知一律为 null，不猜）。 */
data class PreparationConditions(
    val wlanEnabled: Boolean? = null,
    val bluetoothAvailable: Boolean = true,
    val bluetoothEnabled: Boolean? = null,
    val pairedDevices: Int? = null,
    val usbConnected: Boolean? = null,
    val usbDebuggingEnabled: Boolean? = null
)

/** 准备检查项标识（与界面行、启动阻断原因一一对应）。 */
enum class PreparationCheckId {
    WLAN,
    NEARBY_DEVICES_INFO,
    BLUETOOTH,
    PAIRED_DEVICES,
    BLUETOOTH_PERMISSION_INFO,
    USB_CABLE,
    USB_DEBUGGING,
    USB_AUTHORIZATION_INFO
}

enum class PreparationCheckTone { READY, TODO, INFO }

/** 检查项的唯一处理入口（真实系统页，由系统呈现）。 */
enum class PreparationFix {
    OPEN_WIFI_SETTINGS,
    OPEN_BLUETOOTH_SETTINGS,
    OPEN_DEVELOPER_SETTINGS,
    RECHECK
}

data class PreparationCheck(
    val id: PreparationCheckId,
    val label: String,
    val stateText: String,
    val tone: PreparationCheckTone,
    val actionLabel: String? = null,
    val fix: PreparationFix? = null,
    /** 只有 TODO 项才有：点击“开始采集”时写在主按钮旁的原因。 */
    val blockingReason: String? = null
)

data class PreparationNotice(
    val permission: String,
    val label: String,
    val title: String,
    val text: String,
    val optional: Boolean,
    val canSwitchToDebugTone: Boolean
)

data class PreparationModeTile(
    val mode: ConnectionMode,
    val title: String,
    val selected: Boolean
)

data class PreparationSummaryRow(
    val key: String,
    val value: String,
    val detail: String? = null
)

/** 准备屏的完整展示模型（只做展示派生，不保存连接事实）。 */
data class PreparationScreen(
    val heading: String,
    val modes: List<PreparationModeTile>,
    val methodTitle: String?,
    val description: String?,
    val checkProgress: String?,
    val checks: List<PreparationCheck>,
    val notices: List<PreparationNotice>,
    val summary: List<PreparationSummaryRow>,
    val memoryHint: String?,
    val note: String,
    val blocked: Boolean,
    val primaryLabel: String
)

/** 准备态启动决定的输入：连接选择、设置、系统条件与权限状态都来自同一份事实。 */
data class PreparationInput(
    val selection: TransportSelection? = null,
    val debugTone: Boolean = false,
    val capture: CaptureSettings = CaptureSettings(),
    val sdk: Int,
    val granted: Set<String> = emptySet(),
    val denied: Set<String> = emptySet(),
    val conditions: PreparationConditions = PreparationConditions(),
    val rememberedMode: ConnectionMode? = selection?.mode
)

/** 点击“开始采集”后的唯一决定：阻断、需要按需申请权限，或可以启动。 */
sealed interface StartDecision {
    data class Blocked(
        val reason: String,
        val checkId: PreparationCheckId? = null
    ) : StartDecision

    data class NeedsPermissions(
        val blocking: List<String>,
        val optional: List<String>
    ) : StartDecision

    data object Ready : StartDecision
}

/** 04 准备态的纯展示/决定规则。界面、权限申请与服务兜底都从这里取答案。 */
object Preparation {

    /** 2×2 方式块的固定顺序：Wi-Fi / 无线直连，蓝牙 / USB。 */
    val MODE_ORDER: List<ConnectionMode> = listOf(
        ConnectionMode.WIFI,
        ConnectionMode.DIRECT,
        ConnectionMode.BLUETOOTH,
        ConnectionMode.USB
    )

    /**
     * 方式块方向键：按 2×2 的固定顺序（Wi-Fi / 无线直连 / 蓝牙 / USB）循环前进或后退。
     * 界面层在方式块聚焦时用方向键直接切换选择，并把焦点移到新方式块上。
     */
    fun modeAfterArrow(current: ConnectionMode, forward: Boolean): ConnectionMode {
        val index = MODE_ORDER.indexOf(current).let { if (it < 0) 0 else it }
        val delta = if (forward) 1 else -1
        return MODE_ORDER[(index + delta + MODE_ORDER.size) % MODE_ORDER.size]
    }

    fun screen(input: PreparationInput): PreparationScreen {
        val selection = input.selection
        val modes = MODE_ORDER.map {
            PreparationModeTile(mode = it, title = it.title, selected = selection?.mode == it)
        }
        if (selection == null) {
            return PreparationScreen(
                heading = "请选择一个连接方式",
                modes = modes,
                methodTitle = null,
                description = null,
                checkProgress = null,
                checks = emptyList(),
                notices = emptyList(),
                summary = emptyList(),
                memoryHint = input.rememberedMode?.let { memoryHint(it) },
                note = "还不能开始：请选择方式。",
                blocked = true,
                primaryLabel = "开始采集"
            )
        }
        val mode = selection.mode
        val copy = MODE_COPY.getValue(mode)
        val checks = checks(mode, input.sdk, input.conditions)
        val required = checks.filter { it.tone != PreparationCheckTone.INFO }
        val checkProgress = if (required.isEmpty()) null else {
            "${required.count { it.tone == PreparationCheckTone.READY }} / ${required.size} 已就绪"
        }
        val blocking = checks.firstOrNull {
            it.tone == PreparationCheckTone.TODO && it.blockingReason != null
        }?.blockingReason
        val note = when {
            blocking != null -> "还不能开始：$blocking"
            input.debugTone -> "会发送 440 Hz 调试音，不会打开麦克风。"
            else -> "开始后，手机会显示电脑要填的信息。"
        }
        val plan = PermissionPlanner.plan(selection, input.debugTone, input.sdk)
        val notices = plan.requirements
            .filter { it.permission in input.denied && it.permission !in input.granted }
            .map { requirement ->
                PreparationNotice(
                    permission = requirement.permission,
                    label = requirement.label,
                    title = "「${requirement.label}」权限还没有打开。",
                    text = requirement.why,
                    optional = !requirement.blocking,
                    canSwitchToDebugTone =
                        requirement.kind == PermissionKind.MICROPHONE && !input.debugTone
                )
            }
        return PreparationScreen(
            heading = "已选择 · ${mode.title}",
            modes = modes,
            methodTitle = copy.first,
            description = copy.second,
            checkProgress = checkProgress,
            checks = checks,
            notices = notices,
            summary = summary(input),
            memoryHint = input.rememberedMode?.let { memoryHint(it) },
            note = note,
            blocked = blocking != null,
            primaryLabel = "开始采集"
        )
    }

    fun decide(input: PreparationInput): StartDecision {
        val selection = input.selection ?: return StartDecision.Blocked("请选择方式。")
        val todo = checks(selection.mode, input.sdk, input.conditions).firstOrNull {
            it.tone == PreparationCheckTone.TODO && it.blockingReason != null
        }
        if (todo != null) return StartDecision.Blocked(todo.blockingReason!!, todo.id)
        val plan = PermissionPlanner.plan(selection, input.debugTone, input.sdk)
        val missingBlocking = plan.blocking.filterNot { it in input.granted }
        val optionalToAsk = plan.optional.filterNot { it in input.granted || it in input.denied }
        return if (missingBlocking.isEmpty() && optionalToAsk.isEmpty()) {
            StartDecision.Ready
        } else {
            StartDecision.NeedsPermissions(missingBlocking, optionalToAsk)
        }
    }

    /**
     * 当前方式真实需要的准备条件。只列可判断的条件；未知写“无法判断”，不猜。
     * 权限在“开始采集”时按需申请，不在这里当成已缺失。
     */
    fun checks(
        mode: ConnectionMode,
        sdk: Int,
        conditions: PreparationConditions
    ): List<PreparationCheck> {
        return when (mode) {
            ConnectionMode.WIFI -> listOf(wlanCheck(conditions.wlanEnabled))
            ConnectionMode.DIRECT -> buildList {
                add(wlanCheck(conditions.wlanEnabled))
                if (sdk >= 33) {
                    add(
                        PreparationCheck(
                            id = PreparationCheckId.NEARBY_DEVICES_INFO,
                            label = "附近的设备",
                            stateText = "开始采集时由系统询问",
                            tone = PreparationCheckTone.INFO
                        )
                    )
                }
            }
            ConnectionMode.BLUETOOTH -> buildList {
                add(bluetoothCheck(conditions))
                if (conditions.bluetoothAvailable) {
                    add(pairedDevicesCheck(conditions.pairedDevices))
                }
                if (sdk >= 31 && conditions.bluetoothAvailable) {
                    add(
                        PreparationCheck(
                            id = PreparationCheckId.BLUETOOTH_PERMISSION_INFO,
                            label = "附近的设备",
                            stateText = "开始采集时由系统询问",
                            tone = PreparationCheckTone.INFO
                        )
                    )
                }
            }
            ConnectionMode.USB -> listOf(
                usbCableCheck(conditions.usbConnected),
                usbDebuggingCheck(conditions.usbDebuggingEnabled),
                PreparationCheck(
                    id = PreparationCheckId.USB_AUTHORIZATION_INFO,
                    label = "调试授权",
                    stateText = "首次连接时在手机上允许",
                    tone = PreparationCheckTone.INFO
                )
            )
        }
    }

    private fun wlanCheck(enabled: Boolean?): PreparationCheck = when (enabled) {
        null -> PreparationCheck(
            id = PreparationCheckId.WLAN,
            label = "无线局域网",
            stateText = "无法判断无线局域网状态",
            tone = PreparationCheckTone.INFO
        )
        true -> PreparationCheck(
            id = PreparationCheckId.WLAN,
            label = "无线局域网",
            stateText = "已开启",
            tone = PreparationCheckTone.READY
        )
        false -> PreparationCheck(
            id = PreparationCheckId.WLAN,
            label = "无线局域网",
            stateText = "未开启",
            tone = PreparationCheckTone.TODO,
            actionLabel = "去开启",
            fix = PreparationFix.OPEN_WIFI_SETTINGS,
            blockingReason = "先开启无线局域网。"
        )
    }

    private fun bluetoothCheck(conditions: PreparationConditions): PreparationCheck {
        if (!conditions.bluetoothAvailable) {
            return PreparationCheck(
                id = PreparationCheckId.BLUETOOTH,
                label = "蓝牙",
                stateText = "此设备没有蓝牙",
                tone = PreparationCheckTone.TODO,
                blockingReason = "这台设备没有蓝牙，无法使用蓝牙连接。"
            )
        }
        return when (conditions.bluetoothEnabled) {
            null -> PreparationCheck(
                id = PreparationCheckId.BLUETOOTH,
                label = "蓝牙",
                stateText = "允许「附近的蓝牙设备」权限后检查",
                tone = PreparationCheckTone.INFO
            )
            true -> PreparationCheck(
                id = PreparationCheckId.BLUETOOTH,
                label = "蓝牙",
                stateText = "已开启",
                tone = PreparationCheckTone.READY
            )
            false -> PreparationCheck(
                id = PreparationCheckId.BLUETOOTH,
                label = "蓝牙",
                stateText = "未开启",
                tone = PreparationCheckTone.TODO,
                actionLabel = "去开启",
                fix = PreparationFix.OPEN_BLUETOOTH_SETTINGS,
                blockingReason = "先打开蓝牙。"
            )
        }
    }

    private fun pairedDevicesCheck(paired: Int?): PreparationCheck = when {
        paired == null -> PreparationCheck(
            id = PreparationCheckId.PAIRED_DEVICES,
            label = "已配对设备",
            stateText = "允许「附近的蓝牙设备」权限后检查",
            tone = PreparationCheckTone.INFO
        )
        paired <= 0 -> PreparationCheck(
            id = PreparationCheckId.PAIRED_DEVICES,
            label = "已配对设备",
            stateText = "还没有配对",
            tone = PreparationCheckTone.TODO,
            actionLabel = "去配对",
            fix = PreparationFix.OPEN_BLUETOOTH_SETTINGS,
            blockingReason = "先在系统设置里和电脑配对。"
        )
        else -> PreparationCheck(
            id = PreparationCheckId.PAIRED_DEVICES,
            label = "已配对设备",
            stateText = "已配对 $paired 台",
            tone = PreparationCheckTone.READY
        )
    }

    private fun usbCableCheck(connected: Boolean?): PreparationCheck = when (connected) {
        null -> PreparationCheck(
            id = PreparationCheckId.USB_CABLE,
            label = "USB 数据线",
            stateText = "无法判断 USB 连接",
            tone = PreparationCheckTone.INFO
        )
        true -> PreparationCheck(
            id = PreparationCheckId.USB_CABLE,
            label = "USB 数据线",
            stateText = "已连接",
            tone = PreparationCheckTone.READY
        )
        false -> PreparationCheck(
            id = PreparationCheckId.USB_CABLE,
            label = "USB 数据线",
            stateText = "没有检测到数据线",
            tone = PreparationCheckTone.TODO,
            actionLabel = "重新检查",
            fix = PreparationFix.RECHECK,
            blockingReason = "先用 USB 数据线把手机连到电脑。"
        )
    }

    private fun usbDebuggingCheck(enabled: Boolean?): PreparationCheck = when (enabled) {
        null -> PreparationCheck(
            id = PreparationCheckId.USB_DEBUGGING,
            label = "USB 调试",
            stateText = "无法判断 USB 调试状态",
            tone = PreparationCheckTone.INFO
        )
        true -> PreparationCheck(
            id = PreparationCheckId.USB_DEBUGGING,
            label = "USB 调试",
            stateText = "已开启",
            tone = PreparationCheckTone.READY
        )
        false -> PreparationCheck(
            id = PreparationCheckId.USB_DEBUGGING,
            label = "USB 调试",
            stateText = "未开启",
            tone = PreparationCheckTone.TODO,
            actionLabel = "去开启",
            fix = PreparationFix.OPEN_DEVELOPER_SETTINGS,
            blockingReason = "先打开 USB 调试。"
        )
    }

    private fun summary(input: PreparationInput): List<PreparationSummaryRow> {
        if (input.debugTone) {
            return listOf(
                PreparationSummaryRow(
                    key = "声音来自",
                    value = "调试音 · 440 Hz",
                    detail = "不打开麦克风、不经过系统效果"
                ),
                PreparationSummaryRow(key = "系统处理", value = "不使用系统效果")
            )
        }
        val source = audioSourceName(input.capture.audioSource)
        val device = if (input.capture.micDeviceId == CaptureSettings.MIC_DEVICE_AUTO) {
            "跟随系统"
        } else {
            "已选设备"
        }
        val effects = buildList {
            if (input.capture.noiseSuppressor) add("降噪")
            if (input.capture.echoCanceler) add("回声消除")
            if (input.capture.gainControl) add("自动增益")
        }
        return listOf(
            PreparationSummaryRow(
                key = "声音来自",
                value = "$source · $device",
                detail = "点这里打开「采集设置」调整"
            ),
            PreparationSummaryRow(
                key = "系统处理",
                value = if (effects.isEmpty()) "全部关闭" else effects.joinToString(" · "),
                detail = "效果是否生效取决于系统 · 点这里调整"
            )
        )
    }

    private fun audioSourceName(id: Int): String = when (id) {
        AudioSourceIds.MIC -> "麦克风"
        AudioSourceIds.VOICE_RECOGNITION -> "语音识别"
        AudioSourceIds.VOICE_COMMUNICATION -> "语音通话"
        AudioSourceIds.CAMCORDER -> "摄像录音"
        AudioSourceIds.UNPROCESSED -> "原始数据"
        else -> "默认"
    }

    private fun memoryHint(mode: ConnectionMode): String =
        "上次用「${mode.title}」。MicLink 不会自己开麦，等你点「开始采集」。"

    private val MODE_COPY: Map<ConnectionMode, Pair<String, String>> = mapOf(
        ConnectionMode.WIFI to (
            "同一个 Wi-Fi 就好" to
                "把手机和电脑连到同一个 Wi-Fi。没有 Wi-Fi 时，也可以开手机热点，让电脑加入。"
            ),
        ConnectionMode.DIRECT to (
            "手机建组，电脑加入" to
                "开始后手机会建立一个无线直连组，并显示组名与口令。在电脑的 MicLink 里选「无线直连」加入它。"
            ),
        ConnectionMode.BLUETOOTH to (
            "配对一次，之后直接选" to
                "先在系统设置里把手机和电脑配对，并打开蓝牙。开始后，在电脑的 MicLink 里选择这台手机。"
            ),
        ConnectionMode.USB to (
            "插上线，就稳一点" to
                "用 USB 数据线把手机连到电脑，并打开 USB 调试、授权这台电脑。电脑端需要 Google Platform-Tools（ADB）。"
            )
    )
}
