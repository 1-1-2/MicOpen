package com.miclink.open

import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.ServiceConnection
import android.net.ConnectivityManager
import android.net.NetworkCapabilities
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import com.miclink.open.AppLog as Log
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.activity.viewModels
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.material3.Surface
import androidx.compose.ui.Modifier
import androidx.core.content.ContextCompat
import com.miclink.open.theme.ThemeState
import com.miclink.open.theme.effective
import com.miclink.open.ui.navigation.AppNav
import com.miclink.open.ui.theme.WomicTheme

/**
 * MainActivity -- WO Mic 采集端 UI（Compose Material 3，抽屉导航）。
 *
 * 04 的辅助内容（采集设置 / 本次连接 / 外观 / 帮助与关于）收在底部抽屉里，
 * 入口在顶栏与页面底部；主界面保持准备 / 发射两态（[AppNav]）。
 *
 * 主题：由 [WomicTheme] 统一提供；04 的暖纸 / 夜墨 / 跟随系统经
 * [com.miclink.open.theme.ThemeState.effective] 解析，旧版的动态取色 / 8 套种子
 * 调色板 / AMOLED 纯黑保留在「更多配色」。设置经 [MainViewModel.themeState] 驱动，
 * 随状态重组即时生效；持久化在 ThemePrefs（经 [Prefs] 委托），重启后保持。
 *
 * 与服务的通信：绑定 [MicCaptureService] + [MicCaptureService.CaptureStatusListener]
 * 回调（主线程），状态汇入 [MainViewModel]；统计由 500ms 轮询补齐。
 *
 * 「停止」二次确认（C-05）：主页按钮与前台服务通知的「停止」都只置
 * [MainViewModel.stopConfirmPending]，由 AppNav 的统一 AlertDialog 确认后才
 * 真正 [onStopClicked]——通知侧经 [ACTION_CONFIRM_STOP] Intent 打开本
 * Activity 触发（见 [handleConfirmStopIntent]），两端共用同一条确认路径。
 */
class MainActivity : ComponentActivity() {

    companion object {
        private const val TAG = "MainActivity"
        private const val UI_REFRESH_INTERVAL_MS = 500L

        /** 通知「停止」动作的 Intent action（打开本 Activity 进入确认流程）。 */
        const val ACTION_CONFIRM_STOP = "com.miclink.open.action.CONFIRM_STOP"

        /** 确认停止的 Intent extra（[handleConfirmStopIntent] 识别用）。 */
        const val EXTRA_CONFIRM_STOP = "extra.confirm_stop"
    }

    private val vm: MainViewModel by viewModels()

    /** 系统准备条件的只读读取器（WLAN / 蓝牙 / USB 数据线与调试）。 */
    private val conditionsReader by lazy { PreparationConditionsReader(this) }

    /**
     * 按需权限申请（Activity Result API）：只在点击“开始采集”或拒绝提示里的
     * “重新授权”时发起，进入页面不预先申请。
     *
     * 回调里重新读取实际权限状态，不信任回调 Map（用户直接划掉对话框时部分
     * ROM 会回传空 Map）。点“开始采集”触发的申请在阻断项满足后继续启动；
     * 通知被拒不影响阻断判断；点“重新授权”只刷新状态，不擅自开始采集。
     */
    private val permissionLauncher = registerForActivityResult(
        ActivityResultContracts.RequestMultiplePermissions()
    ) {
        val pending = vm.consumePendingPermissionRequest()
        val granted = Permissions.granted(this)
        refreshEnvironment(granted)
        vm.onPermissionResult(pending?.permissions.orEmpty(), granted)
        if (pending?.startAfterGrant != true) return@registerForActivityResult

        val config = vm.readConfig()
        if (config == null) {
            vm.onError(getString(R.string.error_invalid_port))
            return@registerForActivityResult
        }
        when (val decision = Preparation.decide(vm.uiState.preparationInput(Build.VERSION.SDK_INT))) {
            is StartDecision.Ready -> {
                Prefs(this).save(config)
                startCaptureService()
            }
            is StartDecision.Blocked -> vm.onMessage("还不能开始：${decision.reason}")
            is StartDecision.NeedsPermissions -> Unit // 拒绝提示已就地显示，等待重新授权或改用调试音。
        }
    }

    private var service: MicCaptureService? = null
    private var bound = false
    private val mainHandler = Handler(Looper.getMainLooper())

    private val serviceConnection = object : ServiceConnection {
        override fun onServiceConnected(name: ComponentName?, binder: IBinder?) {
            val svc = (binder as? MicCaptureService.LocalBinder)?.getService()
            service = svc
            bound = svc != null
            svc?.let {
                // 重新绑定后的服务快照是权威事实（后台期间可能已停止或重建）。
                vm.onServiceBound(it.activeSessionToken(), it.currentState(), it.currentDetail())
                vm.onListeningAddress(it.listeningAddress())
                vm.pollStats(it)
                // 音量 / 发送静音一改即推给服务，不等 500ms 轮询；onStop 清空。
                vm.immediateVolumeSink = { value -> service?.updateVolume(value) }
                // 运行中切换调试音立即送达，避免等待轮询期间仍按旧来源采集。
                vm.immediateDebugToneSink = { value -> service?.updateDebugTone(value) }
                it.setStatusListener(statusListener)
            }
        }

        override fun onServiceDisconnected(name: ComponentName?) {
            service = null
            bound = false
            // 服务进程被杀 / 崩溃：不保留界面里的旧成功状态。
            vm.onServiceLost()
        }
    }

    private val statusListener = object : MicCaptureService.CaptureStatusListener {
        override fun onState(sessionToken: Long, state: String, detail: String) {
            vm.onServiceState(sessionToken, state, detail)
            service?.let {
                vm.onListeningAddress(it.listeningAddress())
                vm.pollStats(it)
            }
        }

        override fun onLevel(sessionToken: Long, rmsDb: Float, peakDb: Float) {
            vm.onLevel(sessionToken, rmsDb, peakDb)
        }

        override fun onError(sessionToken: Long, message: String) {
            vm.onServiceError(sessionToken, message)
        }

        override fun onMessage(sessionToken: Long, message: String) {
            vm.onServiceMessage(sessionToken, message)
        }
    }

    /** 定时刷新统计与监听地址。 */
    private val uiRefreshRunnable = object : Runnable {
        override fun run() {
            vm.pollStats(service)
            // 采集选项变更即时推送给运行中的服务（500ms 内生效，见
            // MicCaptureService.updateCaptureSettings：推流中会重建 AudioRecord）
            vm.pushCaptureSettings(service)
            // 音量档位 / 静音态即时推送（D-18：运行中可调，见 MicCaptureService.updateVolume）
            vm.pushVolume(service)
            // 传输方式实读（D-16 诚实性：真实网络类型，不写死「Wi-Fi」）
            vm.onTransportChanged(service?.activeTransport() ?: transportLabel(this@MainActivity))
            service?.let { vm.onListeningAddress(it.listeningAddress()) }
            mainHandler.postDelayed(this, UI_REFRESH_INTERVAL_MS)
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        Log.i(TAG, "MicLink ${BuildConfig.VERSION_NAME} (${BuildConfig.SOURCE_REV.take(12)}) · ${android.os.Build.MANUFACTURER} ${android.os.Build.MODEL} · Android ${android.os.Build.VERSION.RELEASE} (API ${android.os.Build.VERSION.SDK_INT})")

        // 启动自检（缺陷 D-11）：默认值必须与 build.gradle.kts 的 BuildConfig 一致、
        // 主题默认值与预置表自洽，否则直接崩在启动阶段，而不是静默丢设置。
        Prefs.verifyDefaults()
        val prefs = Prefs(this)
        vm.loadConfig(
            prefs = prefs,
            selection = TransportSelection.readRemembered(this),
            persistSelection = { TransportSelection.saveRemembered(this, it) },
            clearRemembered = { TransportSelection.clearRemembered(this) }
        )
        vm.loadTheme(prefs)
        // 「排查」复制走真实系统剪贴板：只有系统接受才反馈成功，被拒绝不假装复制。
        vm.clipboardWriter = ClipboardWriter { label, text -> copyPlainText(this, label, text) }
        refreshEnvironment()

        // 通知「停止」经本 Activity 打开（singleTop）：冷启动走 onCreate 的
        // intent，热启动走 onNewIntent；均只置确认标志，不直接停服务（C-05）。
        if (savedInstanceState == null) {
            handleConfirmStopIntent(intent)
        }

        setContent {
            val theme: ThemeState = vm.themeState
            val effective = theme.effective()
            WomicTheme(
                mode = effective.mode,
                palette = effective.palette,
                amoled = effective.amoled
            ) {
                Surface(modifier = Modifier.fillMaxSize()) {
                    AppNav(
                        vm = vm,
                        onStartClicked = { onStartClicked() },
                        onStopClicked = { onStopClicked() },
                        onReauthorizePermissions = { onReauthorizePermissions() },
                        onRefreshEnvironment = { refreshEnvironment() }
                    )
                }
            }
        }
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        // singleTop 复用：更新 Activity 持有的 intent，并走确认停止分支
        setIntent(intent)
        handleConfirmStopIntent(intent)
    }

    /** 识别通知「停止」Intent：置确认标志（弹窗由 AppNav 统一呈现）。 */
    private fun handleConfirmStopIntent(intent: Intent?) {
        if (intent?.getBooleanExtra(EXTRA_CONFIRM_STOP, false) == true) {
            vm.requestStopConfirmation()
        }
    }

    override fun onStart() {
        super.onStart()
        // 重新绑定前先标记正在核对：拿到服务权威状态前不展示旧的成功现场。
        vm.onServiceRebinding()
        bindService(
            Intent(this, MicCaptureService::class.java),
            serviceConnection,
            Context.BIND_AUTO_CREATE
        )
    }

    override fun onResume() {
        super.onResume()
        // 从系统设置页返回后重新读取条件/权限，让已处理的检查通过、拒绝提示消失。
        refreshEnvironment()
        mainHandler.post(uiRefreshRunnable)
    }

    override fun onPause() {
        mainHandler.removeCallbacks(uiRefreshRunnable)
        super.onPause()
    }

    override fun onStop() {
        vm.immediateVolumeSink = null
        vm.immediateDebugToneSink = null
        service?.setStatusListener(null)
        if (bound) {
            try {
                unbindService(serviceConnection)
            } catch (t: Throwable) {
                Log.w(TAG, "unbindService 失败：${t.message}")
            }
            bound = false
        }
        service = null
        super.onStop()
    }

    // 权限结果经 [permissionLauncher]（Activity Result API）回调，无需重写
    // onRequestPermissionsResult（activity 1.13 起该回调已废弃）。

    // ------------------------------------------------------------------
    // 动作
    // ------------------------------------------------------------------

    /** 实读系统条件与已授予权限，灌入主界面状态（不改任何系统设置）。 */
    private fun refreshEnvironment(granted: Set<String> = Permissions.granted(this)) {
        vm.onEnvironment(granted, conditionsReader.read())
    }

    /**
     * “开始采集”的唯一入口：先按当前选择/设置/系统条件决定。
     * 未选方式或条件缺失时明确说明还不能开始；需要权限时按需申请；就绪才启动服务。
     */
    private fun onStartClicked() {
        val config = vm.readConfig()
        if (config == null) {
            vm.onError(getString(R.string.error_invalid_port))
            return
        }
        // 每次点击都按当前真实系统状态重算（用户可能刚在快捷设置里改了开关）。
        refreshEnvironment()
        when (val decision = Preparation.decide(vm.uiState.preparationInput(Build.VERSION.SDK_INT))) {
            is StartDecision.Blocked -> vm.onMessage("还不能开始：${decision.reason}")
            is StartDecision.NeedsPermissions -> {
                val request = (decision.blocking + decision.optional).toSet()
                if (request.isEmpty()) return
                vm.onPermissionsRequested(request, startAfterGrant = true)
                permissionLauncher.launch(request.toTypedArray())
            }
            StartDecision.Ready -> {
                Prefs(this).save(config)
                startCaptureService()
            }
        }
    }

    /**
     * 拒绝提示里的“重新授权”：系统还愿意弹窗就再次申请；已被永久拒绝时打开
     * 本应用的系统设置页让用户允许。只刷新状态，不自动开始采集。
     */
    private fun onReauthorizePermissions() {
        val selection = vm.uiState.selection ?: return
        val granted = Permissions.granted(this)
        refreshEnvironment(granted)
        val plan = Permissions.plan(selection, vm.uiState.debugTone, Build.VERSION.SDK_INT)
        val missing = plan.missingAll(granted)
        if (missing.isEmpty()) return
        val canAskAgain = missing.any { shouldShowRequestPermissionRationale(it) }
        if (!canAskAgain && vm.uiState.deniedPermissions.any { it in missing }) {
            ConnectionSettings.openAppSettings(this)
            return
        }
        vm.onPermissionsRequested(missing.toSet(), startAfterGrant = false)
        permissionLauncher.launch(missing.toTypedArray())
    }

    private fun startCaptureService() {
        val config = vm.readConfig() ?: return
        val selection = vm.uiState.selection ?: return
        // 每次「开始采集」申请新的会话代次；界面先登记，服务回调都带这个代次。
        val sessionToken = MicCaptureService.allocateSessionToken()
        vm.onStartRequested(sessionToken)
        // 落盘用「静音前档位」（muted 是瞬态不持久化）；START Intent 带
        // 当前生效音量（静音中启动 = 0），避免"界面静音、服务却有声"的窗口。
        val intent = MicCaptureService.buildStartIntent(
            this,
            config.copy(volume = vm.effectiveVolume()),
            selection,
            sessionToken
        )
        try {
            ContextCompat.startForegroundService(this, intent)
        } catch (t: Throwable) {
            Log.e(TAG, "启动服务失败", t)
            vm.onStartFailed(sessionToken)
            vm.onError(getString(R.string.error_start_service, t.message ?: ""))
            return
        }
        if (!bound) {
            bindService(
                Intent(this, MicCaptureService::class.java),
                serviceConnection,
                Context.BIND_AUTO_CREATE
            )
        }
    }

    private fun onStopClicked() {
        // 确认后立即进入「正在停止…」；已过期的确认不再发停止 Intent。
        if (!vm.beginStopping()) return
        try {
            startService(MicCaptureService.buildStopIntent(this))
        } catch (t: Throwable) {
            Log.w(TAG, "停止服务失败：${t.message}")
            vm.onStopFailed()
        }
    }
}

/**
 * 当前网络传输方式（主页「传输方式」字段，D-16）。
 *
 * 诚实性：实读 [ConnectivityManager] 的活跃网络能力，不写死「Wi-Fi」；
 * 读不到（无权限/无活跃网络）时返回空串，由 UI 显示「—」。
 */
private fun transportLabel(context: Context): String {
    val unknown = ""
    val cm = context.getSystemService(Context.CONNECTIVITY_SERVICE) as? ConnectivityManager
        ?: return unknown
    return try {
        val network = cm.activeNetwork ?: return unknown
        val caps = cm.getNetworkCapabilities(network) ?: return unknown
        when {
            caps.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) ->
                context.getString(R.string.home_transport_wifi)
            caps.hasTransport(NetworkCapabilities.TRANSPORT_CELLULAR) ->
                context.getString(R.string.home_transport_cellular)
            caps.hasTransport(NetworkCapabilities.TRANSPORT_ETHERNET) ->
                context.getString(R.string.home_transport_ethernet)
            else -> unknown
        }
    } catch (t: Throwable) {
        Log.w("MainActivity", "读取网络传输方式失败：${t.message}")
        unknown
    }
}
