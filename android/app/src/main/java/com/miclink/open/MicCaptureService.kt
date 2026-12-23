package com.miclink.open

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.media.AudioDeviceCallback
import android.media.AudioDeviceInfo
import android.media.AudioFormat
import android.media.AudioManager
import android.media.AudioRecord
import android.os.Binder
import android.os.Build
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.os.PowerManager
import android.os.SystemClock
import androidx.core.app.NotificationCompat
import androidx.core.app.ServiceCompat
import dev.womic.wifistream.protocol.Codec
import dev.womic.wifistream.protocol.Defaults
import dev.womic.wifistream.protocol.FrameDecoder
import dev.womic.wifistream.protocol.SampleRates
import dev.womic.wifistream.protocol.SessionEvent
import dev.womic.wifistream.protocol.SessionHost
import dev.womic.wifistream.protocol.WomicSession
import java.io.IOException
import java.net.Inet4Address
import java.net.InetAddress
import java.net.NetworkInterface
import java.net.ServerSocket
import java.net.Socket
import java.net.SocketException
import java.util.Collections
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicLong
import kotlin.math.PI
import kotlin.math.sin

/**
 * MicCaptureService -- WO Mic 手机侧前台服务：TCP 控制服务器 + UDP 媒体发送。
 *
 * 链路（角色与官方 app 完全一致，规格 v1 第 1 节）：
 * ```
 * PC 客户端 (WOMicClient.exe)
 *   |                                     ^
 *   |-- TCP 8125: hello/config/start/stop/heartbeat --> 本服务（WomicSession）
 *   |                                     |
 *   +-- UDP <mediaPort> <---- Opus 格式 C 包 <------+
 *         AudioRecord -> OpusEncoder -> WomicPacketizer -> UdpSender
 * ```
 *
 * 关键设计：
 *   1) **手机是 TCP server**：启动后监听控制端口（默认 8125），等待 PC 客户端连入；
 *      连接由 [serverLoop] accept，[connectionLoop] 驱动 [WomicSession] 状态机，
 *      PC 发 START 才真正开始采集推流（对应 [SessionEvent.StartStreaming]）；
 *   2) **心跳看门狗**：镜像官方 V1/k.java —— 每 5s 检查一次，期间无 105 心跳即断开；
 *   3) **前台服务 + PARTIAL_WAKE_LOCK**：息屏/切后台后仍持续推流；
 *   4) **硬件热切换自愈**：AudioDeviceCallback 置位后重建 AudioRecord；
 *   5) **调试音模式**：无麦克风权限（或只想验证链路）时发送 440Hz 正弦，
 *      不创建 AudioRecord；
 *   6) **采集选项**（音源模式 / 麦克风 / 系统 NS/AEC/AGC）：见 [CaptureSettings]，
 *      默认值 = 改动前行为；调试音模式下这些选项一律不生效（没有 AudioRecord）；
 *   7) **协议层全部委托 :core**（帧编解码/会话/包化均有字节级单元测试），
 *      本类只负责 Android 侧的线程与资源编排。
 */
class MicCaptureService : Service() {

    /** UI 侧状态回调（全部在主线程执行）。 */
    interface CaptureStatusListener {
        /**
         * 状态变化：state 见 [STATE_IDLE] / [STATE_LISTENING] / [STATE_CONNECTED] / [STATE_STREAMING] 等。
         * sessionToken 是这次会话的代次（由 START Intent 带入），用于丢弃旧会话的迟到回调。
         */
        fun onState(sessionToken: Long, state: String, detail: String)

        /** 电平更新（约 20 次/秒）。 */
        fun onLevel(sessionToken: Long, rmsDb: Float, peakDb: Float)

        /** 出错（服务会自行停止）。 */
        fun onError(sessionToken: Long, message: String)

        /**
         * 非致命提示（服务继续运行）：如"无法切换到所选麦克风，已回退系统默认设备"。
         * 与 [onError] 的区别：本通道不停止服务，UI 弹出一次性对话框即可。
         */
        fun onMessage(sessionToken: Long, message: String)
    }

    companion object {
        private const val TAG = "MicCaptureService"

        const val ACTION_START = "com.miclink.open.action.START"
        const val ACTION_STOP = "com.miclink.open.action.STOP"

        const val EXTRA_CONTROL_PORT = "extra.control_port"
        const val EXTRA_VOLUME = "extra.volume"
        const val EXTRA_DEBUG_TONE = "extra.debug_tone"

        // 采集选项（CaptureSettings，均有默认值：缺省即改动前行为）
        const val EXTRA_AUDIO_SOURCE = "extra.audio_source"
        const val EXTRA_MIC_DEVICE_ID = "extra.mic_device_id"
        const val EXTRA_NOISE_SUPPRESSOR = "extra.noise_suppressor"
        const val EXTRA_ECHO_CANCELER = "extra.echo_canceler"
        const val EXTRA_GAIN_CONTROL = "extra.gain_control"
        /** 本次会话代次：UI 每次「开始采集」申请一个唯一非零值，回调原样带回。 */
        const val EXTRA_SESSION_TOKEN = "extra.session_token"

        private val sessionTokens = AtomicLong(0L)

        /** 为一次新的「开始采集」申请会话代次（进程内单调递增，永不为 0）。 */
        fun allocateSessionToken(): Long = sessionTokens.incrementAndGet()

        const val CHANNEL_ID = "womic_capture"
        const val CHANNEL_NAME = "WO Mic 麦克风采集"
        const val NOTIFICATION_ID = 0x574F4D50.toInt()

        const val STATE_IDLE = "空闲"
        const val STATE_STARTING = "启动中"
        const val STATE_LISTENING = "等待连接"
        const val STATE_CONNECTED = "已连接"
        const val STATE_STREAMING = "推流中"
        const val STATE_STOPPED = "已停止"
        const val STATE_ERROR = "错误"

        /** 连续发送失败达到该值即认为网络不可用，停止采集。 */
        private const val MAX_SEND_FAILURES = 200

        /** AudioRecord 重建的最大连续次数（超过则报错停止）。 */
        private const val MAX_RESTARTS = 5

        /** 重建之间的退避（ms）。 */
        private const val RESTART_BACKOFF_MS = 300L

        /** 电平回调节流（ms）：约 20 次/秒。 */
        private const val LEVEL_INTERVAL_MS = 50L

        /** 通知文案刷新节流（ms）。 */
        private const val NOTIFY_INTERVAL_MS = 2000L

        /** 心跳看门狗周期：与 BuildConfig.HEARTBEAT_TIMEOUT_MS（官方 V1/k.java 5s）一致。 */
        private val WATCHDOG_PERIOD_MS: Long = BuildConfig.HEARTBEAT_TIMEOUT_MS

        /** 调试音频率（Hz）与幅度（满量程比例）。 */
        private const val TONE_FREQUENCY_HZ = 440.0
        private const val TONE_AMPLITUDE = 0.3

        /** Opus 编码复杂度（0..10）：官方 app 用默认 5。 */
        private const val OPUS_COMPLEXITY = 5

        /** 服务是否已启动（server socket 已打开），供 UI 同步按钮状态。 */
        @Volatile
        var isRunning: Boolean = false

        /** 是否正在推流（PC 已发 START 且采集线程在跑）。 */
        @Volatile
        var isStreaming: Boolean = false
            private set

        /** 最后一次错误原因（UI 显示用）。 */
        @Volatile
        var lastError: String? = null

    /** 最近一次采集的实际采样率（平台可能调整请求值，见 [MicCaptureService.openRecorder]）。 */
    @Volatile
    var actualSampleRate: Int = 0

    /**
     * 本回推流会话的开始时刻（`SystemClock.elapsedRealtime()`；0 = 无会话）。
     *
     * 主页「时长」字段的唯一事实来源（D-16 数据诚实性）：只有 PC 发 START
     * 且采集线程真正跑起来后才置位，停止/断开即清零——不拿"服务启动了多久"
     * 冒充"采集了多久"。
     */
    @Volatile
    var sessionStartElapsedMs: Long = 0L
        private set

        /**
         * 构造启动 Intent（建议用本方法，避免漏传参数）。
         * 请求自带完整连接选择（方式 + 直连方向）；服务不再回读设置决定方式/方向。
         */
        fun buildStartIntent(
            context: Context,
            config: Prefs.Config,
            selection: TransportSelection,
            sessionToken: Long = allocateSessionToken()
        ): Intent {
            val intent = Intent(context, MicCaptureService::class.java).apply {
                action = ACTION_START
                putExtra(EXTRA_SESSION_TOKEN, sessionToken)
                putExtra(EXTRA_CONTROL_PORT, config.controlPort)
                putExtra(EXTRA_VOLUME, config.volume)
                putExtra(EXTRA_DEBUG_TONE, config.debugTone)
                putExtra(EXTRA_AUDIO_SOURCE, config.capture.audioSource)
                putExtra(EXTRA_MIC_DEVICE_ID, config.capture.micDeviceId)
                putExtra(EXTRA_NOISE_SUPPRESSOR, config.capture.noiseSuppressor)
                putExtra(EXTRA_ECHO_CANCELER, config.capture.echoCanceler)
                putExtra(EXTRA_GAIN_CONTROL, config.capture.gainControl)
            }
            for ((key, value) in selection.startExtras()) {
                when (value) {
                    is Boolean -> intent.putExtra(key, value)
                    is String -> intent.putExtra(key, value)
                }
            }
            return intent
        }

        fun buildStopIntent(context: Context): Intent {
            return Intent(context, MicCaptureService::class.java).apply {
                action = ACTION_STOP
            }
        }

        /** 协议编码器 id -> 可读名。 */
        fun codecName(codec: Int): String = when (codec) {
            Codec.OPUS -> "Opus"
            Codec.SPEEX -> "Speex"
            else -> "codec#$codec"
        }

        /**
         * 服务状态 -> 中文状态词（D-16）：主页大状态徽标与前台服务通知标题
         * 的**唯一事实来源**——两端逐字一致，不允许各写一份。
         */
        fun stateWord(state: String): String = when (state) {
            STATE_STREAMING -> "正在发送"
            STATE_CONNECTED -> "电脑已连上"
            STATE_LISTENING -> "等待电脑"
            STATE_STARTING -> "启动中"
            STATE_STOPPED -> "已停止"
            STATE_ERROR -> "没能继续"
            else -> "未启动"
        }
    }

    // ------------------------------------------------------------------
    // 字段
    // ------------------------------------------------------------------
    private val binder = LocalBinder()
    private val mainHandler = Handler(Looper.getMainLooper())

    @Volatile
    private var listener: CaptureStatusListener? = null

    /**
     * 当前会话代次（0 = 本次服务实例还没开始过任何会话）。
     * 所有回调与通知更新都带代次：旧代次的迟到回调不交付给新会话。
     */
    @Volatile
    private var activeSessionToken: Long = 0L

    /** 当前代次是否仍是一次进行中的会话（停止 / 出错后为 false，旧线程的回调随之失效）。 */
    @Volatile
    private var sessionLive: Boolean = false

    /** 当前（或最后一次）会话代次；UI 重新绑定时据此判断服务真实状态。 */
    fun activeSessionToken(): Long = activeSessionToken

    private fun isCurrentSession(token: Long): Boolean =
        sessionLive && token != 0L && token == activeSessionToken

    // TCP server（服务级）
    @Volatile
    private var serverThread: Thread? = null
    @Volatile
    private var serverSocket: ServerSocket? = null

    // 单连接（连接级）
    @Volatile
    private var connThread: Thread? = null
    @Volatile
    private var watchdogThread: Thread? = null
    @Volatile
    private var connection: Socket? = null
    private var bluetoothTransport: BluetoothTransport? = null
    /** 服务唯一的直连入口：两条方向都在 [DirectSession] 内部。 */
    private var directSession: DirectSession? = null
    @Volatile private var directGroupInfo: DirectGroupCredential? = null
    private var directHint = ""
    fun directSearching(): Boolean = directSession?.isDiscovering == true && !isConnected()
    fun directPeers(): List<DirectPeer> = directSession?.peers.orEmpty()
    fun directConnecting(): Boolean = directSession?.isConnecting == true
    fun connectDirectPeer(id: String) { directSession?.connect(id) }
    fun refreshDirectPeers() { directSession?.discover() }
    /** 手机建组后“再读取一次”口令：只让会话重读系统组信息，不建组也不改设置。 */
    fun rereadDirectGroup() { directSession?.rereadGroupInfo() }
    /** 本次启动请求携带的完整选择；未启动时为 null。 */
    fun sessionSelection(): TransportSelection? = connectionSelection
    /** 手机建组时展示给用户的组名/口令（无组时为 null）。 */
    fun directGoGroup(): DirectGroupCredential? = directGroupInfo
    /** 当前会话的完整选择；方式/方向都只由启动请求决定，不再回读设置。 */
    private var connectionSelection: TransportSelection? = null
    private val connectionMode: ConnectionMode get() = connectionSelection?.mode ?: ConnectionMode.WIFI
    @Volatile private var streamConnection: Socket? = null
    @Volatile private var streamWriter: ((ByteArray) -> Unit)? = null

    /** 当前连接的会话状态机（:core 纯逻辑，无 socket）。 */
    @Volatile
    private var session: WomicSession? = null

    // 采集线程与媒体链路（推流级）
    @Volatile
    private var captureThread: Thread? = null
    @Volatile
    private var recorder: AudioRecord? = null

    /** 系统效果（NS/AEC/AGC）：跟 AudioRecord 会话走，重建录音时先 release 再 attach。 */
    @Volatile
    private var audioEffects: SystemAudioEffects? = null

    /** 输入设备枚举 / 能力查询（framework 薄封装，懒加载避免 onCreate 之外的无谓初始化）。 */
    private val deviceManager: AudioDeviceManager by lazy { AudioDeviceManager(this) }

    // encoder / udpSender 由主线程创建释放、采集线程读写，必须 volatile。
    @Volatile
    private var encoder: OpusEncoder? = null
    @Volatile
    private var udpSender: MediaSender? = null

    /**
     * R-38a 对账链路（旁路 UDP，`media_port + 1`）。独立 socket、独立线程：
     * 任何异常只记日志，绝不影响推流；停推流即关闭。
     */
    @Volatile
    private var reconcileLink: ReconcileLink? = null

    /** 采集线程最近一次发出的 seq（探针里要报给 PC 对账）。 */
    @Volatile
    private var lastSeqSent: Int = 0

    private var wakeLock: PowerManager.WakeLock? = null
    private var audioManager: AudioManager? = null

    /** 硬件（麦克风/耳机/USB 声卡）发生变化，需要重建 AudioRecord。 */
    private val hardwareChanged = AtomicBoolean(false)

    private val deviceCallback = object : AudioDeviceCallback() {
        override fun onAudioDevicesAdded(addedDevices: Array<out AudioDeviceInfo>?) {
            hardwareChanged.set(true)
        }

        override fun onAudioDevicesRemoved(removedDevices: Array<out AudioDeviceInfo>?) {
            hardwareChanged.set(true)
        }
    }

    // 运行期参数（主线程写、采集线程读）
    @Volatile
    private var controlPort: Int = Prefs.DEFAULT_CONTROL_PORT
    @Volatile
    private var volume: Int = Prefs.DEFAULT_VOLUME
    @Volatile
    private var debugTone: Boolean = false

    /**
     * 采集选项（主线程经 [updateCaptureSettings] 写、采集线程经 [openRecorder] 读）。
     * 默认值 = 改动前行为：DEFAULT 音源 / 跟随系统设备 / 无系统效果。
     */
    @Volatile
    private var captureSettings: CaptureSettings = CaptureSettings()

    /** 采集选项变更（UI 推送）后需要重建 AudioRecord（调试音模式下忽略）。 */
    private val captureSettingsChanged = AtomicBoolean(false)

    /** 协商出的编码参数（CONFIG 消息，主线程写、UI 线程读）。 */
    @Volatile
    private var negotiatedSampleRate: Int = 0
    @Volatile
    private var negotiatedMediaPort: Int = -1
    @Volatile
    private var peerDescription: String = ""

    /** 每帧样本数（由协商采样率 + 20ms 推导）。 */
    @Volatile
    private var framesPerPacket: Int = 0

    // ------------------------------------------------------------------
    // 生命周期
    // ------------------------------------------------------------------
    override fun onCreate() {
        super.onCreate()
        createNotificationChannel()
        audioManager = getSystemService(Context.AUDIO_SERVICE) as? AudioManager
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        when (intent?.action) {
            ACTION_STOP -> {
                stopCapture(STATE_STOPPED, "用户停止")
                stopSelf()
                return START_NOT_STICKY
            }
            ACTION_START -> {
                controlPort = intent.getIntExtra(EXTRA_CONTROL_PORT, Prefs.DEFAULT_CONTROL_PORT)
                volume = intent.getIntExtra(EXTRA_VOLUME, Prefs.DEFAULT_VOLUME)
                debugTone = intent.getBooleanExtra(EXTRA_DEBUG_TONE, false)
                captureSettings = readCaptureSettings(intent)
                val requestedToken = intent.getLongExtra(EXTRA_SESSION_TOKEN, 0L)
                val sessionToken = if (requestedToken > 0L) requestedToken else allocateSessionToken()
                val extras = intent.extras
                val values: Map<String, Any?> = extras?.let { bundle ->
                    bundle.keySet().associateWith { key -> bundle.get(key) }
                } ?: emptyMap()
                startCapture(TransportSelection.fromStartExtras(values), sessionToken)
            }
            else -> {
                // 系统重启服务（START_STICKY 场景）时没有参数：直接停止，避免空跑。
                stopSelf()
            }
        }
        return START_NOT_STICKY
    }

    override fun onBind(intent: Intent?): IBinder = binder

    override fun onDestroy() {
        stopCapture(STATE_STOPPED, "服务销毁")
        super.onDestroy()
    }

    override fun onTaskRemoved(rootIntent: Intent?) {
        // stopWithTask=true：任务被划掉时系统会杀掉进程，这里做一次显式清理。
        stopCapture(STATE_STOPPED, "任务已移除")
        super.onTaskRemoved(rootIntent)
    }

    inner class LocalBinder : Binder() {
        fun getService(): MicCaptureService = this@MicCaptureService
    }

    // ------------------------------------------------------------------
    // 对外 API（供 Activity 使用）
    // ------------------------------------------------------------------

    /** 注册状态回调（主线程调用）。 */
    fun setStatusListener(l: CaptureStatusListener?) {
        listener = l
        // 注册时立刻回灌一次当前状态，避免 UI 与后台状态不一致
        l?.onState(activeSessionToken, currentState(), currentDetail())
    }

    /** 当前状态的中文描述。 */
    fun currentState(): String = when {
        isStreaming -> STATE_STREAMING
        isConnected() -> STATE_CONNECTED
        isRunning -> STATE_LISTENING
        lastError != null -> STATE_ERROR
        else -> STATE_IDLE
    }

    /**
     * 本次会话**协商**下来的采样率（Hz；0 = 尚未协商）。
     *
     * 采样率是 PC 客户端在 CONFIG 握手时选档、经协议带给手机的（规格 v1 第 2.2
     * 节），手机侧真的按这个值开 AudioRecord —— 采集设置页的「采样率」只读行
     * 显示的就是它（R-18：旧文案写「协议固定」是错的）。
     */
    fun negotiatedSampleRateHz(): Int = negotiatedSampleRate

    /** 当前状态细节（监听地址 / 对端 / 协商参数 + 统计）。 */
    fun currentDetail(): String {
        val sender = udpSender
        return when {
            isStreaming && sender != null ->
                "→ ${peerDescription} · ${sender.targetDescription()} · " +
                    "${sender.packetsSent} 包 · ${actualSampleRate}Hz"
            isConnected() ->
                "PC 已连接：${peerDescription} · 协商 ${codecName(negotiatedCodec())}/" +
                    "${negotiatedSampleRate}Hz/媒体端口 ${negotiatedMediaPort}"
            isRunning && connectionMode == ConnectionMode.DIRECT ->
                directHint.ifBlank { "正在准备无线直连…" }
            isRunning ->
                "${connectionMode.title} · 等待 Windows 连接"
            else ->
                lastError ?: "未启动"
        }
    }

    /** 本机监听地址（IPv4:port），UI 提示用户在 PC 客户端填写。 */
    fun listeningAddress(): String {
        val port = if (controlPort in 1..65535) controlPort else Prefs.DEFAULT_CONTROL_PORT
        if (connectionMode == ConnectionMode.DIRECT) return serverSocket?.inetAddress?.hostAddress?.let { "$it:$port" } ?: ""
        try {
            val interfaces = NetworkInterface.getNetworkInterfaces()
            for (ni in Collections.list(interfaces)) {
                if (!ni.isUp || ni.isLoopback) continue
                for (addr in Collections.list(ni.inetAddresses)) {
                    if (!addr.isLoopbackAddress && addr is Inet4Address && addr.isSiteLocalAddress) {
                        return "${addr.hostAddress}:$port"
                    }
                }
            }
        } catch (e: SocketException) {
            AppLog.w(TAG, "枚举网卡失败：${e.message}")
        }
        return "0.0.0.0:$port"
    }

    /** 当前协商的编码器 id（未连接时为 Opus 默认）。 */
    fun negotiatedCodec(): Int = session?.codec ?: Codec.OPUS

    /** 已发送包数（UI 轮询显示）。 */
    fun activeTransport(): String? = if (isRunning && connectionMode == ConnectionMode.DIRECT) "无线直连" else streamConnection?.let {
        if (bluetoothTransport?.owns(it) == true) "蓝牙" else "USB / TCP 音频流"
    }

    fun packetsSent(): Long = udpSender?.packetsSent ?: 0L

    /** 已发送字节数。 */
    fun bytesSent(): Long = udpSender?.bytesSent ?: 0L

    /** 连续发送失败次数。 */
    fun sendFailures(): Int = udpSender?.failureStreak ?: 0

    /**
     * R-38a：对账回执状态（未推流 / 等回执 / 正常 / 对方未回执）。
     * UI 只读，轮询取用；不参与任何推流判定。
     */
    fun reconcileStatus(): ReconcileStatus = reconcileLink?.status ?: ReconcileStatus.IDLE

    /** R-38a：真实丢包（千分比）；未回执或无数据返回 null（UI 显示「—」）。 */
    fun reconcileLossPermille(): Int? = reconcileLink?.lossPermille()

    /**
     * 当前实际生效的输入设备名（[AudioRecord.getRoutedDevice]，API 24+）。
     *
     * 与"用户选了啥"是两回事：设备可能失效/被系统改路由，UI 必须显示这个值
     * 而不是偏好值。未在录音（无 AudioRecord）时返回 null。
     */
    fun routedDeviceLabel(): String? {
        val rec = recorder ?: return null
        return try {
            rec.routedDevice?.let { AudioDeviceManager.deviceLabel(it) }
        } catch (t: Throwable) {
            AppLog.w(TAG, "读取 routedDevice 失败：${t.message}")
            null
        }
    }

    /**
     * 本次录音会话里系统真实确认生效的效果（未推流 / 调试音 / 重建期间为空）。
     * UI 只把这里返回的效果写成「已确认生效」，不把用户选择当成生效。
     */
    fun confirmedEffects(): Set<CaptureEffect> = audioEffects?.confirmedEffects() ?: emptySet()

    /**
     * 更新协议音量档位（UI 在主线程调用，见 [MainViewModel.pushVolume]）。
     *
     * 主页十档点轨运行中可调（D-18）：采集线程每包封包时读取 [volume]，
     * 因此改档在下一包即生效，无需重建链路。取值范围协议档位 0-9。
     */
    fun updateVolume(value: Int) {
        volume = value.coerceIn(0, 9)
    }

    /**
     * 更新采集选项（UI 在主线程调用，见 [MainViewModel.pushCaptureSettings]）。
     *
     * **变更即时生效**：正在推流时置位 [captureSettingsChanged]，采集线程走与
     * "硬件热切换"同一条重建路径释放并重建 AudioRecord（含重新应用设备偏好与
     * 系统效果），用户无需停止推流；未推流时只记录，下次 START 经 Intent 带入。
     * 选择"即时生效"而非"下次录音时生效"的理由：麦克风/音源切换的典型场景就是
     * 会话进行中（插入 USB 声卡、发现默认音源被系统改坏），要求用户先断链重来
     * 体验更差；且重建路径本就为硬件热插拔存在，已被现有代码验证过。
     */
    fun updateCaptureSettings(settings: CaptureSettings) {
        val sanitized = settings.sanitize(unprocessedSupported = deviceManager.isUnprocessedSupported())
        if (sanitized == captureSettings) {
            return
        }
        captureSettings = sanitized
        AppLog.i(
            TAG,
            "采集选项已更新：audioSource=${sanitized.audioSource}，" +
                "micDeviceId=${sanitized.micDeviceId}，" +
                "ns=${sanitized.noiseSuppressor} aec=${sanitized.echoCanceler} " +
                "agc=${sanitized.gainControl}"
        )
        if (isStreaming && !debugTone) {
            // 只有真的在推流时才需要采集线程重建 AudioRecord（与“正在调整采集”对应）。
            captureSettingsChanged.set(true)
            postMessage(getString(R.string.capture_msg_settings_applied))
        }
    }

    /**
     * 运行中切换调试音（04 采集设置即时生效）。
     *
     * 调试音不打开 AudioRecord：切到调试音时采集线程会释放录音/效果对象并改写正弦；
     * 切回麦克风时会按当前音源/设备/效果重新打开 AudioRecord；若没有麦克风权限或
     * 设备不可用，失败会走真实错误上报，不假装成功。
     */
    fun updateDebugTone(value: Boolean) {
        if (debugTone == value) return
        debugTone = value
        AppLog.i(TAG, "调试音已${if (value) "开启" else "关闭"}")
        if (isStreaming) {
            captureSettingsChanged.set(true)
            postMessage(if (value) "已改用调试音：不打开麦克风、不经过系统效果" else "已改用麦克风采集")
        }
    }

    /** 从 START Intent 读取采集选项并清洗（未知音源/不支持的 UNPROCESSED 回落 DEFAULT）。 */
    private fun readCaptureSettings(intent: Intent): CaptureSettings {
        val raw = CaptureSettings(
            audioSource = intent.getIntExtra(EXTRA_AUDIO_SOURCE, AudioSourceIds.DEFAULT),
            micDeviceId = intent.getIntExtra(EXTRA_MIC_DEVICE_ID, CaptureSettings.MIC_DEVICE_AUTO),
            noiseSuppressor = intent.getBooleanExtra(EXTRA_NOISE_SUPPRESSOR, false),
            echoCanceler = intent.getBooleanExtra(EXTRA_ECHO_CANCELER, false),
            gainControl = intent.getBooleanExtra(EXTRA_GAIN_CONTROL, false)
        )
        return raw.sanitize(unprocessedSupported = deviceManager.isUnprocessedSupported())
    }

    private fun isConnected(): Boolean = connection?.isClosed == false && connection != null

    // ------------------------------------------------------------------
    // 服务启停
    // ------------------------------------------------------------------

    /** 启动服务：上前台通知，打开 TCP 控制端口，进入监听。 */
    private fun startCapture(selection: TransportSelection?, sessionToken: Long) {
        if (isRunning) {
            return
        }
        activeSessionToken = sessionToken
        sessionLive = true
        // 尽早把本次选择交给轮询读取；若选择缺失，下面的校验会明确失败。
        if (selection != null) connectionSelection = selection
        lastError = null
        actualSampleRate = 0
        notifyState(STATE_STARTING, "正在启动…", sessionToken)

        // 1) 前台通知：必须在 startForegroundService 之后尽快调用，否则会被系统判为 ANR/崩溃。
        //    Android 14+ 对 microphone 型前台服务有权限校验；拿不到麦克风权限时逐级降级，
        //    保证"调试音模式"在无麦克风权限的设备上仍可用。
        if (!startForegroundSafely()) {
            fail("无法启动前台服务，请稍后重试或检查系统限制")
            return
        }

        // 2) 参数校验
        if (controlPort !in 1..65535) {
            fail("控制端口非法：$controlPort")
            return
        }
        if (volume !in 0..255) {
            fail("音量非法：$volume（协议字段为 u8）")
            return
        }

        // 3) 启动请求必须携带完整选择；缺少选择明确失败，不猜默认值。
        if (selection == null) {
            fail("启动请求缺少连接选择，请返回连接页重新启动")
            return
        }
        connectionSelection = selection
        // 4) 权限兜底检查只看本次会话的服务内选择（与界面申请共用同一纯函数）。
        //    按当前调度设置（调试音不要求麦克风）分类：通知被拒、调试音不拿麦克风都不阻断。
        val permissionPlan = PermissionPlanner.plan(
            selection,
            debugTone = debugTone,
            sdk = Build.VERSION.SDK_INT
        )
        val missingPermissions = permissionPlan.missingBlocking(Permissions.granted(this))
        if (missingPermissions.isNotEmpty()) {
            val labels = missingPermissions.map { permissionPlan.requirement(it)?.label ?: it }
            fail("缺少权限：${labels.joinToString("、")}，请返回连接页点击「开始采集」并授权")
            return
        }

        // 5) WakeLock：息屏后保持 CPU 运行
        acquireWakeLock()

        // 6) TCP 控制服务器（手机 = server，等 PC 客户端连入）
        if (selection.mode == ConnectionMode.DIRECT) {
            isRunning = true
            directHint = if (selection.directPhoneGo) "正在准备手机建组…" else "正在准备无线直连…"
            val session = DirectSession(
                platform = AndroidDirectPlatform(this),
                phoneGo = selection.directPhoneGo,
                ready = { address -> if (isCurrentSession(sessionToken)) openServer(address, sessionToken) },
                message = { text ->
                    if (isCurrentSession(sessionToken)) {
                        directHint = text
                        if (!isConnected()) notifyState(STATE_LISTENING, text, sessionToken)
                        if (!isConnected()) updateNotification(text, sessionToken)
                    }
                },
                failed = { text -> if (isCurrentSession(sessionToken)) fail(text, sessionToken) },
                groupInfo = { credential -> if (isCurrentSession(sessionToken)) directGroupInfo = credential },
                logSink = { text -> AppLog.i("DirectSession", text) }
            )
            directSession = session
            session.start()
            return
        }
        if (connectionMode == ConnectionMode.BLUETOOTH) {
            val enabled = try {
                getSystemService(android.bluetooth.BluetoothManager::class.java)?.adapter?.isEnabled == true
            } catch (_: SecurityException) { false }
            if (!enabled) {
                fail("请先开启蓝牙并授予附近设备权限，再启动等待连接")
                return
            }
        }
        openServer(null, sessionToken)
    }

    /** Direct binds to the phone's group interface, even while Windows is GO. */
    private fun openServer(directAddress: InetAddress?, sessionToken: Long = activeSessionToken) {
        if (!isCurrentSession(sessionToken)) return
        val sock = try {
            if (directAddress != null) ServerSocket(controlPort, 1, directAddress)
            else
            if (connectionMode.localOnly) ServerSocket(controlPort, 1, java.net.InetAddress.getByName("127.0.0.1"))
            else ServerSocket(controlPort)
        } catch (e: IOException) {
            fail("无法监听控制端口 $controlPort：${e.message}（可能被其他应用占用）", sessionToken)
            releaseWakeLock()
            return
        }
        serverSocket = sock
        if (connectionMode == ConnectionMode.BLUETOOTH) {
            bluetoothTransport = BluetoothTransport(this, controlPort) { message ->
                mainHandler.post {
                    if (isCurrentSession(sessionToken)) listener?.onMessage(sessionToken, message)
                }
            }.also { it.start() }
        }

        // 5) accept 循环
        isRunning = true
        val thread = Thread({ serverLoop(sock, sessionToken) }, "womic-tcp-server")
        serverThread = thread
        thread.start()

        notifyState(STATE_LISTENING, "${connectionMode.title} · 等待电脑连接", sessionToken)
        updateNotification("等待电脑连接 · ${listeningAddress()}", sessionToken)
    }

    /** 停止服务并释放全部资源（可重复调用）。 */
    private fun stopCapture(state: String, reason: String) {
        // 先关闭会话代次的“仍然有效”：旧线程 / 迟到的 Direct、采集、蓝牙回调随之失效，
        // 只允许下面的终端状态通知交付给当前会话。
        sessionLive = false
        // 采集链路
        directSession?.close()
        directSession = null
        directGroupInfo = null
        directHint = ""
        bluetoothTransport?.close()
        bluetoothTransport = null
        stopStreaming("服务停止")

        // 连接与服务器
        teardownConnection("服务停止", notify = false)
        val sock = serverSocket
        serverSocket = null
        serverThread?.interrupt()
        serverThread = null
        if (sock != null) {
            try {
                sock.close()
            } catch (t: Throwable) {
                AppLog.w(TAG, "关闭 ServerSocket 异常：${t.message}")
            }
        }

        try {
            audioManager?.unregisterAudioDeviceCallback(deviceCallback)
        } catch (t: Throwable) {
            AppLog.w(TAG, "注销 AudioDeviceCallback 失败：${t.message}")
        }

        releaseWakeLock()
        isRunning = false

        try {
            ServiceCompat.stopForeground(this, ServiceCompat.STOP_FOREGROUND_REMOVE)
        } catch (t: Throwable) {
            AppLog.w(TAG, "stopForeground 失败：${t.message}")
        }

        if (state == STATE_ERROR) {
            lastError = reason
        } else {
            lastError = null
        }
        notifyTerminalState(state, reason)
    }

    /** 出错停止：把原因回传给 UI。 */
    private fun fail(message: String, token: Long = activeSessionToken) {
        // 旧会话线程 / 迟到任务不得把已经重新开始的会话打停。
        if (!isCurrentSession(token)) return
        AppLog.e(TAG, message)
        stopCapture(STATE_ERROR, message)
        mainHandler.post { if (token == activeSessionToken) listener?.onError(token, message) }
        try {
            stopSelf()
        } catch (t: Throwable) {
            AppLog.w(TAG, "stopSelf 失败：${t.message}")
        }
    }

    // ------------------------------------------------------------------
    // TCP 服务器与连接驱动
    // ------------------------------------------------------------------

    /** accept 循环：一次只服务一个客户端，断开后继续等下一个。 */
    private fun serverLoop(sock: ServerSocket, sessionToken: Long) {
        AppLog.i(TAG, "TCP 控制服务器已监听 :$controlPort")
        while (!Thread.currentThread().isInterrupted && !sock.isClosed && isCurrentSession(sessionToken)) {
            try {
                val client = sock.accept()
                if (!isCurrentSession(sessionToken)) {
                    try {
                        client.close()
                    } catch (_: IOException) {
                    }
                    break
                }
                if (connectionMode == ConnectionMode.BLUETOOTH && bluetoothTransport?.owns(client) != true) {
                    AppLog.w(TAG, "拒绝非蓝牙转接连接：内部来源端口=${client.port}")
                    client.close()
                    continue
                }
                synchronized(this) {
                    if (!isCurrentSession(sessionToken)) {
                        try {
                            client.close()
                        } catch (_: IOException) {
                        }
                        return
                    }
                    // 已有连接：礼貌拒绝（官方 app 同样只服务一个客户端）
                    val existing = connection
                    if (existing != null && !existing.isClosed) {
                        try {
                            client.close()
                        } catch (_: IOException) {
                        }
                        continue
                    }
                    connection = client
                    peerDescription = client.inetAddress.hostAddress ?: "?"
                    val thread = Thread({ connectionLoop(client, sessionToken) }, "womic-conn")
                    connThread = thread
                    thread.start()
                    // 上一会话的推流可能还没收尾（看门狗只关了 TCP，采集线程由旧
                    // 连接线程负责停；若新会话已抢先接管，旧清理会按归属校验跳过
                    // stopStreaming）——这里补一手，交主线程收尾，避免新会话
                    // startStreaming 被 `if (isStreaming) return` 顶掉。
                    if (isStreaming) {
                        mainHandler.post {
                            if (isCurrentSession(sessionToken)) stopStreaming("上一会话遗留推流，新会话接管")
                        }
                    }
                }
                AppLog.i(TAG, "电脑客户端已连接：${peerDescription}")
                // 电脑已经找到并连上直连组：停止 GO 的 P2P 发现，避免
                // discoverPeers 持续做扫描/短监听把组内音频周期性地打断。
                mainHandler.post {
                    if (isCurrentSession(sessionToken) && connection === client) {
                        directSession?.stopGoDiscoveryForConnectedPeer()
                    }
                }
                notifyState(STATE_CONNECTED, "电脑已连上：${peerDescription}", sessionToken)
                updateNotification("电脑已连上，还没开始接收声音", sessionToken)
            } catch (e: IOException) {
                if (!sock.isClosed) {
                    AppLog.w(TAG, "accept 失败：${e.message}")
                }
                break
            }
        }
        AppLog.i(TAG, "TCP 控制服务器退出")
    }

    /**
     * 单连接驱动：阻塞读 -> FrameDecoder -> [WomicSession] -> 写回应答 -> 分派事件。
     * 返回即连接结束（对端关闭/异常/看门狗超时）。
     */
    private fun connectionLoop(client: Socket, sessionToken: Long) {
        var closeReason = "连接结束"
        var watchdog: Thread? = null
        try {
            if (!isCurrentSession(sessionToken)) {
                client.close()
                return
            }
            client.tcpNoDelay = true
            val input = client.getInputStream()
            val output = client.getOutputStream()
            val decoder = FrameDecoder()
            val sess = WomicSession(object : SessionHost {
                override fun nowMs(): Long = SystemClock.elapsedRealtime()
            })
            session = sess

            // 心跳看门狗：镜像官方 V1/k.java（每 5s，无心跳即断）
            watchdog = startWatchdog(sess, client)

            val buf = ByteArray(4096)
            while (!Thread.currentThread().isInterrupted && !client.isClosed) {
                val n = input.read(buf)
                if (n < 0) {
                    closeReason = "PC 客户端关闭了连接"
                    break
                }
                val frames = decoder.feed(buf, n)
                for (frame in frames) {
                    sess.onFrame(frame)
                    if (frame.type == 101 && connectionMode.localOnly && !sess.streamMedia) {
                        throw IOException("所选连接方式需要流式音频，请在 Windows 选择相同方式")
                    }
                    if (sess.streamMedia && streamConnection !== client) {
                        streamConnection = client
                        streamWriter = { bytes -> synchronized(output) { output.write(bytes); output.flush() } }
                    }
                    // 先写应答（协议顺序：PC 收到 status 才认为请求完成）
                    val replies = sess.drainReplies()
                    for (r in replies) {
                        synchronized(output) { output.write(r); output.flush() }
                    }
                    if (replies.isNotEmpty()) {
                        output.flush()
                    }
                    // 再分派副作用事件（start/stop/disconnect）
                    val events = sess.drainEvents()
                    for (event in events) {
                        dispatchEvent(event, peerDescription, client, sessionToken)
                    }
                }
            }
        } catch (e: Exception) {
            closeReason = "连接异常：${e.message}"
        } finally {
            // 看门狗按连接归属收尾：只停自己这条连接的看门狗，绝不碰新会话的
            watchdog?.interrupt()
            // 带上本条连接自己的 socket：清理只允许作用于自己的连接（见 teardownConnection）
            if (streamConnection === client) { streamConnection = null; streamWriter = null }
            teardownConnection(closeReason, client, sessionToken = sessionToken)
        }
    }

    /** 会话事件 -> 主线程执行（start/stop 触摸编码器与采集线程，只允许主线程）。 */
    private fun dispatchEvent(event: SessionEvent, peer: String, client: Socket, sessionToken: Long) {
        mainHandler.post {
            if (!isCurrentSession(sessionToken)) return@post
            when (event) {
                is SessionEvent.StartStreaming -> {
                    negotiatedMediaPort = event.mediaPort
                    negotiatedSampleRate = session?.sampleRate ?: SampleRates.TABLE[SampleRates.DEFAULT_INDEX]
                    framesPerPacket = OpusEncoder.framesOf(negotiatedSampleRate, Defaults.FRAME_MS)
                    startStreaming(peer, sessionToken)
                }
                SessionEvent.StopStreaming -> {
                    stopStreaming("PC 客户端请求停止")
                    // 媒体停了但控制连接还在：回到「电脑已连上，还没听到声音」，
                    // 不能继续显示「正在发送」这种过期的成功状态。
                    if (isConnected()) {
                        notifyState(STATE_CONNECTED, "电脑已连上：$peerDescription", sessionToken)
                        updateNotification("电脑已连上，还没开始接收声音", sessionToken)
                    }
                }
                is SessionEvent.Disconnected -> {
                    teardownConnection("连接断开（reason ${event.reason}）", client, sessionToken = sessionToken)
                }
            }
        }
    }

    /**
     * 看门狗线程：每 5s 调一次 [WomicSession.checkHeartbeatWatchdog]，超时则关闭 socket。
     *
     * 返回该线程，交给 [connectionLoop] 在 `finally` 里按**连接归属**打断——
     * 共享字段 [watchdogThread] 可能已被新会话覆盖，不能拿来收尾旧连接。
     */
    private fun startWatchdog(sess: WomicSession, client: Socket): Thread {
        val thread = Thread({
            while (!Thread.currentThread().isInterrupted && !client.isClosed) {
                try {
                    Thread.sleep(WATCHDOG_PERIOD_MS)
                } catch (e: InterruptedException) {
                    break
                }
                if (client.isClosed) break
                val alive = sess.checkHeartbeatWatchdog(SystemClock.elapsedRealtime())
                if (!alive) {
                    AppLog.w(TAG, "心跳看门狗超时（${WATCHDOG_PERIOD_MS}ms 无 105 心跳），断开连接")
                    try {
                        client.close()
                    } catch (_: IOException) {
                    }
                    break
                }
            }
        }, "womic-watchdog")
        watchdogThread = thread
        thread.isDaemon = true
        thread.start()
        return thread
    }

    /**
     * 连接级清理：停推流、关 socket、清会话；服务器保持监听。
     *
     * [owner] 是发起本次清理的那条连接自己的 socket（[connectionLoop] 传入）。
     *
     * **归属校验（C15 重连回归，见 logcat 实证）**：看门狗超时是"先 `close()` 旧
     * socket，再由旧连接线程收尾"两步；在旧连接线程被唤醒（10~40ms）之前，accept
     * 线程完全可能已经接下**新会话**并把 [connection] 换成新 socket（判定条件
     * `existing.isClosed` 恰好被看门狗的 close 置真）。此时若仍按 [connection]
     * 字段清理，就会把新会话的 socket 关掉、把 `session` / `negotiated*` 清零——
     * 新连接随即在 `tcpNoDelay` 处抛 `Socket is closed`，PC 侧看到 EOF。
     *
     * 因此：只有"我仍是当前连接"时才清共享状态、打断看门狗/连接线程引用；
     * 否则只关自己的 socket，不去动新会话的任何状态。
     */
    private fun teardownConnection(
        reason: String,
        owner: Socket? = null,
        notify: Boolean = true,
        sessionToken: Long = activeSessionToken
    ) {
        // 旧会话的清理线程不能碰新会话的共享状态，只关它自己的 socket。
        if (sessionToken != activeSessionToken) {
            val stale = owner
            if (stale != null && !stale.isClosed) {
                try {
                    stale.close()
                } catch (_: Throwable) {
                }
            }
            AppLog.i(TAG, "过期会话清理已忽略（不动当前会话状态）：$reason")
            return
        }
        var owned = false
        var toClose: Socket? = null
        synchronized(this) {
            val current = connection
            if (owner == null || current === owner) {
                // 我仍是当前连接（含 owner 缺省的旧调用点）：按原语义整体清理
                owned = true
                toClose = current
                connection = null
                session = null
                negotiatedSampleRate = 0
                negotiatedMediaPort = -1
                peerDescription = ""

                watchdogThread?.interrupt()
                watchdogThread = null
                connThread?.interrupt()
                connThread = null
            } else {
                // 过期清理：新会话已接管，只关自己这条（不能碰 connection/session）
                toClose = owner
            }
        }

        if (owned) {
            // 推流是服务级资源（单会话）：仍归我时才停，避免把新会话的推流停掉
            stopStreaming(reason)
        }

        val client = toClose
        if (client != null && !client.isClosed) {
            try {
                client.close()
            } catch (t: Throwable) {
                AppLog.w(TAG, "关闭连接异常：${t.message}")
            }
        }
        AppLog.i(
            TAG,
            if (owned) "连接已清理：$reason" else "过期连接清理（新会话已接管，不动其状态）：$reason"
        )

        if (owned && notify && isRunning && isCurrentSession(sessionToken)) {
            // 电脑端连接已结束，手机仍在等待：重新开始 GO 发现，供下次 WPS 加入。
            // 若期间已有新客户端接入，则保持停止发现（由新连接负责再次停止）。
            mainHandler.post {
                if (isCurrentSession(sessionToken) && connection == null) {
                    directSession?.resumeGoDiscoverability()
                }
            }
            notifyState(STATE_LISTENING, "${connectionMode.title} · 等待电脑连接", sessionToken)
            updateNotification("等待电脑连接 · ${listeningAddress()}", sessionToken)
        }
    }

    // ------------------------------------------------------------------
    // 推流启停（START / STOP 事件驱动）
    // ------------------------------------------------------------------

    /** PC 发来 START：开 UDP（协商媒体端口）-> 编码器 -> 采集线程。 */
    private fun startStreaming(peer: String, sessionToken: Long = activeSessionToken) {
        if (sessionToken != activeSessionToken) return
        if (isStreaming) {
            return
        }
        val rate = negotiatedSampleRate
        if (rate !in SampleRates.TABLE) {
            fail("协商采样率非法：$rate（协议表 ${SampleRates.TABLE.toList()}）", sessionToken)
            return
        }
        val port = negotiatedMediaPort
        if (port !in 1..65535) {
            fail("协商媒体端口非法：$port", sessionToken)
            return
        }

        lastError = null
        // 注意：这里不回到 STATE_STARTING。控制连接已经建立，四站进度不能从
        //「已连上」倒退；在采集线程真正开跑前保持「电脑已连上，还没听到声音」。
        AppLog.i(TAG, "电脑已请求开始接收，正在启动采集…")

        // 1) UDP：目标 = PC 客户端地址 + CONFIG 协商的媒体端口
        val writer = streamWriter
        val owner = connection
        val sender: MediaSender = if (writer != null && streamConnection === owner)
            StreamMediaSender(writer) { try { owner?.close() } catch (_: IOException) {} }
        else UdpSender()
        if (!sender.open(peer, port)) {
            fail(sender.lastError ?: "UDP 打开失败", sessionToken)
            return
        }
        udpSender = sender

        // 2) Opus 编码器（协商采样率，20ms 帧；协议无带内 FEC 通道，关闭）
        val frames = OpusEncoder.framesOf(rate, Defaults.FRAME_MS)
        val enc = OpusEncoder()
        if (!enc.create(
                sampleRate = rate,
                channels = 1,
                bitrateBps = BuildConfig.DEFAULT_BITRATE,
                frameSize = frames,
                complexity = OPUS_COMPLEXITY,
                inbandFec = false
            )
        ) {
            fail("Opus 编码器创建失败：" + (OpusEncoder.loadErrorMessage() ?: "未知原因"), sessionToken)
            return
        }
        encoder = enc
        framesPerPacket = frames

        // 3) AudioRecord（调试音模式跳过，直接合成正弦）
        if (!debugTone) {
            val rec = openRecorder(rate, frames)
            if (rec == null) {
                fail(
                    lastError ?: "AudioRecord 初始化失败（麦克风可能被其他应用独占，或权限未授予）",
                    sessionToken
                )
                return
            }
            recorder = rec
            actualSampleRate = rec.sampleRate

            try {
                audioManager?.registerAudioDeviceCallback(deviceCallback, mainHandler)
            } catch (t: Throwable) {
                AppLog.w(TAG, "注册 AudioDeviceCallback 失败：${t.message}")
            }
        } else {
            actualSampleRate = rate
            AppLog.i(TAG, "调试音模式：不打开 AudioRecord，合成 ${TONE_FREQUENCY_HZ}Hz 正弦")
        }

        // 3.5) R-38a 对账链路：旁路 UDP 到 media_port + 1（端口越界则跳过）。
        //     独立 socket / 独立线程，任何失败只记日志，推流照常。
        reconcileLink?.close()
        val reconcilePort = port + RECONCILE_PORT_OFFSET
        if (sender is UdpSender && reconcilePort in 1..65535) {
            reconcileLink = ReconcileLink(
                peerHost = peer,
                peerPort = reconcilePort,
                sentPackets = { udpSender?.packetsSent?.toInt() ?: 0 },
                lastSeq = { lastSeqSent },
                log = { AppLog.w(TAG, it) }
            ).also { it.start() }
        } else {
            AppLog.w(TAG, "媒体端口 $port 加 1 越界，跳过对账通道")
        }

        // 4) 采集线程
        hardwareChanged.set(false)
        val thread = Thread({ captureLoop(sessionToken) }, "womic-capture")
        captureThread = thread
        thread.start()
        isStreaming = true
        sessionStartElapsedMs = SystemClock.elapsedRealtime()

        notifyState(
            STATE_STREAMING,
            "→ ${peerDescription} · ${sender.targetDescription()} · ${actualSampleRate}Hz",
            sessionToken
        )
        updateNotification("正在发送 → ${sender.targetDescription()}", sessionToken)
    }

    /** 停推流：停采集线程、释放 recorder/编码器/UDP；TCP 连接保持。 */
    private fun stopStreaming(reason: String) {
        val thread = captureThread
        captureThread = null
        if (thread != null) {
            thread.interrupt()
            try {
                thread.join(1500)
            } catch (e: InterruptedException) {
                Thread.currentThread().interrupt()
            }
        }
        isStreaming = false
        sessionStartElapsedMs = 0L

        releaseRecorder()
        encoder?.destroy()
        encoder = null
        udpSender?.close()
        udpSender = null
        reconcileLink?.close()
        reconcileLink = null

        try {
            audioManager?.unregisterAudioDeviceCallback(deviceCallback)
        } catch (t: Throwable) {
            // 未注册时忽略
        }
        AppLog.i(TAG, "推流已停止：$reason")
    }

    // ------------------------------------------------------------------
    // 采集主流程
    // ------------------------------------------------------------------

    /** 采集线程主体：阻塞读 -> 编码 -> 封包（格式 C）-> 发送。 */
    private fun captureLoop(sessionToken: Long) {
        val pcm = ShortArray(OpusEncoder.MAX_FRAME)
        val payload = ByteArray(OpusEncoder.MAX_PAYLOAD)

        var seq = 0
        var restarts = 0
        var shortReads = 0L
        var lastLevelPostMs = 0L
        var lastNotifyMs = 0L

        // 调试音：合成器（相位跨帧连续）+ 节奏器（绝对时间轴，R-22）。
        // 真实麦克风模式由 AudioRecord.read() 提供硬件时钟，不需要节奏器——
        // 这也是"切麦克风就干净、开调试音就爆音"的分水岭。
        val toneGen = ToneGenerator(
            sampleRate = actualSampleRate.coerceAtLeast(1),
            frequencyHz = TONE_FREQUENCY_HZ,
            amplitude = TONE_AMPLITUDE
        )
        val pacer = FramePacer(frameMs = Defaults.FRAME_MS.toLong())

        while (!Thread.currentThread().isInterrupted && isCurrentSession(sessionToken)) {
            // 硬件变化（插拔耳机/USB 声卡/蓝牙）或采集选项变更（UI 推送）：
            // 重建 AudioRecord（调试音模式没有 AudioRecord，无需处理）
            val deviceChanged = hardwareChanged.getAndSet(false)
            val settingsChanged = captureSettingsChanged.getAndSet(false)
            if ((deviceChanged || settingsChanged) && debugTone) {
                // 调试音不持有 AudioRecord：释放既有录音/效果对象，下一轮由合成器提供声音。
                releaseRecorder()
                continue
            }
            if (deviceChanged || settingsChanged) {
                AppLog.i(
                    TAG,
                    if (deviceChanged) {
                        "检测到音频设备变化，重建 AudioRecord"
                    } else {
                        "采集选项变更，重建 AudioRecord"
                    }
                )
                releaseRecorder()
                SystemClock.sleep(RESTART_BACKOFF_MS)
                val rec = openRecorder(negotiatedSampleRate, framesPerPacket)
                if (rec == null) {
                    val reason = if (settingsChanged) {
                        "应用新采集选项时 AudioRecord 重建失败：${lastError ?: "未知原因"}"
                    } else {
                        "音频设备变化后无法重新初始化 AudioRecord"
                    }
                    mainHandler.post { fail(reason, sessionToken) }
                    return
                }
                recorder = rec
                continue
            }

            val rec = recorder
            val read: Int
            if (debugTone || rec == null) {
                // 调试音：合成 440Hz 正弦（相位跨帧连续），按**绝对时间轴**发帧。
                // 旧实现是"固定 sleep(FRAME_MS)"，没算编码+组包+发送耗时 → 每帧实际
                // 周期 = 20ms + 处理耗时 → 慢于实时 5~15% → PC 环形缓冲被抽干 →
                // 周期性欠载爆音（R-22）。现在由 FramePacer 负责补足到 20ms/帧。
                read = toneGen.fill(pcm, framesPerPacket)
                pacer.awaitNextFrame()
            } else {
                // 阻塞读取：没有数据时线程挂起，不占用 CPU
                read = rec.read(pcm, 0, framesPerPacket)
            }

            if (read == framesPerPacket) {
                restarts = 0

                // 电平
                val now = SystemClock.elapsedRealtime()
                if (now - lastLevelPostMs >= LEVEL_INTERVAL_MS) {
                    lastLevelPostMs = now
                    val level = LevelMeter.analyze(pcm, 0, framesPerPacket)
                    mainHandler.post {
                        if (isCurrentSession(sessionToken)) {
                            listener?.onLevel(sessionToken, level.rmsDb, level.peakDb)
                        }
                    }
                }

                // 编码
                val payloadLen = encoder?.encode(pcm, payload) ?: -1
                if (payloadLen <= 0) {
                    AppLog.w(TAG, "编码失败：$payloadLen，跳过本帧")
                    continue
                }

                // 封包（WO Mic 格式 C：11 字节头 + payload，规格 v1 第 3 节）
                // 时间戳用采集侧单调时钟（elapsedRealtime 毫秒），seq 每真实帧 +1。
                val ts = SystemClock.elapsedRealtime()
                val frameSeq = seq
                val packet = WomicPacketizer.build(frameSeq, ts, payload.copyOf(payloadLen), volume)
                seq = (seq + 1) and 0xFFFF
                lastSeqSent = frameSeq // R-38a：探针里要报给 PC 对账

                // 发送
                val sender = udpSender
                if (sender == null) {
                    mainHandler.post { fail("UDP sender 为空", sessionToken) }
                    return
                }
                // 发送（逻辑不变：仍只调一次 send，仅把返回值留给下面的埋点分支）
                val sent = sender.send(packet, packet.size)
                if (!sent) {
                    if (sender.failureStreak >= MAX_SEND_FAILURES) {
                        mainHandler.post {
                            fail(
                                "连续 ${sender.failureStreak} 次发送失败，已停止：${sender.lastError}",
                                sessionToken
                            )
                        }
                        return
                    }
                } else if (frameSeq == 0) {
                    // 诊断埋点（每个会话仅一条，不逐包打）：C05 联调失败时可直接从
                    // logcat 确认"app 到底发没发首包"，与 pc_client.py C05 失败路径
                    // 的 nc/ps、/proc/net/udp 抓取互补，区分 app 侧未发包与 tap 侧
                    // 未收到。调试音模式同样经过这里（该模式不打开 AudioRecord）。
                    AppLog.i(
                        TAG,
                        "首个 UDP 包已发送 seq=$frameSeq ts=$ts 目标=${sender.targetDescription()}"
                    )
                }

                if (now - lastNotifyMs >= NOTIFY_INTERVAL_MS) {
                    lastNotifyMs = now
                    updateNotification("正在发送 → ${sender.targetDescription()} · ${sender.packetsSent} 包", sessionToken)
                }
                continue
            }

            if (debugTone || rec == null) {
                continue
            }

            when (read) {
                AudioRecord.ERROR_INVALID_OPERATION -> {
                    mainHandler.post {
                        fail("AudioRecord 状态错误（ERROR_INVALID_OPERATION）：录音被系统回收", sessionToken)
                    }
                    return
                }
                AudioRecord.ERROR_BAD_VALUE -> {
                    mainHandler.post { fail("AudioRecord 参数错误（ERROR_BAD_VALUE）", sessionToken) }
                    return
                }
                AudioRecord.ERROR_DEAD_OBJECT -> {
                    // 典型：另一个应用抢占了麦克风 / 音频服务重启 / 蓝牙设备断开
                    restarts++
                    AppLog.w(TAG, "ERROR_DEAD_OBJECT，重建 AudioRecord（第 $restarts 次）")
                    if (restarts > MAX_RESTARTS) {
                        mainHandler.post {
                            fail("AudioRecord 连续 $restarts 次失效（麦克风可能被其他应用独占）", sessionToken)
                        }
                        return
                    }
                    releaseRecorder()
                    SystemClock.sleep(RESTART_BACKOFF_MS * restarts)
                    val newRec = openRecorder(negotiatedSampleRate, framesPerPacket)
                    if (newRec == null) {
                        mainHandler.post { fail("重建 AudioRecord 失败", sessionToken) }
                        return
                    }
                    recorder = newRec
                }
                AudioRecord.ERROR -> {
                    AppLog.w(TAG, "AudioRecord 通用错误，重试")
                    SystemClock.sleep(RESTART_BACKOFF_MS)
                }
                else -> {
                    // 0 < read < framesPerPacket：短读。首帧常见，攒够一帧再编码更稳。
                    shortReads++
                    if (shortReads % 100L == 0L) {
                        AppLog.w(TAG, "累计短读 $shortReads 次（read=$read < $framesPerPacket）")
                    }
                }
            }
        }

        AppLog.i(TAG, "采集线程退出")
    }

    // ------------------------------------------------------------------
    // AudioRecord
    // ------------------------------------------------------------------

    /**
     * 打开 AudioRecord。
     *
     * 音源默认 [AudioSourceIds.DEFAULT]（= `MediaRecorder.AudioSource.DEFAULT`），
     * 与官方 app 默认值一致（证据 V1/f.java：audioSource=0），用户可在"采集设置"
     * 里改选其他档位（含需设备支持的 UNPROCESSED，读取时已清洗回落）。
     * 选档理由：WO Mic 是单向推流（手机麦克风 -> PC），手机上不存在回声环路，
     * 无需 VOICE_COMMUNICATION 的 AEC 通路；且 DEFAULT 不会像
     * VOICE_COMMUNICATION 那样在部分设备上强制降到 16kHz。
     *
     * 输入设备：用户在"采集设置"里选定后经 [CaptureSettings.micDeviceId] 传入，
     * 由 [applyPreferredDevice] 在 startRecording 之前应用；未选（自动）时
     * 不调用 setPreferredDevice，与改动前行为一致。
     *
     * 系统效果（NS/AEC/AGC）：录音开始后由 [attachSystemEffects] 绑定到本会话，
     * 全部由 framework 效果类实现（零自研算法）。
     *
     * 采样率：按协商值申请；部分设备仍会强制调整，此时以 [AudioRecord.getSampleRate]
     * 的**实际值**为准重新推导编码器参数并继续推流（PC 端按协商率解码，极端情况下
     * 会变调，但好过直接失败；日志会明确告警）。
     *
     * @return 成功返回 AudioRecord；失败返回 null 并置 [lastError]
     */
    private fun openRecorder(sampleRate: Int, frameSize: Int): AudioRecord? {
        val settings = captureSettings
        val minBuffer = AudioRecord.getMinBufferSize(
            sampleRate,
            AudioFormat.CHANNEL_IN_MONO,
            AudioFormat.ENCODING_PCM_16BIT
        )
        if (minBuffer <= 0) {
            lastError = "该设备不支持 ${sampleRate}Hz 单声道 16bit 采集（getMinBufferSize=$minBuffer）"
            AppLog.e(TAG, lastError!!)
            return null
        }
        // 至少 2 倍最小缓冲，并保证 >= 4 帧，降低欠载概率
        val bufferSize = maxOf(minBuffer * 2, frameSize * 2 * 4)

        val rec = try {
            AudioRecord.Builder()
                .setAudioSource(settings.audioSource)
                .setAudioFormat(
                    AudioFormat.Builder()
                        .setSampleRate(sampleRate)
                        .setChannelMask(AudioFormat.CHANNEL_IN_MONO)
                        .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                        .build()
                )
                .setBufferSizeInBytes(bufferSize)
                .build()
        } catch (t: Throwable) {
            lastError = "AudioRecord 构建异常：${t.message}"
            AppLog.e(TAG, lastError!!, t)
            return null
        }

        if (rec.state != AudioRecord.STATE_INITIALIZED) {
            lastError = "AudioRecord 初始化失败：麦克风可能被其他应用独占，或未授予 RECORD_AUDIO 权限"
            try {
                rec.release()
            } catch (t: Throwable) {
                AppLog.w(TAG, "release 异常：${t.message}")
            }
            AppLog.e(TAG, lastError!!)
            return null
        }

        // 输入设备偏好：必须在 startRecording 之前设置（setPreferredDevice 对已
        // 开始录音的会话是否生效依设备而定，不赌）。失败不中止推流：回退系统
        // 默认设备并给用户明确提示（见 [applyPreferredDevice]）。
        applyPreferredDevice(rec)

        val actual = rec.sampleRate
        if (actual != sampleRate) {
            AppLog.w(TAG, "采样率被平台调整：请求 $sampleRate -> 实际 $actual，按实际值重建编码器")
        }
        actualSampleRate = actual

        // 实际采样率与请求值不同时，必须同步帧长与编码器，否则 Opus 帧长非法
        if (actual != sampleRate) {
            val newFrames = OpusEncoder.framesOf(actual, Defaults.FRAME_MS)
            if (!OpusEncoder.isValidFrame(actual, newFrames)) {
                lastError = "平台返回采样率 ${actual}Hz 与帧长 ${Defaults.FRAME_MS}ms 组合非法"
                try {
                    rec.release()
                } catch (t: Throwable) {
                    AppLog.w(TAG, "release 异常：${t.message}")
                }
                return null
            }
            framesPerPacket = newFrames
            encoder?.destroy()
            val enc = OpusEncoder()
            if (!enc.create(
                    sampleRate = actual,
                    channels = 1,
                    bitrateBps = BuildConfig.DEFAULT_BITRATE,
                    frameSize = newFrames,
                    complexity = OPUS_COMPLEXITY,
                    inbandFec = false
                )
            ) {
                lastError = "按实际采样率 ${actual}Hz 重建编码器失败"
                try {
                    rec.release()
                } catch (t: Throwable) {
                    AppLog.w(TAG, "release 异常：${t.message}")
                }
                return null
            }
            encoder = enc
        }

        try {
            rec.startRecording()
        } catch (t: IllegalStateException) {
            lastError = "startRecording 失败：${t.message}"
            try {
                rec.release()
            } catch (ignore: Throwable) {
                // ignore
            }
            return null
        }
        if (rec.recordingState != AudioRecord.RECORDSTATE_RECORDING) {
            lastError = "录音未真正开始（recordingState=${rec.recordingState}）"
            try {
                rec.release()
            } catch (ignore: Throwable) {
                // ignore
            }
            return null
        }

        // 系统效果（NS/AEC/AGC）绑定本次录音会话；失败只提示不中止
        attachSystemEffects(rec)
        return rec
    }

    /**
     * 应用用户选择的输入设备（`AudioRecord.setPreferredDevice`，API 23+）。
     *
     * 策略（不静默失败）：
     *  - 自动（[CaptureSettings.MIC_DEVICE_AUTO]）：清除既有偏好后交还系统路由；
     *  - 设备已不存在（拔出）：提示 + 回退系统默认设备；
     *  - setPreferredDevice 返回 false（设备失效/本会话不支持）：提示 + 回退。
     * 两种情况都**继续推流**：断链比用错设备更糟，用户提示里已说明实际在用默认设备。
     *
     * @return 成功时返回生效的设备，否则 null。
     */
    private fun applyPreferredDevice(rec: AudioRecord): AudioDeviceInfo? {
        val settings = captureSettings
        if (settings.micDeviceId == CaptureSettings.MIC_DEVICE_AUTO) {
            try {
                rec.setPreferredDevice(null)
            } catch (t: Throwable) {
                AppLog.w(TAG, "清除设备偏好失败：${t.message}")
            }
            return null
        }
        val device = deviceManager.deviceById(settings.micDeviceId)
        if (device == null) {
            postMessage(getString(R.string.capture_msg_device_missing))
            AppLog.w(TAG, "所选输入设备当前不可用：id=${settings.micDeviceId}，回退系统默认")
            return null
        }
        val applied = try {
            rec.setPreferredDevice(device)
        } catch (t: Throwable) {
            AppLog.w(TAG, "setPreferredDevice 异常：${t.message}")
            false
        }
        if (!applied) {
            postMessage(
                getString(
                    R.string.capture_msg_device_switch_failed,
                    AudioDeviceManager.deviceLabel(device)
                )
            )
            AppLog.w(
                TAG,
                "setPreferredDevice 返回 false：${AudioDeviceManager.deviceLabel(device)}，回退系统默认"
            )
            return null
        }
        AppLog.i(TAG, "已偏好输入设备：${AudioDeviceManager.deviceLabel(device)}")
        return device
    }

    /** 按当前采集选项把系统效果绑到录音会话（无效果开关时释放既有对象）。 */
    private fun attachSystemEffects(rec: AudioRecord) {
        // 防御：无论调用方是否已释放，先清既有对象，避免"忘了先 release"的泄漏路径
        releaseSystemEffects()
        val settings = captureSettings
        if (!settings.hasAnyEffect()) {
            return
        }
        val effects = SystemAudioEffects()
        effects.attach(
            sessionId = rec.audioSessionId,
            settings = settings
        ) { name, reason ->
            postMessage(getString(R.string.capture_msg_effect_failed, name, reason))
        }
        audioEffects = effects
        val active = effects.describe()
        AppLog.i(
            TAG,
            "系统效果已绑定会话 ${rec.audioSessionId}：${active.ifEmpty { "（无效果生效）" }}"
        )
    }

    /** 释放系统效果（必须在 AudioRecord.release 之前；可重复调用）。 */
    private fun releaseSystemEffects() {
        val effects = audioEffects
        audioEffects = null
        effects?.release()
    }

    /** 非致命提示 -> 主线程 listener（服务继续运行）。 */
    private fun postMessage(message: String, token: Long = activeSessionToken) {
        mainHandler.post { if (isCurrentSession(token)) listener?.onMessage(token, message) }
    }

    private fun releaseRecorder() {
        // 效果持有录音会话：必须先于 recorder.release() 释放，否则静默泄漏
        releaseSystemEffects()
        val rec = recorder
        recorder = null
        if (rec == null) {
            return
        }
        try {
            if (rec.recordingState == AudioRecord.RECORDSTATE_RECORDING) {
                rec.stop()
            }
        } catch (t: Throwable) {
            AppLog.w(TAG, "stop 异常：${t.message}")
        }
        try {
            rec.release()
        } catch (t: Throwable) {
            AppLog.w(TAG, "release 异常：${t.message}")
        }
    }

    // ------------------------------------------------------------------
    // WakeLock
    // ------------------------------------------------------------------
    private fun acquireWakeLock() {
        if (wakeLock != null) {
            return
        }
        val pm = getSystemService(Context.POWER_SERVICE) as? PowerManager
        val lock = pm?.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "WomicWifiClient:MicCapture")
        if (lock != null) {
            try {
                // 10 小时兜底，正常停止时会显式 release
                lock.acquire(10 * 60 * 60 * 1000L)
                wakeLock = lock
            } catch (t: Throwable) {
                AppLog.w(TAG, "获取 WakeLock 失败：${t.message}")
            }
        }
    }

    private fun releaseWakeLock() {
        val lock = wakeLock
        wakeLock = null
        if (lock != null && lock.isHeld) {
            try {
                lock.release()
            } catch (t: Throwable) {
                AppLog.w(TAG, "释放 WakeLock 失败：${t.message}")
            }
        }
    }

    // ------------------------------------------------------------------
    // 前台服务类型降级链
    // ------------------------------------------------------------------

    /**
     * Android 14+ 对 microphone 型前台服务有 while-in-use 权限校验。
     * 拿不到 RECORD_AUDIO 时（例如只用调试音验证链路），按
     * microphone -> 0（无类型）的顺序降级，全部失败才返回 false。
     */
    private fun startForegroundSafely(): Boolean {
        val notification = buildNotification(stateWord(STATE_STARTING), "正在启动…")
        val attempts = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            listOf(ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE, 0)
        } else {
            listOf(0)
        }
        for (type in attempts) {
            try {
                ServiceCompat.startForeground(this, NOTIFICATION_ID, notification, type)
                return true
            } catch (t: Throwable) {
                AppLog.w(TAG, "startForeground(type=$type) 失败：${t.message}")
            }
        }
        return false
    }

    // ------------------------------------------------------------------
    // 通知
    // ------------------------------------------------------------------
    private fun createNotificationChannel() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            val manager = getSystemService(Context.NOTIFICATION_SERVICE) as? NotificationManager
            if (manager != null && manager.getNotificationChannel(CHANNEL_ID) == null) {
                val channel = NotificationChannel(
                    CHANNEL_ID,
                    CHANNEL_NAME,
                    NotificationManager.IMPORTANCE_LOW
                ).apply {
                    description = "WO Mic 采集推流正在运行时显示"
                    setShowBadge(false)
                }
                manager.createNotificationChannel(channel)
            }
        }
    }

    /**
     * 构建前台通知。
     *
     * 标题 = [stateWord]（与主页大状态徽标逐字一致，D-16 单一事实来源）；
     * 「停止」动作与主页按钮同语义：不直接停服务，而是打开 MainActivity 并
     * 携带 [MainActivity.EXTRA_CONFIRM_STOP]，由 AppNav 弹二次确认（C-05）
     * ——通知里一键直停同样属于"单次误操作即不可逆"，必须走确认。
     */
    private fun buildNotification(title: String, text: String): Notification {
        val contentIntent = PendingIntent.getActivity(
            this,
            1,
            Intent(this, MainActivity::class.java).apply {
                flags = Intent.FLAG_ACTIVITY_SINGLE_TOP or Intent.FLAG_ACTIVITY_CLEAR_TOP
            },
            PendingIntent.FLAG_UPDATE_CURRENT or pendingIntentImmutableFlag()
        )

        val confirmStopIntent = PendingIntent.getActivity(
            this,
            2,
            Intent(this, MainActivity::class.java).apply {
                action = MainActivity.ACTION_CONFIRM_STOP
                putExtra(MainActivity.EXTRA_CONFIRM_STOP, true)
                flags = Intent.FLAG_ACTIVITY_SINGLE_TOP or Intent.FLAG_ACTIVITY_CLEAR_TOP
            },
            PendingIntent.FLAG_UPDATE_CURRENT or pendingIntentImmutableFlag()
        )

        return NotificationCompat.Builder(this, CHANNEL_ID)
            .setContentTitle(title)
            .setContentText(text)
            .setSmallIcon(R.drawable.ic_stat_mic)
            .setContentIntent(contentIntent)
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .setVisibility(NotificationCompat.VISIBILITY_PUBLIC)
            .setCategory(NotificationCompat.CATEGORY_SERVICE)
            .addAction(
                R.drawable.ic_stat_mic,
                getString(R.string.notification_action_stop),
                confirmStopIntent
            )
            .build()
    }

    private fun updateNotification(text: String, token: Long = activeSessionToken) {
        if (!isCurrentSession(token)) return
        val manager = getSystemService(Context.NOTIFICATION_SERVICE) as? NotificationManager ?: return
        try {
            manager.notify(NOTIFICATION_ID, buildNotification(stateWord(currentState()), text))
        } catch (t: Throwable) {
            AppLog.w(TAG, "更新通知失败：${t.message}")
        }
    }

    private fun pendingIntentImmutableFlag(): Int {
        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
            PendingIntent.FLAG_IMMUTABLE
        } else {
            0
        }
    }

    // ------------------------------------------------------------------
    // 回调
    // ------------------------------------------------------------------
    private fun notifyState(state: String, detail: String, token: Long = activeSessionToken) {
        if (!isCurrentSession(token)) {
            AppLog.i(TAG, "$state · $detail（已属于过期会话，不再通知界面）")
            return
        }
        AppLog.i(TAG, "$state · $detail")
        mainHandler.post {
            // 服务侧也按代次兜底：已经进入别的会话（或重新开始 / 会话已结束）后，
            // 旧回调不再交付。
            if (!isCurrentSession(token)) return@post
            listener?.onState(token, state, detail)
        }
    }

    /**
     * 会话的终端状态（已停止 / 错误 / 服务销毁）：此刻 [sessionLive] 已经为 false，
     * 只校验代次没有改成新会话，保证「正在停止…」能收到结束，而旧停止不会盖住新会话。
     */
    private fun notifyTerminalState(state: String, detail: String) {
        val token = activeSessionToken
        AppLog.i(TAG, "$state · $detail")
        mainHandler.post {
            if (token != activeSessionToken) return@post
            listener?.onState(token, state, detail)
        }
    }
}

// ------------------------------------------------------------------
// 调试音：节奏器 + 合成器（R-22）
//
// 两个小类放在本文件（而非各开一个文件）是为了把 R-22 的改动面收在
// MicCaptureService.kt 内；它们是**纯逻辑**（时钟与 sleep 注入为函数），
// 因此可以用假时钟在 JVM 单测里精确验证（见 app/src/test/.../
// FramePacerTest.kt、ToneGeneratorTest.kt）。
// ------------------------------------------------------------------

/**
 * 帧节奏器：把"每帧周期"钉在**绝对时间轴**上（R-22 调试音爆音修复）。
 *
 * 旧实现的缺陷（用户真机实测：PC 端周期性爆音，调缓冲 26/60/120 都一样）：
 * 调试音模式每帧只 `sleep(FRAME_MS)`，**不含编码 + 组包 + 发送的耗时**，
 * 于是实际帧周期 = 20ms + 处理耗时（约 1~3ms）→ 平均慢于实时 5~15% → PC 端
 * 环形缓冲被逐渐抽干 → 周期性欠载爆音。真实麦克风模式由 `AudioRecord.read()`
 * 提供硬件时钟，天然是实时的——这正是"切麦克风就干净"的原因。
 *
 * 修复策略：
 *  1. **绝对时间轴**：`nextDeadline += frameMs`，`wait = deadline - now`；
 *     `wait > 0` 才睡，否则**立即补发且不追睡**（不累积欠账、不雪崩连发）；
 *  2. **重同步**：落后超过 [RESYNC_FRAMES] 帧（切后台 / GC 卡顿 / 系统挂起）
 *     时把时间轴直接拉回 `now`，避免一次性补发十几帧把 PC 缓冲灌爆；
 *  3. 时钟与 sleep 注入为函数 → 单测可用假时钟精确断言。
 *
 * 只调节奏，不碰协议字段（`seq` / `ts` 的生成逻辑完全不变）。
 */
internal class FramePacer(
    private val frameMs: Long,
    private val now: () -> Long = { SystemClock.elapsedRealtime() },
    private val sleep: (Long) -> Unit = { ms -> if (ms > 0) SystemClock.sleep(ms) }
) {
    init {
        require(frameMs > 0L) { "frameMs 必须为正数（实际 $frameMs）" }
    }

    /** 落后超过该毫秒数即重同步时间轴。 */
    private val resyncThresholdMs: Long = frameMs * RESYNC_FRAMES

    private var started: Boolean = false
    private var nextDeadlineMs: Long = 0L

    /** 已发出的帧数（诊断用）。 */
    var frames: Long = 0L
        private set

    /** 发生重同步的次数（诊断用）。 */
    var resyncs: Long = 0L
        private set

    /**
     * 等到本帧截止时刻，然后把时间轴推进一帧。
     *
     * @return 本帧实际睡眠的毫秒数（`0` = 已落后、立即补发，不追睡）。
     */
    fun awaitNextFrame(): Long {
        val current = now()
        if (!started) {
            // 首帧立刻产出（不预睡），时间轴从"现在 + 一帧"起算
            started = true
            nextDeadlineMs = current + frameMs
            frames++
            return 0L
        }

        val wait = nextDeadlineMs - current
        if (wait > 0L) {
            sleep(wait)
        }

        val after = now()
        nextDeadlineMs += frameMs
        if (after - nextDeadlineMs > resyncThresholdMs) {
            // 长时间落后：时间轴重同步到"当前"，不追补历史欠账
            nextDeadlineMs = after + frameMs
            resyncs++
        }
        frames++
        return wait.coerceAtLeast(0L)
    }

    private companion object {
        /** 落后帧数阈值：超过 3 帧即重同步（3 × 20ms = 60ms）。 */
        const val RESYNC_FRAMES: Long = 3L
    }
}

/**
 * 调试音合成器（440Hz 正弦，R-22）。
 *
 * **相位跨帧连续**：相位累加器在实例上、不按帧重置，因此帧边界处不会出现
 * 跳变——相邻样本差不超过一个采样步长（单测 proof：见 ToneGeneratorTest
 * 「帧边界无跳变 + 第 k 个样本等于解析式」）。
 *
 * 与旧实现的差别只在"可以被单测直接调用"：波形公式与幅度完全一致
 * （`sin(phase) * amplitude * 32767`，`phase += 2π·f/sr`，超 2π 回卷）。
 */
internal class ToneGenerator(
    private val sampleRate: Int,
    private val frequencyHz: Double = 440.0,
    private val amplitude: Double = 0.3
) {
    init {
        require(sampleRate > 0) { "sampleRate 必须为正数（实际 $sampleRate）" }
    }

    /** 每个样本的相位增量（rad）。 */
    private val increment: Double = 2.0 * PI * frequencyHz / sampleRate

    private var phase: Double = 0.0

    /** 已生成的样本总数（= 当前相位对应的全局样本序号，供单测断言）。 */
    var generatedSamples: Long = 0L
        private set

    /**
     * 生成 [count] 个样本写入 [out]（从 [offset] 开始）。
     *
     * @return 实际写入的样本数（受 [out] 容量限制）。
     */
    fun fill(out: ShortArray, count: Int, offset: Int = 0): Int {
        val n = count.coerceAtMost(out.size - offset)
        var i = 0
        while (i < n) {
            out[offset + i] = (sin(phase) * amplitude * 32767.0).toInt().toShort()
            phase += increment
            if (phase > 2.0 * PI) phase -= 2.0 * PI
            generatedSamples++
            i++
        }
        return n
    }
}
