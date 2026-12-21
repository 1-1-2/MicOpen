package com.miclink.open

/**
 * 推流音量滑杆的键盘步进：方向键一档（±1），PageUp/PageDown 两档（±2），夹在 0..9。
 * 纯 JVM 规则，界面与单元测试共用。
 */
fun stepVolume(current: Int, delta: Int): Int = (current + delta).coerceIn(0, 9)

/**
 * 04 发射态（纯展示派生，不保存任何连接事实）。
 *
 * 输入是服务真实状态、停止/调整/核对标记、推流音量与发送静音、采集电平；
 * 输出是这一屏的接力句、四站进度、两条同尺电平、音量读数与主操作文案。
 * 界面只绘制这里给出的内容，不自己判断「已连接是不是等于有声」。
 */
enum class TransmitPhase {
    STARTING,
    WAITING,
    CONNECTED,
    SENDING,
    ADJUSTING,
    STOPPING,
    ERROR,
    CHECKING
}

enum class TransmitRailState { DONE, CURRENT, PENDING }

data class TransmitRailNode(
    val label: String,
    val state: TransmitRailState
)

/** 「轮到谁」小签：label 是手机 / 电脑 / 接下来；neutral 表示不催促任何一端。 */
data class TransmitTurn(
    val label: String,
    val neutral: Boolean
)

data class TransmitMeter(
    val title: String,
    val tag: String,
    /** 一位小数的 dBFS 读数，或「—」（无信号 / 静音 / 0 档 / 未开始）。 */
    val valueText: String,
    val unit: String,
    /** 读数旁的标记：无信号 / 已静音 / 0 档 / 削波；没有则为 null。 */
    val flag: String?,
    val foot: String,
    val fill: Float,
    val peak: Float?,
    val accessibleText: String
)

data class TransmitVolume(
    val value: Int,
    val label: String,
    val enabled: Boolean
)

data class TransmitMute(
    val muted: Boolean,
    val stateText: String,
    val enabled: Boolean
)

/**
 * 无线直连等待电脑时的交接卡（纯展示派生）。
 *
 * [passphrase] 为 null 表示系统没有交出口令：界面必须用 [missing] 说明事实、给出
 * 去系统设置查找的指引和「再读取一次」入口，绝不显示空口令或编造值。
 */
data class DirectHandoff(
    val intro: String,
    val groupName: String,
    val passphrase: String?,
    /** 口令可用时的复制入口文案（复制组名与口令）；缺失时为 null。 */
    val copyLabel: String?,
    /** 口令可用时的说明（这次建组生成，停止后失效）。 */
    val passphraseFoot: String?,
    /** 仅口令缺失时给出的事实、系统设置指引与再读取入口。 */
    val missing: DirectPassphraseMissing?,
    /** 建组后的真实频段提示；非空时显示在交接卡上。 */
    val bandHint: String,
    val footNote: String
)

data class DirectPassphraseMissing(
    val fact: String,
    val guidance: String,
    val rereadLabel: String
)

data class TransmitInput(
    /** 服务状态字符串（[MicCaptureService.STATE_*]）；空闲 / 已停止不显示发射态。 */
    val state: String = MicCaptureService.STATE_IDLE,
    val detail: String = "",
    val mode: ConnectionMode? = null,
    val debugTone: Boolean = false,
    /** 用户已确认停止，等服务回报结束。 */
    val stopping: Boolean = false,
    /** 运行中采集设置正在重建（约 1.5 秒），表归零且不再说「正在发送」。 */
    val adjusting: Boolean = false,
    /** 从后台返回、等待服务重新回报当前真实状态。 */
    val revalidating: Boolean = false,
    val errorMessage: String? = null,
    val volume: Int = AudioScale.VOLUME_UNITY,
    val sendMuted: Boolean = false,
    val rmsDb: Float = LevelMeter.SILENCE_DB,
    val peakDb: Float = LevelMeter.SILENCE_DB,
    val sessionStartElapsedMs: Long = 0L,
    val nowElapsedMs: Long = 0L,
    val listeningAddress: String = "",
    val controlPortText: String = "",
    /** 手机建组后系统交出的组名 / 口令（无组时为 null；口令为 null 表示系统未提供）。 */
    val directGroup: DirectGroupCredential? = null
)

data class TransmitScreen(
    val phase: TransmitPhase,
    val eyebrowState: String,
    val eyebrowMeta: String?,
    val timerText: String?,
    val title: String,
    val turn: TransmitTurn,
    val nextText: String,
    /** 是否绘制进度轨 / 交接信息 / 两条表 / 音量控制。 */
    val showMainBody: Boolean,
    val rail: List<TransmitRailNode>,
    val collect: TransmitMeter,
    val send: TransmitMeter,
    val volume: TransmitVolume,
    val mute: TransmitMute,
    val primaryLabel: String,
    val primaryEnabled: Boolean,
    /** 主按钮是「停止采集」语义（浅色底 → 深色停止样式）。 */
    val primaryStops: Boolean,
    val dockNote: String?,
    val errorFact: String?,
    /** 错误屏的「可能原因」：来自 [Troubleshooting] 的分类，不显示原始码。 */
    val errorCauses: String?,
    /** 错误屏提供「回到准备，不重新开始」。 */
    val showReturnToPrepare: Boolean,
    /** 仅 Wi-Fi 等待电脑时：展示电脑要填的本机地址与端口。 */
    val wifiAddress: String?,
    val wifiPort: String?,
    /** 仅无线直连等待电脑、且系统已给组名时：手机建组的组名 / 口令交接卡。 */
    val directHandoff: DirectHandoff?
)

object Transmit {

    /** 四站的固定顺序与文案。 */
    val RAIL_LABELS: List<String> = listOf("启动", "等电脑", "已连上", "有声")

    /** 服务正在一次采集会话中（含已连上但媒体未到、推流中）。 */
    fun isLiveState(state: String): Boolean =
        state == MicCaptureService.STATE_STARTING ||
            state == MicCaptureService.STATE_LISTENING ||
            state == MicCaptureService.STATE_CONNECTED ||
            state == MicCaptureService.STATE_STREAMING

    /** 是否允许发起停止确认：只有真实在进行的会话可以停止（错误 / 停止中 / 空闲不可）。 */
    fun canRequestStop(state: String, stopping: Boolean): Boolean =
        !stopping && isLiveState(state)

    /**
     * 当前展示屏；返回 null 表示应显示准备态（空闲 / 已停止）。
     */
    fun screen(input: TransmitInput): TransmitScreen? {
        val phase = resolvePhase(input) ?: return null
        val mode = input.mode
        val debugTone = input.debugTone
        val volume = input.volume.coerceIn(AudioScale.VOLUME_MIN, AudioScale.VOLUME_MAX)

        val rail = buildRail(phase)
        val showMainBody = phase == TransmitPhase.STARTING ||
            phase == TransmitPhase.WAITING ||
            phase == TransmitPhase.CONNECTED ||
            phase == TransmitPhase.SENDING ||
            phase == TransmitPhase.ADJUSTING
        val controlsEnabled = phase != TransmitPhase.STOPPING &&
            phase != TransmitPhase.ERROR &&
            phase != TransmitPhase.CHECKING
        val collect = collectMeter(input, phase)
        val send = sendMeter(input, phase, volume)
        // 错误屏只展示分类后的事实 / 可能原因 / 下一步；原始错误码与技术细节
        // 留给「排查」（见 Troubleshooting）——主界面绝不直接显示服务原文。
        val errorStory = if (phase == TransmitPhase.ERROR) {
            Troubleshooting.classify(input.errorMessage)
        } else {
            null
        }
        val wifi = wifiHandoff(input, phase)
        val direct = directHandoff(input, phase)
        val elapsedText = if (
            (phase == TransmitPhase.SENDING || phase == TransmitPhase.ADJUSTING) &&
            input.sessionStartElapsedMs > 0L
        ) {
            formatDuration(input.sessionStartElapsedMs, input.nowElapsedMs)
        } else {
            null
        }
        val timerText = elapsedText?.let { if (debugTone) "调试音 · $it" else it }

        return TransmitScreen(
            phase = phase,
            eyebrowState = eyebrowState(phase),
            eyebrowMeta = eyebrowMeta(mode, debugTone),
            timerText = timerText,
            title = errorStory?.title ?: relayTitle(phase, mode, debugTone, volume, input.sendMuted),
            turn = turn(phase, input.sendMuted, volume),
            nextText = errorStory?.next ?: relayNext(phase, mode, debugTone, volume, input.sendMuted, input.directGroup),
            showMainBody = showMainBody,
            rail = rail,
            collect = collect,
            send = send,
            volume = TransmitVolume(value = volume, label = AudioScale.volumeLabel(volume), enabled = controlsEnabled),
            mute = TransmitMute(
                muted = input.sendMuted,
                stateText = if (input.sendMuted) "已开启 · 只停发送" else "未开启",
                enabled = controlsEnabled
            ),
            primaryLabel = primaryLabel(phase),
            primaryEnabled = primaryEnabled(phase),
            primaryStops = phase != TransmitPhase.ERROR && phase != TransmitPhase.CHECKING,
            dockNote = dockNote(phase, mode, debugTone, elapsedText),
            errorFact = errorStory?.fact,
            errorCauses = errorStory?.causes,
            showReturnToPrepare = phase == TransmitPhase.ERROR,
            wifiAddress = wifi?.first,
            wifiPort = wifi?.second,
            directHandoff = direct
        )
    }

    // ------------------------------------------------------------------
    // 主状态
    // ------------------------------------------------------------------

    private fun resolvePhase(input: TransmitInput): TransmitPhase? {
        if (input.stopping) return TransmitPhase.STOPPING
        if (input.revalidating && isLiveState(input.state)) return TransmitPhase.CHECKING
        return when (input.state) {
            MicCaptureService.STATE_STARTING -> TransmitPhase.STARTING
            MicCaptureService.STATE_LISTENING -> TransmitPhase.WAITING
            MicCaptureService.STATE_CONNECTED -> TransmitPhase.CONNECTED
            MicCaptureService.STATE_STREAMING ->
                if (input.adjusting) TransmitPhase.ADJUSTING else TransmitPhase.SENDING
            MicCaptureService.STATE_ERROR -> TransmitPhase.ERROR
            else -> null
        }
    }

    private fun eyebrowState(phase: TransmitPhase): String = when (phase) {
        TransmitPhase.STARTING -> "正在开始"
        TransmitPhase.WAITING -> "等待电脑"
        TransmitPhase.CONNECTED -> "电脑已连上"
        TransmitPhase.SENDING -> "正在发送"
        TransmitPhase.ADJUSTING -> "正在调整"
        TransmitPhase.STOPPING -> "正在停止"
        TransmitPhase.ERROR -> "没能继续"
        TransmitPhase.CHECKING -> "正在确认"
    }

    private fun eyebrowMeta(mode: ConnectionMode?, debugTone: Boolean): String? {
        val parts = buildList {
            if (mode != null) add(mode.title)
            if (debugTone) add("调试音")
        }
        return parts.takeIf { it.isNotEmpty() }?.joinToString(" · ")
    }

    private fun relayTitle(
        phase: TransmitPhase,
        mode: ConnectionMode?,
        debugTone: Boolean,
        volume: Int,
        sendMuted: Boolean
    ): String = when (phase) {
        TransmitPhase.STARTING -> when {
            mode == ConnectionMode.DIRECT -> "正在建立无线直连组…"
            debugTone -> "正在准备测试音…"
            else -> "正在准备采集…"
        }
        TransmitPhase.WAITING -> "手机在等电脑。"
        TransmitPhase.CONNECTED -> "电脑连上了，还没听到声音。"
        TransmitPhase.SENDING -> when {
            sendMuted -> "发送已静音，采集还在继续。"
            volume <= 0 -> "推流音量是 0，电脑听不到。"
            else -> "声音正在送过去。"
        }
        TransmitPhase.ADJUSTING -> "正在调整采集…"
        TransmitPhase.STOPPING -> "正在停止采集…"
        TransmitPhase.ERROR -> "采集没能继续。"
        TransmitPhase.CHECKING -> "正在确认采集状态…"
    }

    private fun turn(phase: TransmitPhase, sendMuted: Boolean, volume: Int): TransmitTurn = when (phase) {
        TransmitPhase.STARTING, TransmitPhase.ADJUSTING, TransmitPhase.STOPPING, TransmitPhase.CHECKING ->
            TransmitTurn("手机", neutral = true)
        TransmitPhase.WAITING, TransmitPhase.CONNECTED -> TransmitTurn("电脑", neutral = false)
        TransmitPhase.SENDING -> when {
            sendMuted -> TransmitTurn("手机", neutral = true)
            volume <= 0 -> TransmitTurn("手机", neutral = true)
            else -> TransmitTurn("电脑", neutral = false)
        }
        TransmitPhase.ERROR -> TransmitTurn("接下来", neutral = false)
    }

    private fun relayNext(
        phase: TransmitPhase,
        mode: ConnectionMode?,
        debugTone: Boolean,
        volume: Int,
        sendMuted: Boolean,
        directGroup: DirectGroupCredential?
    ): String = when (phase) {
        TransmitPhase.STARTING -> when (mode) {
            ConnectionMode.DIRECT -> "正在建立无线直连组，通常只要几秒。"
            ConnectionMode.BLUETOOTH -> "正在准备蓝牙连接，稍后到电脑上选择这台手机。"
            ConnectionMode.USB -> "正在准备采集，电脑随后会自动找到这台手机。"
            ConnectionMode.WIFI -> if (debugTone) {
                "正在准备 440 Hz 测试音，不打开麦克风。"
            } else {
                "正在打开控制端口，准备等待电脑，通常一两秒。"
            }
            null -> "正在准备采集，通常一两秒。"
        }
        TransmitPhase.WAITING -> when (mode) {
            ConnectionMode.WIFI -> "在电脑的 MicLink 里选「Wi-Fi」，填入下面的本机地址和端口。"
            ConnectionMode.DIRECT -> when {
                directGroup == null ->
                    "正在向系统读取组名和口令；拿到后，在电脑的 MicLink 里选「无线直连」加入。"
                directGroup.passphrase.isNullOrBlank() ->
                    "在电脑的 MicLink 里选「无线直连」，填下面的组名；口令按下面说明到系统设置里查看。"
                else ->
                    "在电脑的 MicLink 里选「无线直连」，用手机建组的组名和口令加入。"
            }
            ConnectionMode.BLUETOOTH -> "在电脑的 MicLink 里选「蓝牙」，再选择这台手机。"
            ConnectionMode.USB -> "MicLink 会自动找到这台手机。没有出现时，确认电脑装了 ADB，手机上允许了 USB 调试。"
            null -> "在电脑的 MicLink 里选择当前连接方式并加入。"
        }
        TransmitPhase.CONNECTED ->
            "控制连接已经好了，但还没开始接收声音。电脑开始接收后，手机才会打开麦克风并发送。"
        TransmitPhase.SENDING -> when {
            sendMuted -> "取消下面的「发送静音」，声音就会接着送出去。采集和连接一直没停。"
            volume <= 0 -> "把下面的「推流音量」调到 1 档以上，电脑才收得到。采集一直在继续。"
            debugTone -> "确认能收到 440 Hz 测试音；收到，就说明这条路是通的。"
            else -> "把会议或录音软件的麦克风选成「WO Mic 虚拟麦克风」。听到你的声音，就算成了。"
        }
        TransmitPhase.ADJUSTING -> "改设置会让声音停一小会儿；完成后自动回到刚才的状态。这期间电脑听不到声音。"
        TransmitPhase.STOPPING -> "正在结束采集和等待，马上回到准备。"
        TransmitPhase.ERROR -> "手机不能单独恢复这次采集。处理后点「重新开始采集」，或回到准备。"
        TransmitPhase.CHECKING -> "正在向采集服务核对这次会话的真实状态。"
    }

    // ------------------------------------------------------------------
    // 四站进度
    // ------------------------------------------------------------------

    private fun buildRail(phase: TransmitPhase): List<TransmitRailNode> {
        val index = when (phase) {
            TransmitPhase.STARTING -> 0
            TransmitPhase.WAITING -> 1
            TransmitPhase.CONNECTED -> 2
            TransmitPhase.SENDING, TransmitPhase.ADJUSTING -> 3
            TransmitPhase.STOPPING, TransmitPhase.ERROR, TransmitPhase.CHECKING -> return emptyList()
        }
        return RAIL_LABELS.mapIndexed { i, label ->
            val state = when {
                i < index -> TransmitRailState.DONE
                i == index -> TransmitRailState.CURRENT
                else -> TransmitRailState.PENDING
            }
            TransmitRailNode(label, state)
        }
    }

    // ------------------------------------------------------------------
    // 两条同尺电平
    // ------------------------------------------------------------------

    private fun collectMeter(input: TransmitInput, phase: TransmitPhase): TransmitMeter {
        val title = "采集"
        val tag = "主表"
        val unit = "dBFS"
        val rms = input.rmsDb.toDouble()
        val peak = input.peakDb.toDouble()
        return when (phase) {
            TransmitPhase.SENDING -> {
                if (!AudioScale.hasSignal(rms)) {
                    TransmitMeter(
                        title = title, tag = tag, valueText = "—", unit = unit,
                        flag = "无信号", foot = "正在采集", fill = 0f, peak = null,
                        accessibleText = meterText(title, tag, "—", unit, "无信号", "正在采集")
                    )
                } else {
                    val peakFraction = if (AudioScale.hasSignal(peak)) {
                        AudioScale.meterFraction(peak)
                    } else {
                        null
                    }
                    val value = AudioScale.formatDb(rms)
                    TransmitMeter(
                        title = title, tag = tag, valueText = value, unit = unit,
                        flag = null, foot = "正在采集",
                        fill = AudioScale.meterFraction(rms),
                        peak = peakFraction,
                        accessibleText = meterText(title, tag, value, unit, null, "正在采集")
                    )
                }
            }
            TransmitPhase.ADJUSTING -> TransmitMeter(
                title = title, tag = tag, valueText = "—", unit = unit,
                flag = "无信号", foot = "调整中 · 暂时停止采集", fill = 0f, peak = null,
                accessibleText = meterText(title, tag, "—", unit, "无信号", "调整中 · 暂时停止采集")
            )
            TransmitPhase.WAITING, TransmitPhase.CONNECTED -> {
                val foot = if (phase == TransmitPhase.WAITING) {
                    "电脑加入并开始接收后才会打开麦克风"
                } else {
                    "等电脑开始接收后才会打开麦克风"
                }
                TransmitMeter(
                    title = title, tag = tag, valueText = "—", unit = unit,
                    flag = null, foot = foot, fill = 0f, peak = null,
                    accessibleText = meterText(title, tag, "—", unit, null, foot)
                )
            }
            TransmitPhase.STARTING -> TransmitMeter(
                title = title, tag = tag, valueText = "—", unit = unit,
                flag = null, foot = "等待启动", fill = 0f, peak = null,
                accessibleText = meterText(title, tag, "—", unit, null, "等待启动")
            )
            else -> TransmitMeter(
                title = title, tag = tag, valueText = "—", unit = unit,
                flag = null, foot = "等待开始采集", fill = 0f, peak = null,
                accessibleText = meterText(title, tag, "—", unit, null, "等待开始采集")
            )
        }
    }

    private fun sendMeter(input: TransmitInput, phase: TransmitPhase, volume: Int): TransmitMeter {
        val title = "发送"
        val tag = "推流后"
        val unit = "dBFS"
        val muted = input.sendMuted
        val rms = input.rmsDb.toDouble()
        val peak = input.peakDb.toDouble()
        val preset = presetSendFoot(volume, muted)
        return when (phase) {
            TransmitPhase.SENDING -> when {
                muted -> TransmitMeter(
                    title = title, tag = tag, valueText = "—", unit = unit,
                    flag = "已静音", foot = "发送静音 · 采集照常", fill = 0f, peak = null,
                    accessibleText = meterText(title, tag, "—", unit, "已静音", "发送静音 · 采集照常")
                )
                volume <= 0 -> TransmitMeter(
                    title = title, tag = tag, valueText = "—", unit = unit,
                    flag = "0 档", foot = "推流音量 0 档 · 没有送出声音", fill = 0f, peak = null,
                    accessibleText = meterText(title, tag, "—", unit, "0 档", "推流音量 0 档 · 没有送出声音")
                )
                else -> {
                    val send = AudioScale.sendDb(rms, volume, false) ?: Double.NEGATIVE_INFINITY
                    if (!AudioScale.hasSignal(rms) || !AudioScale.hasSignal(send)) {
                        TransmitMeter(
                            title = title, tag = tag, valueText = "—", unit = unit,
                            flag = "无信号", foot = "正在送往电脑", fill = 0f, peak = null,
                            accessibleText = meterText(title, tag, "—", unit, "无信号", "正在送往电脑")
                        )
                    } else {
                        val clipping = AudioScale.isClipping(rms, volume, false)
                        val value = AudioScale.formatDb(send)
                        val foot = if (clipping) "正在送往电脑 · 声音偏大，已经削波" else "正在送往电脑"
                        val gain = AudioScale.volumeGainDb(volume) ?: 0.0
                        val peakFraction = if (AudioScale.hasSignal(peak)) {
                            AudioScale.meterFraction((peak + gain).coerceAtMost(AudioScale.CEILING_DB))
                        } else {
                            null
                        }
                        TransmitMeter(
                            title = title, tag = tag, valueText = value, unit = unit,
                            flag = if (clipping) "削波" else null,
                            foot = foot,
                            fill = AudioScale.meterFraction(send),
                            peak = peakFraction,
                            accessibleText = meterText(
                                title, tag, value, unit,
                                if (clipping) "削波" else null, foot
                            )
                        )
                    }
                }
            }
            TransmitPhase.ADJUSTING -> TransmitMeter(
                title = title, tag = tag, valueText = "—", unit = unit,
                flag = null, foot = "调整中 · 暂停发送", fill = 0f, peak = null,
                accessibleText = meterText(title, tag, "—", unit, null, "调整中 · 暂停发送")
            )
            TransmitPhase.WAITING, TransmitPhase.CONNECTED, TransmitPhase.STARTING -> {
                val foot = preset ?: when (phase) {
                    TransmitPhase.WAITING -> "电脑连上后才开始发送"
                    TransmitPhase.CONNECTED -> "电脑开始接收后才开始发送"
                    else -> "等待启动"
                }
                TransmitMeter(
                    title = title, tag = tag, valueText = "—", unit = unit,
                    flag = null, foot = foot, fill = 0f, peak = null,
                    accessibleText = meterText(title, tag, "—", unit, null, foot)
                )
            }
            else -> TransmitMeter(
                title = title, tag = tag, valueText = "—", unit = unit,
                flag = null, foot = "等待开始发送", fill = 0f, peak = null,
                accessibleText = meterText(title, tag, "—", unit, null, "等待开始发送")
            )
        }
    }

    /** 等待 / 尚未开始发送时的预置提示：等待时设的音量与静音会在发送开始时生效。 */
    private fun presetSendFoot(volume: Int, muted: Boolean): String? = when {
        muted -> "已预置发送静音 · 电脑开始接收后生效"
        volume <= 0 -> "已预置 0 档 · 电脑开始接收后仍听不到"
        else -> null
    }

    private fun meterText(
        title: String,
        tag: String,
        value: String,
        unit: String,
        flag: String?,
        foot: String
    ): String {
        val reading = if (value == "—") "无读数" else "$value $unit"
        val flagPart = if (flag != null) "，$flag" else ""
        return "$title$tag，$reading$flagPart，$foot"
    }

    // ------------------------------------------------------------------
    // 主操作 / 提示
    // ------------------------------------------------------------------

    private fun primaryLabel(phase: TransmitPhase): String = when (phase) {
        TransmitPhase.STOPPING -> "正在停止…"
        TransmitPhase.ERROR -> "重新开始采集"
        TransmitPhase.CHECKING -> "正在确认…"
        else -> "停止采集"
    }

    private fun primaryEnabled(phase: TransmitPhase): Boolean =
        phase != TransmitPhase.STOPPING && phase != TransmitPhase.CHECKING

    private fun dockNote(
        phase: TransmitPhase,
        mode: ConnectionMode?,
        debugTone: Boolean,
        elapsedText: String?
    ): String? {
        val method = buildString {
            append(mode?.title ?: "当前方式")
            if (debugTone) append(" · 调试音")
        }
        val debugNote = if (debugTone) " · 不打开麦克风、不经过系统效果" else ""
        return when (phase) {
            TransmitPhase.STOPPING -> "正在结束采集和等待。"
            TransmitPhase.ERROR -> "处理后重新开始；也可以回到准备。"
            TransmitPhase.CHECKING -> "正在核对采集服务，请稍候。"
            else -> if (elapsedText != null) {
                "已运行 $elapsedText · $method$debugNote"
            } else {
                "本次会话 · $method$debugNote"
            }
        }
    }

    // ------------------------------------------------------------------
    // Wi-Fi 等待交接
    // ------------------------------------------------------------------

    private fun wifiHandoff(input: TransmitInput, phase: TransmitPhase): Pair<String, String>? {
        if (phase != TransmitPhase.WAITING || input.mode != ConnectionMode.WIFI) return null
        val raw = input.listeningAddress.trim()
        val host = when {
            raw.isBlank() -> "—"
            raw.contains(':') -> raw.substringBeforeLast(':')
            else -> raw
        }
        val port = when {
            raw.contains(':') -> raw.substringAfterLast(':').ifBlank {
                input.controlPortText.ifBlank { "—" }
            }
            input.controlPortText.isNotBlank() -> input.controlPortText
            else -> "—"
        }
        return host to port
    }

    // ------------------------------------------------------------------
    // 无线直连等待交接：组名 / 口令（缺失时如实说明，不伪造）
    // ------------------------------------------------------------------

    private fun directHandoff(input: TransmitInput, phase: TransmitPhase): DirectHandoff? {
        if (phase != TransmitPhase.WAITING || input.mode != ConnectionMode.DIRECT) return null
        val group = input.directGroup ?: return null
        val name = group.networkName.takeIf { it.isNotBlank() } ?: return null
        val pass = group.passphrase?.takeIf { it.isNotBlank() }
        val intro = "手机已建组。在电脑的 MicLink 里选「无线直连」：点「WPS 配对」并在手机上确认；也可以用下面的组名与口令加入："
        val footNote = "WPS 配对不需要口令；口令加入仍可用，需在 MicLink 里选用无线网卡并手动填写。"
        return if (pass != null) {
            DirectHandoff(
                intro = intro,
                groupName = name,
                passphrase = pass,
                copyLabel = "复制组名与口令",
                passphraseFoot = "口令由这次建组生成，停止采集后失效。",
                missing = null,
                bandHint = group.bandHint,
                footNote = footNote
            )
        } else {
            DirectHandoff(
                intro = intro,
                groupName = name,
                passphrase = null,
                copyLabel = null,
                passphraseFoot = null,
                missing = DirectPassphraseMissing(
                    fact = "系统未提供口令",
                    guidance = "请到手机的 设置 › WLAN › 高级 › 无线直连 里查看这次建组的密码，再填到电脑上。",
                    rereadLabel = "再读取一次"
                ),
                bandHint = group.bandHint,
                footNote = footNote
            )
        }
    }

    /** 推流开始后的会话计时：mm:ss，超过一小时为 h:mm:ss。 */
    fun formatDuration(startElapsedMs: Long, nowElapsedMs: Long): String {
        val totalSeconds = ((nowElapsedMs - startElapsedMs) / 1000L).coerceAtLeast(0L)
        val hours = totalSeconds / 3600L
        val minutes = (totalSeconds % 3600L) / 60L
        val seconds = totalSeconds % 60L
        return if (hours > 0L) {
            "%d:%02d:%02d".format(hours, minutes, seconds)
        } else {
            "%02d:%02d".format(minutes, seconds)
        }
    }
}
