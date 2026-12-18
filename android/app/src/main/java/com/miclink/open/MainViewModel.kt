package com.miclink.open

import android.os.Handler
import android.os.Looper
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.lifecycle.ViewModel
import com.miclink.open.theme.AppPalette
import com.miclink.open.theme.CalmAppearance
import com.miclink.open.theme.ThemeMode
import com.miclink.open.theme.ThemeState
import com.miclink.open.ui.navigation.HomeFocus
import com.miclink.open.ui.navigation.HomeTab
import com.miclink.open.ui.navigation.backTargetFrom

/** 采集设置调整瞬态的计时接缝：应用在主线程 1.5 秒后回调；纯 JVM 测试可手动推进。 */
fun interface CaptureAdjustScheduler {
    fun schedule(delayMs: Long, onElapsed: () -> Unit)
}

private object MainThreadCaptureAdjustScheduler : CaptureAdjustScheduler {
    override fun schedule(delayMs: Long, onElapsed: () -> Unit) {
        Handler(Looper.getMainLooper()).postDelayed(onElapsed, delayMs)
    }
}

/**
 * 主界面状态：配置 + 服务状态 + 会话统计。
 *
 * 全部由 [MainActivity] 从服务回调 / SharedPreferences 灌入；
 * Compose 侧只读 [uiState]，不直接碰服务（关注点分离，旋转屏后状态不丢）。
 *
 * 数据诚实性（定稿规范 D-16）：延迟 / 丢包 app 不测量，UI 恒显示「—」，
 * 本状态不提供任何遥测字段；时长取自服务记录的回话开始时刻（真实值）。
 */
data class MainUiState(
    // 可编辑配置（启动服务时锁定）
    val controlPortText: String = Prefs.DEFAULT_CONTROL_PORT.toString(),
    /**
     * 上一次输入被 5 位上限截掉的位数（0 = 未截断）。
     *
     * QA 缺陷 D-04：粘贴 30 位旧实现只静默留前 5 位、无任何提示。这里把"被忽略了
     * 几位"带到 UI，输入框下方明示（校验链路不变：数字过滤 → take(5) → 1..65535
     * → 启动时明确拒绝）。
     */
    val controlPortDropped: Int = 0,
    val volume: Int = Prefs.DEFAULT_VOLUME,
    val debugTone: Boolean = false,
    /**
     * 发送静音开关（瞬态 UI 状态，不落盘；只停发送，不停采集与连接）。
     * 静音时保留所选档位，只把实际送给协议的音量压成 0；取消静音恢复所选档位。
     */
    val muted: Boolean = false,
    // 采集选项（音源 / 麦克风 / 系统效果）：与端口不同，录音中也可改，即时生效
    val capture: CaptureSettings = CaptureSettings(),
    /** 最近一次选择输入设备时知道的展示名（拔出后仍能说清用户选的是哪一个）。 */
    val selectedMicDeviceLabel: String? = null,
    /** 本次会话服务真实确认已启用的系统效果（不是用户选择）。 */
    val confirmedEffects: Set<CaptureEffect> = emptySet(),
    // 当前实际生效的输入设备（AudioRecord.getRoutedDevice；未录音为 null）
    val routedDeviceLabel: String? = null,
    // 服务状态
    val state: String = MicCaptureService.STATE_IDLE,
    val detail: String = "",
    val listeningAddress: String = "",
    val directSearching: Boolean = false,
    val directPeers: List<DirectPeer> = emptyList(),
    val directConnecting: Boolean = false,
    /** 连接选择（方式 + 直连方向）；没有记住也未被选择时为 null，绝不预选 Wi-Fi。 */
    val selection: TransportSelection? = null,
    /** 已记住的偏好方式（只用于“上次用…”提示；不是运行状态）。 */
    val rememberedMode: ConnectionMode? = null,
    /** 系统准备条件（WLAN/蓝牙/USB 等；未知为 null）。 */
    val conditions: PreparationConditions = PreparationConditions(),
    /** 系统当前已授予的权限（Activity 每次刷新实读）。 */
    val grantedPermissions: Set<String> = emptySet(),
    /** 已尝试申请但仍被拒的权限；授予后自动移出，不落盘。 */
    val deniedPermissions: Set<String> = emptySet(),
    /** 等待系统权限回调的申请（权限列表 + 获批后是否继续开始采集）。 */
    val pendingPermissionRequest: PendingPermissionRequest? = null,
    /** 手机建组后展示的组名 / 口令（无组时为 null）。 */
    val directGroup: DirectGroupCredential? = null,
    /** 实时事件日志快照（后台记录一直更新，即使「排查」当前暂停展示）。 */
    val eventLog: EventLog.Snapshot = AppLog.snapshot(),
    /** 「排查」是否暂停更新：暂停时展示 / 复制都用 [frozenLog]。 */
    val logPaused: Boolean = false,
    /** 按下暂停那一刻的冻结快照；未暂停为 null。清空会连它一起清掉。 */
    val frozenLog: EventLog.Snapshot? = null,
    /** 最近一次复制日志快照的可见反馈（成功或失败都如实显示）。 */
    val logCopyFeedback: CopyFeedback? = null,
    /** 本回推流会话开始时刻（SystemClock.elapsedRealtime；0 = 无会话，时长显示「—」）。 */
    val sessionStartElapsedMs: Long = 0L,
    /** 网络传输方式（ConnectivityManager 实读；空 = 未知，UI 显示「—」）。 */
    val transport: String = "",
    /**
     * 本次会话协商的采样率（Hz；0 = 尚未协商）。
     *
     * 由 PC 客户端在 CONFIG 握手时选档（规格 v1 第 2.2 节），手机侧按该值开
     * AudioRecord；采集设置页「采样率」只读行显示它（R-18）。
     */
    val negotiatedSampleRate: Int = 0,
    /**
     * R-38a：对账回执状态（空闲 / 等回执 / 正常 / 对方未回执）。
     * 值来自服务侧 [MicCaptureService.reconcileStatus]，不是 UI 自己编的。
     */
    val reconcileStatus: ReconcileStatus = ReconcileStatus.IDLE,
    /** R-38a：真实丢包（千分比）；null = 无回执或还没发过包（UI 显示「—」）。 */
    val reconcileLossPermille: Int? = null,
    // 统计（轮询）
    val packets: Long = 0L,
    val bytes: Long = 0L,
    val failures: Int = 0,
    // 电平（保留服务回调链路；定稿主页不渲染电平表，见 onLevel 注释）
    val rmsDb: Float = LevelMeter.SILENCE_DB,
    val peakDb: Float = LevelMeter.SILENCE_DB,
    // 错误提示（一次性事件，UI 展示后应调 [consumeMessage]）
    val error: String? = null,
    // 非致命提示（一次性事件，服务仍在运行；与 error 共用同一弹窗，error 优先）
    val message: String? = null,
    // 「停止」二次确认待决（C-05：主页按钮与通知停止共用同一确认路径）
    val stopConfirmPending: Boolean = false,
    /** 用户已确认停止，等待服务回报结束；这期间显示「正在停止…」。 */
    val stopping: Boolean = false,
    /** 运行中采集设置正在重建（约 1.5 秒）：表归零、不再写「正在发送」。 */
    val adjustingCapture: Boolean = false,
    /** 从后台返回 / 重新绑定服务，尚未拿到服务的当前真实状态：不展示旧成功。 */
    val revalidating: Boolean = false,
    /** 本次会话的服务错误事实（发射态错误屏展示；与一次性 error 弹窗分开）。 */
    val serviceError: String? = null
) {
    /** DIRECT 方向：true = 手机建组（GO，默认），false = 手机加入电脑组（旧对照路径）。 */
    val directPhoneGo: Boolean get() = selection?.directPhoneGo == true

    /**
     * 是否处于一次采集会话中（含错误屏与停止中）。
     * 只从本状态派生，保证 Compose 能观察到变化；不再直接读服务的全局布尔。
     */
    val isRunning: Boolean
        get() = Transmit.isLiveState(state) || stopping || state == MicCaptureService.STATE_ERROR

    /** 媒体是否真的在发送（调整采集期间为 false，避免把重建当成发送中）。 */
    val isStreaming: Boolean
        get() = state == MicCaptureService.STATE_STREAMING && !adjustingCapture
}

/** 一次按需权限申请：记下当时申请了什么，回调后据此说明被拒项。 */
data class PendingPermissionRequest(
    val permissions: Set<String>,
    val startAfterGrant: Boolean
)

/** 把主界面状态折成 04 准备态的纯输入（界面、权限申请、启动决定共用）。 */
fun MainUiState.preparationInput(sdk: Int): PreparationInput = PreparationInput(
    selection = selection,
    debugTone = debugTone,
    capture = capture,
    sdk = sdk,
    granted = grantedPermissions,
    denied = deniedPermissions,
    conditions = conditions,
    rememberedMode = rememberedMode
)

/** 把主界面状态折成 04 发射态的纯输入（界面只绘制 [Transmit.screen] 的结果）。 */
fun MainUiState.transmitInput(nowElapsedMs: Long): TransmitInput = TransmitInput(
    state = state,
    detail = detail,
    mode = selection?.mode,
    debugTone = debugTone,
    stopping = stopping,
    adjusting = adjustingCapture,
    revalidating = revalidating,
    errorMessage = serviceError,
    volume = volume,
    sendMuted = muted,
    rmsDb = rmsDb,
    peakDb = peakDb,
    sessionStartElapsedMs = sessionStartElapsedMs,
    nowElapsedMs = nowElapsedMs,
    listeningAddress = listeningAddress,
    controlPortText = controlPortText,
    directGroup = directGroup
)

/** 把主界面状态折成 04「本次连接」抽屉的纯输入（只带会话真正用到的字段）。 */
fun MainUiState.connectionSheetInput(): ConnectionSheetInput = ConnectionSheetInput(
    state = state,
    stopping = stopping,
    revalidating = revalidating,
    adjusting = adjustingCapture,
    mode = selection?.mode,
    debugTone = debugTone,
    listeningAddress = listeningAddress,
    controlPortText = controlPortText,
    negotiatedSampleRate = negotiatedSampleRate,
    directGroup = directGroup
)

/**
 * MainViewModel -- 主界面的唯一状态容器。
 *
 * 不持有 Service 引用（避免泄漏）：Activity 在 onStart 绑定服务后，
 * 通过 [onServiceState] / [onLevel] / [pollStats] 把状态推进来。
 * 用 Compose [mutableStateOf] 而非 StateFlow：单屏应用无需引入协程依赖。
 */
class MainViewModel(
    private val adjustScheduler: CaptureAdjustScheduler = MainThreadCaptureAdjustScheduler,
    /** 进程内事件日志环：应用里就是 [AppLog.buffer]；纯 JVM 测试可注入自己的。 */
    private val log: EventLog = AppLog.buffer
) : ViewModel() {
    private var pendingDirectPeer: String? = null
    private var pendingDirectRefresh = false
    private var pendingDirectReread = false
    private var selectionStore: ((TransportSelection) -> Unit)? = null
    private var clearSelectionStore: (() -> Unit)? = null
    fun connectDirectPeer(id: String) { pendingDirectPeer = id }
    fun refreshDirectPeers() { pendingDirectRefresh = true }

    /** 无线直连“再读取一次”：下一次轮询只让会话重新读系统组信息，不建组、不改任何设置。 */
    fun requestDirectReread() { pendingDirectReread = true }

    /**
     * 连接方式切换（未运行时）：落盘并更新界面选择。
     * 直连方向固定为“手机建组、电脑加入”，普通界面不再提供旧方向切换。
     */
    fun onTransportModeChanged(mode: ConnectionMode) {
        if (uiState.isRunning) return
        if (uiState.selection?.mode == mode) return
        val selection = TransportSelection(mode = mode, directPhoneGo = true)
        applySelection(selection, clearGroup = true)
        uiState = uiState.copy(rememberedMode = mode)
        selectionStore?.invoke(selection)
    }

    /** 手动清空记住的连接方式：回到未选状态，不预选 Wi-Fi，也不自动开始。 */
    fun clearRememberedMode() {
        if (uiState.isRunning) return
        uiState = uiState.copy(
            selection = null,
            rememberedMode = null,
            directGroup = null,
            deniedPermissions = emptySet(),
            pendingPermissionRequest = null
        )
        clearSelectionStore?.invoke()
    }

    private fun applySelection(selection: TransportSelection, clearGroup: Boolean) {
        uiState = uiState.copy(
            selection = selection,
            directGroup = if (clearGroup) null else uiState.directGroup,
            pendingPermissionRequest = null
        )
    }

    /** Activity 实读的系统条件与已授予权限（返回设置页或授权结果后刷新）。 */
    fun onEnvironment(granted: Set<String>, conditions: PreparationConditions) {
        uiState = uiState.copy(
            grantedPermissions = granted,
            deniedPermissions = uiState.deniedPermissions - granted,
            conditions = conditions
        )
    }

    /** 记录本次按需申请了哪些权限（系统回调后用来归因被拒项）。 */
    fun onPermissionsRequested(permissions: Set<String>, startAfterGrant: Boolean) {
        uiState = uiState.copy(
            pendingPermissionRequest = PendingPermissionRequest(permissions, startAfterGrant)
        )
    }

    /** 取出并清掉等待中的权限申请（Activity Result 回调消费）。 */
    fun consumePendingPermissionRequest(): PendingPermissionRequest? {
        val pending = uiState.pendingPermissionRequest
        if (pending != null) uiState = uiState.copy(pendingPermissionRequest = null)
        return pending
    }

    /**
     * 权限回调后的真实结果：记录被拒项；之后某次授权/去设置允许，
     * [onEnvironment] 会把新授予的权限从拒绝集合里移除，提示随之消失。
     */
    fun onPermissionResult(attempted: Set<String>, granted: Set<String>) {
        uiState = uiState.copy(
            grantedPermissions = granted,
            deniedPermissions = (uiState.deniedPermissions + attempted) - granted
        )
    }

    /**
     * 「排查」清空：清掉实时日志，也清掉暂停时的冻结快照（对应快照一起清），
     * 并收起上一次的复制反馈。仍在暂停时，后台新事件不会让已清空的视图复活，
     * 直到用户点「继续更新」。
     */
    fun clearEventLog(): EventLog.Snapshot {
        val empty = log.clear()
        uiState = uiState.copy(
            eventLog = empty,
            frozenLog = if (uiState.logPaused) empty else null,
            logCopyFeedback = null
        )
        return empty
    }

    /** 「排查」暂停 / 继续更新：暂停时冻结当前快照；后台记录不受影响。 */
    fun toggleLogPause() {
        if (uiState.logPaused) {
            // 继续更新：立刻取一次最新实时快照，不用等下一次 500ms 轮询。
            uiState = uiState.copy(
                logPaused = false,
                frozenLog = null,
                eventLog = log.snapshot(),
                logCopyFeedback = null
            )
        } else {
            val snapshot = log.snapshot()
            uiState = uiState.copy(
                logPaused = true,
                frozenLog = snapshot,
                eventLog = snapshot,
                logCopyFeedback = null
            )
        }
    }

    /**
     * 「排查」复制当前快照：暂停时复制冻结快照，否则复制此刻的最新快照。
     * 只有系统剪贴板接受写入才反馈「已复制」；被拒绝 / 抛错 / 没有通道都如实说失败。
     * 空日志不写剪贴板、也不假装复制。
     */
    fun copyLogSnapshot(): CopyFeedback {
        val paused = uiState.logPaused
        val snapshot = if (paused) uiState.frozenLog ?: EventLog.Snapshot(0, "", 0, 0) else log.snapshot()
        if (snapshot.count == 0 || snapshot.text.isBlank()) {
            val feedback = CopyFeedback(success = false, message = "还没有记录可以复制。")
            uiState = uiState.copy(
                eventLog = if (paused) uiState.eventLog else snapshot,
                logCopyFeedback = feedback
            )
            return feedback
        }
        val accepted = try {
            clipboardWriter?.write("MicLink 排查日志", snapshot.text) == true
        } catch (t: Throwable) {
            false
        }
        val feedback = if (accepted) {
            val message = if (paused) {
                "已复制暂停时的 ${snapshot.count} 条记录。"
            } else {
                "已复制 ${snapshot.count} 条记录。"
            }
            CopyFeedback(success = true, message = message)
        } else {
            CopyFeedback(
                success = false,
                message = "复制没有成功：系统剪贴板拒绝了这次写入。记录还在，可以长按文字手动复制。"
            )
        }
        uiState = uiState.copy(
            eventLog = if (paused) uiState.eventLog else snapshot,
            logCopyFeedback = feedback
        )
        return feedback
    }

    var uiState: MainUiState by mutableStateOf(MainUiState(eventLog = log.snapshot()))
        private set

    /**
     * 主题设置（与运行参数分离）：
     * 运行参数是"启动服务前锁定"的编辑态，主题是"改完立刻生效并落盘"的偏好态，
     * 两者生命周期不同，混在一个 state 里会让"什么时候该写盘"变糊。
     */
    var themeState: ThemeState by mutableStateOf(ThemeState())
        private set

    /** 主题存储（[loadTheme] 时保留引用；Prefs 持有 applicationContext，无泄漏风险）。 */
    private var themeStore: Prefs? = null

    /**
     * 配置存储（[loadConfig] 时保留引用）：采集选项每次变更即时落盘用。
     * 与 [themeStore] 分开命名：主题与运行配置的写盘时机不同（见类注释）。
     */
    private var configStore: Prefs? = null

    /** 有待推送给运行中服务的采集选项（下次 [pushCaptureSettings] 时同步）。 */
    private var capturePushPending = false

    /** 有待推送给运行中服务的协议音量（主页点轨 / 静音开关变更后置位）。 */
    private var volumePushPending = false

    /** 调试音在运行中改变（服务需要重建或释放采集链路，改变音频来源）。 */
    private var debugTonePushPending = false

    /** Activity 注入的真实系统剪贴板通道；未注入 / 被拒绝时复制如实失败。 */
    var clipboardWriter: ClipboardWriter? = null

    /**
     * Activity 在服务绑定期间注入的即时控制通道：音量 / 发送静音一改就推给服务，
     * 不等 500ms 轮询；Activity 在 onStop 清空，不长期持有服务引用。
     */
    var immediateVolumeSink: ((Int) -> Unit)? = null

    /** Activity 注入的即时调试音通道：运行中切换调试音不等 500ms 轮询。 */
    var immediateDebugToneSink: ((Boolean) -> Unit)? = null

    /** 通知栏「停止」冷启动时先于服务绑定到达：拿到真实服务状态后再弹同一个确认框。 */
    private var stopConfirmAfterBind = false

    /** 服务回调的会话代次过滤：迟到 / 重复的旧会话回调不能写进新会话。 */
    private val sessionFilter = SessionCallbackFilter()

    /** 采集设置调整瞬态的计时代次：连续调整时只有最后一次到点会结束「正在调整」。 */
    private var captureAdjustToken = 0

    /** Activity 创建时从 Prefs 灌入可编辑配置。 */
    fun loadConfig(
        prefs: Prefs,
        selection: TransportSelection? = null,
        persistSelection: (TransportSelection) -> Unit = {},
        clearRemembered: () -> Unit = {}
    ) {
        configStore = prefs
        selectionStore = persistSelection
        clearSelectionStore = clearRemembered
        val config = prefs.load()
        uiState = uiState.copy(
            controlPortText = config.controlPort.toString(),
            volume = config.volume,
            debugTone = config.debugTone,
            capture = config.capture,
            selectedMicDeviceLabel = null,
            confirmedEffects = emptySet(),
            selection = selection,
            rememberedMode = selection?.mode
        )
    }

    /**
     * Activity 创建时灌入主题设置，并保留存储引用供后续修改落盘。
     *
     * 与 [loadConfig] 的差别：配置只在点"启动服务"时保存，主题每次变更都即时保存
     * （验收 #3：重启保持），所以这里必须留住 [Prefs]（经它委托 ThemePrefs）。
     */
    fun loadTheme(prefs: Prefs) {
        themeStore = prefs
        themeState = prefs.loadTheme()
    }

    /** 把当前 UI 配置读成 [Prefs.Config]（端口文本非法时返回 null）。 */
    fun readConfig(): Prefs.Config? {
        val port = uiState.controlPortText.trim().toIntOrNull() ?: return null
        if (port !in 1..65535) return null
        return Prefs.Config(
            controlPort = port,
            volume = uiState.volume,
            debugTone = uiState.debugTone,
            capture = uiState.capture
        )
    }

    /**
     * 控制端口输入（D-04：超长输入不再"静默"截断）。
     *
     * 校验链路保持原样：数字过滤 → `take(5)`（65535 是最长合法端口）→ 由
     * [readConfig] 做 1..65535 范围校验 → 启动时明确拒绝。唯一的增量是把
     * **被截掉的位数**记进 [MainUiState.controlPortDropped]，由采集设置的高级卡
     * 在输入框下方给出可见提示（用户删到 5 位以内时提示自动消失）。
     */
    fun onControlPortTextChanged(text: String) {
        // 只允许数字，避免非法字符进入配置
        val digits = text.filter { it.isDigit() }
        val filtered = digits.take(5)
        uiState = uiState.copy(
            controlPortText = filtered,
            controlPortDropped = (digits.length - filtered.length).coerceAtLeast(0)
        )
    }

    /**
     * 音量档位变更（主页十档点轨，协议 0-9：0 静音 / 5 原样 / 每档 ±6 dB）。
     *
     * 与旧行为的差别：音量**运行中也可调**（服务 [MicCaptureService.updateVolume]
     * 每包读取），不再"运行中禁用"——那会造成"控件可见可用但无实效果"的假控件，
     * 违反诚实性纪律。变更即时落盘（重启后保持）并推送运行中的服务。
     */
    fun onVolumeChanged(value: Int) {
        val level = value.coerceIn(0, 9)
        if (level == uiState.volume) {
            return
        }
        uiState = uiState.copy(volume = level)
        volumePushPending = true
        configStore?.saveVolume(level)
        immediateVolumeSink?.let {
            it(effectiveVolume())
            volumePushPending = false
        }
    }

    /**
     * 静音开关（D-18 联动）：
     *  - 开：只把实际送给协议的音量压成 0（真静音，推流/采集/连接不中断）；
     *  - 关：恢复所选档位（档位本身在静音期间保持可读可调）。
     *
     * [muted] 是瞬态 UI 状态（不落盘）：重启后回到已保存的档位。
     */
    fun onMuteChanged(value: Boolean) {
        if (value == uiState.muted) {
            return
        }
        uiState = uiState.copy(muted = value)
        volumePushPending = true
        immediateVolumeSink?.let {
            it(effectiveVolume())
            volumePushPending = false
        }
    }

    /** 当前生效的协议音量（静音时 0；START Intent 与推送共用）。 */
    fun effectiveVolume(): Int = AudioScale.effectiveVolume(uiState.volume, uiState.muted)

    fun onDebugToneChanged(value: Boolean) {
        if (value == uiState.debugTone) return
        // 调整中 / 停止中不叠加新的修改；准备态、等待中与推流中都可改（推流中会真实重建）。
        if (uiState.adjustingCapture || uiState.stopping) return
        val liveStreaming = uiState.state == MicCaptureService.STATE_STREAMING && !uiState.stopping
        uiState = uiState.copy(debugTone = value)
        debugTonePushPending = uiState.isRunning
        if (debugTonePushPending) {
            immediateDebugToneSink?.let {
                it(value)
                debugTonePushPending = false
            }
        }
        if (liveStreaming) beginCaptureAdjustment()
    }

    // ------------------------------------------------------------------
    // 采集选项（变更即时生效 + 即时落盘，录音中也可改）
    // ------------------------------------------------------------------

    /** 音源模式变更（id 见 [AudioSourceIds]；UI 已对不支持的档位禁用）。 */
    fun onAudioSourceChanged(id: Int) {
        updateCapture(uiState.capture.copy(audioSource = id))
    }

    /** 输入设备变更（[CaptureSettings.MIC_DEVICE_AUTO] = 跟随系统）。 */
    fun onMicDeviceChanged(id: Int, label: String? = null) {
        val next = uiState.capture.copy(micDeviceId = id)
        if (next == uiState.capture) {
            if (id != CaptureSettings.MIC_DEVICE_AUTO && label != null &&
                !uiState.adjustingCapture && !uiState.stopping
            ) {
                uiState = uiState.copy(selectedMicDeviceLabel = label)
            }
            return
        }
        if (uiState.adjustingCapture || uiState.stopping) return
        val nextLabel = when {
            id == CaptureSettings.MIC_DEVICE_AUTO -> null
            label != null -> label
            uiState.capture.micDeviceId == id -> uiState.selectedMicDeviceLabel
            else -> null
        }
        updateCapture(next)
        uiState = uiState.copy(selectedMicDeviceLabel = nextLabel)
    }

    /** 系统降噪（NoiseSuppressor）开关。 */
    fun onNoiseSuppressorChanged(value: Boolean) {
        updateCapture(uiState.capture.copy(noiseSuppressor = value))
    }

    /** 系统回声消除（AcousticEchoCanceler）开关。 */
    fun onEchoCancelerChanged(value: Boolean) {
        updateCapture(uiState.capture.copy(echoCanceler = value))
    }

    /** 系统自动增益（AutomaticGainControl）开关。 */
    fun onGainControlChanged(value: Boolean) {
        updateCapture(uiState.capture.copy(gainControl = value))
    }

    /**
     * 统一的采集选项变更入口：改状态（重组 UI）-> 落盘（重启后保持）-> 标记待推送
     * （服务在推流时由 [pushCaptureSettings] 即时同步过去，重建 AudioRecord）。
     */
    private fun updateCapture(capture: CaptureSettings) {
        if (capture == uiState.capture) {
            return
        }
        // 正在调整或正在停止：不叠加新的采集变更，避免无限延长/打断收尾。
        if (uiState.adjustingCapture || uiState.stopping) return
        val liveStreaming = uiState.state == MicCaptureService.STATE_STREAMING && !uiState.stopping
        uiState = uiState.copy(capture = capture)
        configStore?.saveCaptureSettings(capture)
        capturePushPending = true
        // 运行中改采集类设置：服务会重建 AudioRecord；真实进入约 1.5 秒
        //「正在调整采集…」，期间表归零、不再写「正在发送」（提醒与抽屉见 CaptureSheet）。
        // 调试音不打开 AudioRecord，改这些选择不会打断任何声音，也不假装正在调整。
        if (liveStreaming && !uiState.debugTone) beginCaptureAdjustment()
    }

    /** 采集设置调整瞬态：约 1.5 秒后自动回到调整前的发送状态。 */
    private fun beginCaptureAdjustment() {
        captureAdjustToken++
        val token = captureAdjustToken
        uiState = uiState.copy(
            adjustingCapture = true,
            confirmedEffects = emptySet(),
            routedDeviceLabel = null,
            rmsDb = LevelMeter.SILENCE_DB,
            peakDb = LevelMeter.SILENCE_DB
        )
        adjustScheduler.schedule(CAPTURE_ADJUST_MS) {
            if (token == captureAdjustToken && uiState.adjustingCapture) {
                uiState = uiState.copy(adjustingCapture = false)
            }
        }
    }

    /**
     * 把待推送的采集选项同步给运行中的服务（Activity 的 500ms 刷新循环调用）。
     * 服务未绑定/未启动时跳过：选项已落盘，下次 START 经 Intent 带入。
     */
    fun pushCaptureSettings(service: MicCaptureService?) {
        val svc = service ?: return
        if (capturePushPending) {
            svc.updateCaptureSettings(uiState.capture)
            capturePushPending = false
        }
        if (debugTonePushPending) {
            svc.updateDebugTone(uiState.debugTone)
            debugTonePushPending = false
        }
    }

    /**
     * 把当前生效的协议音量同步给运行中的服务（Activity 的 500ms 刷新循环调用）。
     *
     * 静音是持续性 UI 状态：静音期间每次刷新都推 0（幂等写，保证"重启服务后
     * 界面仍显示静音"与"服务真的在静音"一致）；档位变更后推一次即可。
     */
    fun pushVolume(service: MicCaptureService?) {
        val svc = service ?: return
        if (!volumePushPending && !uiState.muted) return
        svc.updateVolume(effectiveVolume())
        volumePushPending = false
    }

    // ------------------------------------------------------------------
    // 主题（变更即时生效 + 即时落盘）
    // ------------------------------------------------------------------

    fun onThemeModeChanged(mode: ThemeMode) {
        // 旧版「更多配色」里的模式：沿用旧字段，不再冒充 04 的暖纸 / 夜墨。
        updateTheme(themeState.copy(mode = mode, appearance = CalmAppearance.CUSTOM))
    }

    fun onThemePaletteChanged(palette: AppPalette) {
        updateTheme(themeState.copy(palette = palette, appearance = CalmAppearance.CUSTOM))
    }

    fun onThemeAmoledChanged(value: Boolean) {
        updateTheme(themeState.copy(amoled = value, appearance = CalmAppearance.CUSTOM))
    }

    /**
     * 04 外观三选：暖纸 / 夜墨 / 跟随系统。立即改状态（WomicTheme 重组生效）并落盘；
     * 同时把旧字段同步成一致的值，避免旧入口显示另一套主题。
     */
    fun onAppearanceChanged(appearance: CalmAppearance) {
        val next = when (appearance) {
            CalmAppearance.PAPER -> themeState.copy(
                appearance = appearance,
                mode = ThemeMode.LIGHT,
                palette = AppPalette.CALM_PAPER,
                amoled = false
            )
            CalmAppearance.NIGHT -> themeState.copy(
                appearance = appearance,
                mode = ThemeMode.DARK,
                palette = AppPalette.CALM_PAPER,
                amoled = false
            )
            CalmAppearance.SYSTEM -> themeState.copy(
                appearance = appearance,
                mode = ThemeMode.SYSTEM,
                palette = AppPalette.CALM_PAPER,
                amoled = false
            )
            CalmAppearance.CUSTOM -> themeState.copy(appearance = appearance)
        }
        updateTheme(next)
    }

    /**
     * 统一的主题变更入口：先改状态（触发 WomicTheme 重组，即时生效无闪烁），
     * 再落盘（重启后保持）。两条验收标准（#1/#3）都靠这个方法一次满足。
     */
    private fun updateTheme(state: ThemeState) {
        themeState = state
        themeStore?.saveTheme(state)
    }

    /**
     * 服务状态回调（主线程）。
     *
     * 回调带会话代次（token），由 [SessionCallbackFilter] 丢弃旧会话的迟到 /
     * 重复回调；服务绑定快照走 [onServiceBound]，作为权威事实采纳。
     */
    fun onServiceState(token: Long, state: String, detail: String) {
        if (!sessionFilter.accept(token)) return
        applyServiceState(state, detail)
    }

    /**
     * 重新绑定服务时的权威快照：采纳服务当前代次与状态。
     * 后台期间服务可能已停止/重建，或仍在运行；不沿用界面里的旧成功。
     */
    fun onServiceBound(token: Long, state: String, detail: String) {
        if (!sessionFilter.adoptBound(token)) return
        applyServiceState(state, detail)
    }

    /** Activity 即将重新绑定服务：拿不到权威状态前不展示旧成功（显示「正在确认…」）。 */
    fun onServiceRebinding() {
        if (!uiState.isRunning) return
        if (uiState.stopConfirmPending) {
            // 确认框还没答就切了后台：先收起，等绑定快照确认会话是否仍然存在再弹出。
            stopConfirmAfterBind = true
            uiState = uiState.copy(revalidating = true, stopConfirmPending = false)
        } else {
            uiState = uiState.copy(revalidating = true)
        }
    }

    /** 服务意外断开（进程被杀/崩溃）：清掉会话成功状态，回到准备并明确说明。 */
    fun onServiceLost() {
        val previous = uiState.state
        val wasStopping = uiState.stopping
        stopConfirmAfterBind = false
        if (previous == MicCaptureService.STATE_ERROR) {
            // 错误事实保留到用户处理（重新开始或回到准备），不因服务销毁而消失。
            uiState = uiState.copy(revalidating = false, stopConfirmPending = false, stopping = false)
            return
        }
        sessionFilter.finish()
        captureAdjustToken++
        uiState = uiState.copy(
            state = MicCaptureService.STATE_IDLE,
            detail = "",
            stopping = false,
            revalidating = false,
            adjustingCapture = false,
            confirmedEffects = emptySet(),
            stopConfirmPending = false,
            serviceError = null,
            muted = false,
            rmsDb = LevelMeter.SILENCE_DB,
            peakDb = LevelMeter.SILENCE_DB,
            sessionStartElapsedMs = 0L,
            routedDeviceLabel = null,
            directGroup = null,
            directSearching = false,
            directPeers = emptyList(),
            directConnecting = false,
            listeningAddress = "",
            negotiatedSampleRate = 0,
            reconcileStatus = ReconcileStatus.IDLE,
            reconcileLossPermille = null,
            packets = 0L,
            bytes = 0L,
            failures = 0,
            message = when {
                wasStopping -> "已停止采集"
                Transmit.isLiveState(previous) -> "采集服务已结束"
                else -> uiState.message
            }
        )
        debugTonePushPending = false
    }

    /**
     * 用户点击「开始采集」且已获准启动：登记新会话代次并乐观进入「启动中」。
     * 旧代次的回调与新会话无关，不能被交付给这次开始。
     */
    fun onStartRequested(token: Long) {
        sessionFilter.beginStart(token)
        captureAdjustToken++
        stopConfirmAfterBind = false
        uiState = uiState.copy(
            state = MicCaptureService.STATE_STARTING,
            detail = "正在启动…",
            stopping = false,
            revalidating = false,
            adjustingCapture = false,
            confirmedEffects = emptySet(),
            serviceError = null,
            error = null,
            stopConfirmPending = false,
            // 新会话不恢复上次的发送静音；档位是保存的偏好，继续沿用。
            muted = false,
            rmsDb = LevelMeter.SILENCE_DB,
            peakDb = LevelMeter.SILENCE_DB,
            sessionStartElapsedMs = 0L,
            routedDeviceLabel = null,
            directGroup = null,
            directSearching = false,
            directPeers = emptyList(),
            directConnecting = false,
            listeningAddress = "",
            negotiatedSampleRate = 0,
            reconcileStatus = ReconcileStatus.IDLE,
            reconcileLossPermille = null,
            packets = 0L,
            bytes = 0L,
            failures = 0
        )
        debugTonePushPending = false
    }

    /** 前台服务启动调用抛错：撤回乐观的启动中状态，不留下假会话。 */
    fun onStartFailed(token: Long) {
        if (sessionFilter.currentToken != token) return
        sessionFilter.finish()
        uiState = uiState.copy(
            state = MicCaptureService.STATE_IDLE,
            detail = "",
            stopping = false,
            revalidating = false,
            adjustingCapture = false,
            confirmedEffects = emptySet(),
            rmsDb = LevelMeter.SILENCE_DB,
            peakDb = LevelMeter.SILENCE_DB,
            sessionStartElapsedMs = 0L
        )
        debugTonePushPending = false
    }

    /**
     * 服务级错误事实：由发射态错误屏就地展示（标题 / 事实 / 下一步 / 重新开始或回准备），
     * 不再走会打断操作的一次性弹窗；旧会话的迟到错误按代次丢弃。
     */
    fun onServiceError(token: Long, message: String) {
        if (!sessionFilter.accept(token)) return
        if (uiState.stopping) return
        if (uiState.state == MicCaptureService.STATE_ERROR || uiState.serviceError != null) {
            uiState = uiState.copy(serviceError = message)
        } else {
            // 状态回调没赶上错误时，也按同一个分类把原始码写进「排查」日志。
            logError(message)
            uiState = uiState.copy(error = message)
        }
    }

    /** 服务非致命提示（同会话才采纳）。 */
    fun onServiceMessage(token: Long, message: String) {
        if (!sessionFilter.accept(token)) return
        uiState = uiState.copy(message = message)
    }

    /** 服务监听地址变化（启动成功后刷新）。 */
    fun onListeningAddress(address: String) {
        uiState = uiState.copy(listeningAddress = address)
    }

    /** 网络传输方式变化（Activity 刷新循环经 ConnectivityManager 实读后灌入）。 */
    fun onTransportChanged(label: String) {
        if (label == uiState.transport) {
            return
        }
        uiState = uiState.copy(transport = label)
    }

    /**
     * 电平回调（主线程，约 20 次/秒），只接受当前会话在真实推流时（非调整中）的读数。
     * 旧会话 / 非推流态的回调不写入，避免把上一轮的旧电平画到新屏幕上。
     */
    fun onLevel(token: Long, rmsDb: Float, peakDb: Float) {
        if (!sessionFilter.accept(token)) return
        if (uiState.state != MicCaptureService.STATE_STREAMING ||
            uiState.adjustingCapture || uiState.stopping
        ) {
            return
        }
        uiState = uiState.copy(rmsDb = rmsDb, peakDb = peakDb)
    }

    /** 轮询统计（Activity 的 500ms 刷新循环调用）。 */
    fun pollStats(service: MicCaptureService?) {
        // 实时事件日志一直刷新（即使「排查」当前暂停，后台也继续记录）。
        val snapshot = log.snapshot()
        if (uiState.eventLog.version != snapshot.version) uiState = uiState.copy(eventLog = snapshot)
        val svc = service
        pendingDirectPeer?.let { id -> pendingDirectPeer = null; svc?.connectDirectPeer(id) }
        if (pendingDirectRefresh) { pendingDirectRefresh = false; svc?.refreshDirectPeers() }
        if (pendingDirectReread) { pendingDirectReread = false; svc?.rereadDirectGroup() }
        if (svc == null) {
            // 服务断开（停止/崩溃）：清会话时长与协商采样率，不显示上一会话的残留值
            clearSessionTelemetry()
            return
        }
        // 只读取属于当前会话代次的服务快照；旧代次不覆盖新会话 / 停止后的界面。
        if (svc.activeSessionToken() != sessionFilter.currentToken) return
        val liveRunning = Transmit.isLiveState(uiState.state)
        uiState = uiState.copy(
            // 运行中的界面选择与本次会话实际使用的选择保持一致（启动前由界面持有）。
            selection = if (liveRunning) svc.sessionSelection() ?: uiState.selection else uiState.selection,
            directSearching = svc.directSearching(),
            directPeers = svc.directPeers(),
            directConnecting = svc.directConnecting(),
            directGroup = svc.directGoGroup(),
            packets = svc.packetsSent(),
            bytes = svc.bytesSent(),
            failures = svc.sendFailures(),
            routedDeviceLabel = svc.routedDeviceLabel(),
            confirmedEffects = svc.confirmedEffects(),
            // 采样率是 PC 客户端握手时协商的（R-18：采集设置页只读行显示真实值）
            negotiatedSampleRate = svc.negotiatedSampleRateHz(),
            // R-38a：对账回执状态与真实丢包（服务侧旁路通道算出来的）
            reconcileStatus = svc.reconcileStatus(),
            reconcileLossPermille = svc.reconcileLossPermille(),
            // 会话开始时刻是服务级全局状态（单连接服务，同 isStreaming 风格）
            sessionStartElapsedMs = MicCaptureService.sessionStartElapsedMs
        )
    }

    /**
     * 「停止」二次确认待决（C-05）：主页按钮与前台服务通知的「停止」
     * 共用本标志 + AppNav 的统一 AlertDialog，不各有实现。
     * 只有真实在进行的会话才需要确认；错误 / 停止中 / 已结束 / 正在核对时忽略。
     */
    fun requestStopConfirmation() {
        if (uiState.revalidating) {
            if (uiState.state != MicCaptureService.STATE_ERROR &&
                uiState.state != MicCaptureService.STATE_IDLE &&
                uiState.state != MicCaptureService.STATE_STOPPED
            ) {
                stopConfirmAfterBind = true
            }
            return
        }
        if (Transmit.canRequestStop(uiState.state, uiState.stopping)) {
            uiState = uiState.copy(stopConfirmPending = true)
        } else if (uiState.state == MicCaptureService.STATE_IDLE ||
            uiState.state == MicCaptureService.STATE_STOPPED
        ) {
            // 冷启动时通知栏的「停止」会先于服务绑定到达：等绑定快照确认会话真实存在。
            // 会话不存在（过期通知）则什么都不弹，绝不停止已经结束的会话。
            stopConfirmAfterBind = true
        }
    }

    /**
     * 用户在确认框里确认停止：立即进入「正在停止…」，等服务回报结束后再回准备。
     * 返回 false 表示这次确认已过期（会话已结束），调用方不应再发停止 Intent。
     */
    fun beginStopping(): Boolean {
        uiState = uiState.copy(stopConfirmPending = false)
        stopConfirmAfterBind = false
        if (!Transmit.canRequestStop(uiState.state, uiState.stopping)) return false
        captureAdjustToken++
        uiState = uiState.copy(
            stopping = true,
            revalidating = false,
            adjustingCapture = false,
            confirmedEffects = emptySet(),
            rmsDb = LevelMeter.SILENCE_DB,
            peakDb = LevelMeter.SILENCE_DB
        )
        return true
    }

    /** 停止 Intent 未能发出：撤回「正在停止…」，让用户可以再点一次。 */
    fun onStopFailed() {
        if (!uiState.stopping) return
        uiState = uiState.copy(stopping = false, message = "停止服务失败，请重试")
    }

    /** 错误屏的「回到准备，不重新开始」：清掉本次会话错误与残留，回到准备态。 */
    fun returnToPreparation() {
        sessionFilter.finish()
        captureAdjustToken++
        stopConfirmAfterBind = false
        uiState = uiState.copy(
            state = MicCaptureService.STATE_IDLE,
            detail = "",
            stopping = false,
            revalidating = false,
            adjustingCapture = false,
            confirmedEffects = emptySet(),
            stopConfirmPending = false,
            serviceError = null,
            error = null,
            muted = false,
            rmsDb = LevelMeter.SILENCE_DB,
            peakDb = LevelMeter.SILENCE_DB,
            sessionStartElapsedMs = 0L,
            routedDeviceLabel = null,
            directGroup = null,
            directSearching = false,
            directPeers = emptyList(),
            directConnecting = false,
            listeningAddress = "",
            negotiatedSampleRate = 0,
            reconcileStatus = ReconcileStatus.IDLE,
            reconcileLossPermille = null,
            packets = 0L,
            bytes = 0L,
            failures = 0
        )
        debugTonePushPending = false
    }

    /** 服务回报的状态落地（只从已通过代次校验的回调调用）。 */
    private fun applyServiceState(state: String, detail: String) {
        val previous = uiState.state
        if (uiState.stopping) {
            // 停止意图已确认：等终端状态（或并发错误）就收尾，回准备并给出「已停止采集」。
            if (state == MicCaptureService.STATE_STOPPED ||
                state == MicCaptureService.STATE_IDLE ||
                state == MicCaptureService.STATE_ERROR
            ) {
                finishStop()
                return
            }
        }
        if ((state == MicCaptureService.STATE_STOPPED || state == MicCaptureService.STATE_IDLE) &&
            previous == MicCaptureService.STATE_ERROR && uiState.serviceError != null
        ) {
            // 错误之后服务被销毁 / 重建为空闲：错误事实保留到用户处理。
            stopConfirmAfterBind = false
            uiState = uiState.copy(revalidating = false, stopConfirmPending = false, adjustingCapture = false)
            return
        }
        val streaming = state == MicCaptureService.STATE_STREAMING
        if (state == MicCaptureService.STATE_ERROR && previous != MicCaptureService.STATE_ERROR) {
            // 一次错误只记一条带原始码的排查日志；随后的 onServiceError 只更新详情。
            logError(detail.ifBlank { uiState.serviceError })
        }
        var next = uiState.copy(
            state = state,
            detail = detail,
            revalidating = false,
            // 只有仍在进行的会话才保留手机建组凭证；错误 / 停止后绝不残留口令。
            directGroup = if (Transmit.isLiveState(state)) uiState.directGroup else null,
            // 已经确认停止后，迟到的非终端状态（重复的推流/已连上回调）不能把
            //「正在停止…」打回发送中；只有终端状态会走上面的 finishStop。
            stopping = uiState.stopping,
            stopConfirmPending = if (Transmit.isLiveState(state)) uiState.stopConfirmPending else false,
            adjustingCapture = if (streaming) uiState.adjustingCapture else false,
            confirmedEffects = if (streaming) uiState.confirmedEffects else emptySet(),
            rmsDb = if (streaming) uiState.rmsDb else LevelMeter.SILENCE_DB,
            peakDb = if (streaming) uiState.peakDb else LevelMeter.SILENCE_DB,
            sessionStartElapsedMs = if (streaming) uiState.sessionStartElapsedMs else 0L,
            routedDeviceLabel = if (streaming) uiState.routedDeviceLabel else null,
            // 错误解除（服务回报任何非错误状态）：错误事实随之清掉，主界面恢复
            // 当前真实状态，不长期停在错误；STOPPED / IDLE 的「错误保留到用户处理」
            // 已在上面提前返回。
            serviceError = when (state) {
                MicCaptureService.STATE_ERROR ->
                    detail.ifBlank { uiState.serviceError ?: "采集服务出错" }
                else -> null
            }
        )
        if (state == MicCaptureService.STATE_STOPPED || state == MicCaptureService.STATE_IDLE) {
            next = next.copy(muted = false)
            if (Transmit.isLiveState(previous)) {
                next = next.copy(message = "采集已结束")
            }
        }
        if (state == MicCaptureService.STATE_ERROR) {
            next = next.copy(
                rmsDb = LevelMeter.SILENCE_DB,
                peakDb = LevelMeter.SILENCE_DB,
                sessionStartElapsedMs = 0L
            )
        }
        if (stopConfirmAfterBind) {
            stopConfirmAfterBind = false
            if (Transmit.canRequestStop(next.state, next.stopping) && !next.revalidating) {
                next = next.copy(stopConfirmPending = true)
            }
        }
        uiState = next
    }

    /** 停止收尾：会话代次作废、回到准备、清残留，并给出「已停止采集」反馈。 */
    private fun finishStop() {
        sessionFilter.finish()
        captureAdjustToken++
        stopConfirmAfterBind = false
        uiState = uiState.copy(
            state = MicCaptureService.STATE_STOPPED,
            detail = "用户停止",
            stopping = false,
            revalidating = false,
            adjustingCapture = false,
            confirmedEffects = emptySet(),
            stopConfirmPending = false,
            serviceError = null,
            muted = false,
            rmsDb = LevelMeter.SILENCE_DB,
            peakDb = LevelMeter.SILENCE_DB,
            sessionStartElapsedMs = 0L,
            routedDeviceLabel = null,
            directGroup = null,
            directSearching = false,
            directPeers = emptyList(),
            directConnecting = false,
            listeningAddress = "",
            negotiatedSampleRate = 0,
            reconcileStatus = ReconcileStatus.IDLE,
            reconcileLossPermille = null,
            packets = 0L,
            bytes = 0L,
            failures = 0,
            message = "已停止采集"
        )
        debugTonePushPending = false
    }

    /** 没有可用服务时清掉会话遥测 / 电平残留（不动已由权威快照决定的状态）。 */
    private fun clearSessionTelemetry() {
        if (uiState.sessionStartElapsedMs == 0L && uiState.negotiatedSampleRate == 0 &&
            uiState.reconcileStatus == ReconcileStatus.IDLE && !uiState.directSearching &&
            uiState.directPeers.isEmpty() && !uiState.directConnecting &&
            uiState.directGroup == null && uiState.rmsDb == LevelMeter.SILENCE_DB &&
            uiState.peakDb == LevelMeter.SILENCE_DB && !uiState.adjustingCapture
        ) {
            return
        }
        uiState = uiState.copy(
            sessionStartElapsedMs = 0L,
            negotiatedSampleRate = 0,
            reconcileStatus = ReconcileStatus.IDLE,
            reconcileLossPermille = null,
            directSearching = false,
            directPeers = emptyList(),
            directConnecting = false,
            directGroup = null,
            rmsDb = LevelMeter.SILENCE_DB,
            peakDb = LevelMeter.SILENCE_DB,
            adjustingCapture = false
        )
    }

    // ------------------------------------------------------------------
    // 三段导航（R-12）：页状态放 ViewModel —— 切页不重连、不重置滚动
    // ------------------------------------------------------------------

    /**
     * 当前三段页。放 ViewModel 而不是页面内部：去外观页 / 关于页再回来、
     * 旋转屏都保持在同一页（服务绑定在 Activity 上，切页不影响连接）。
     */
    var homeTab: HomeTab by mutableStateOf(HomeTab.CONNECT)
        private set

    /** 页内锚点（连接页摘要行跳转后的滚动目标；页面消费后复位）。 */
    var homeFocus: HomeFocus by mutableStateOf(HomeFocus.NONE)
        private set

    /** 点顶栏三段直接切页。 */
    fun selectTab(tab: HomeTab) {
        homeTab = tab
    }

    /** 跳到目标页并带上页内锚点（连接页「参数摘要」行）。 */
    fun goToTab(tab: HomeTab, focus: HomeFocus) {
        homeTab = tab
        homeFocus = focus
    }

    /**
     * 返回键（R-12）：非「连接」页回「连接」页；已在「连接」页返回 false
     * （调用方不拦截，交系统退出 App）。
     */
    fun navigateBackFromTab(): Boolean {
        val target = backTargetFrom(homeTab) ?: return false
        homeTab = target
        homeFocus = HomeFocus.NONE
        return true
    }

    /** 锚点已被页面消费（滚动完即复位，避免下次进页重复滚）。 */
    fun consumeHomeFocus() {
        homeFocus = HomeFocus.NONE
    }

    /** 确认弹窗关闭（取消 / 已确认并执行停止）。 */
    fun consumeStopConfirmation() {
        uiState = uiState.copy(stopConfirmPending = false)
    }

    /**
     * 把一条错误按分类写进「排查」日志：原始码 + 已遮盖敏感值的详情。
     * 日志是这些技术细节的唯一落点；主界面只拿 [Troubleshooting.classify] 的人话部分。
     */
    private fun logError(raw: String?) {
        val story = Troubleshooting.classify(raw)
        log.append("ERROR", "故障", "${story.code} · ${story.technical}")
    }

    /** 错误（服务会自行停止；UI 弹一次性对话框，见 [consumeMessage]）。 */
    fun onError(message: String) {
        logError(message)
        uiState = uiState.copy(error = message)
    }

    /** 非致命提示（服务继续运行时的明确告知，如设备切换失败）。 */
    fun onMessage(message: String) {
        uiState = uiState.copy(message = message)
    }

    /** 消费一次性提示（错误优先展示；两者一起清掉）。 */
    fun consumeMessage() {
        uiState = uiState.copy(error = null, message = null)
    }

    private companion object {
        /** 运行中调整采集设置的短暂中断（约 1.5 秒）。 */
        const val CAPTURE_ADJUST_MS: Long = 1500L
    }
}
