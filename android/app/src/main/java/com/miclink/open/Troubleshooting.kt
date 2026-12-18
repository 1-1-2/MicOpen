package com.miclink.open

/**
 * 04「排查」的错误分类与快照展示（纯 JVM，不保存任何连接 / 会话事实）。
 *
 * 输入是服务回报的原始错误文本；输出是主界面能直接使用的事实、可能原因与
 * 下一步。原始错误码、系统返回码和技术细节只保留在 [ErrorStory.code] /
 * [ErrorStory.technical] 里，由「排查」抽屉展示，主界面不直接显示。
 */
enum class ErrorKind(
    val code: String,
    val title: String,
    val fact: String,
    val causes: String,
    val next: String
) {
    LINK_LOST(
        code = "LINK_LOST",
        title = "和电脑的连接断了。",
        fact = "手机和电脑之间的连接中断了，这次采集没有继续。",
        causes = "电脑上的 MicLink 可能关掉了，电脑可能休眠或换了网络，手机也可能不在原来的网络里。",
        next = "确认电脑上的 MicLink 还开着、手机还在原来的网络里，再点「重新开始采集」。"
    ),
    MIC_BUSY(
        code = "AUDIO_DEVICE_BUSY",
        title = "麦克风被别的应用占用了。",
        fact = "麦克风被其他应用占用，这次采集没有启动，电脑收不到声音。",
        causes = "另一个应用可能正在录音或通话，系统也可能刚收回了麦克风，或者没有授予麦克风权限。",
        next = "关掉正在使用麦克风的另一个应用，或重新允许麦克风权限，再点「重新开始采集」；也可以先改用 440 Hz 调试音。"
    ),
    AUDIO_REBUILD_FAILED(
        code = "AUDIO_REBUILD_FAILED",
        title = "麦克风没能重新打开。",
        fact = "调整采集设置后，麦克风没有重新打开，发送已经停止。",
        causes = "所选的输入设备可能不被系统支持，或者刚被其他应用占用。",
        next = "到「采集设置」换回可用的输入设备，或关掉占用麦克风的应用，再点「重新开始采集」。"
    ),
    AUDIO_CONFIG(
        code = "AUDIO_CONFIG",
        title = "麦克风没能按这次的设置打开。",
        fact = "这次请求的采集参数没有得到系统支持，采集没有启动。",
        causes = "所选的输入设备、音源或采样率可能不被这台手机支持。",
        next = "到「采集设置」换一个输入设备或音源，再点「重新开始采集」；也可以先用调试音检查连接。"
    ),
    PORT_IN_USE(
        code = "PORT_IN_USE",
        title = "控制端口被占用了。",
        fact = "手机没能开始等待电脑，因为控制端口已经被别的程序占用。",
        causes = "另一个 MicLink 或别的应用可能正在使用这个端口。",
        next = "关掉占用端口的应用，或回到准备后在「采集设置」换一个空闲端口，再重新开始采集。"
    ),
    PORT_INVALID(
        code = "PORT_INVALID",
        title = "控制端口填写得不对。",
        fact = "控制端口须为 1–65535 的整数，还不能开始采集。",
        causes = "端口可能为空、不是数字，或者不在 1–65535 之间。",
        next = "到「采集设置」把控制端口改成 1–65535 之间的整数，再点「开始采集」。"
    ),
    PERMISSION_DENIED(
        code = "PERMISSION_DENIED",
        title = "缺少这次采集需要的权限。",
        fact = "系统还没有允许 MicLink 使用采集需要的权限，采集没有启动。",
        causes = "刚才可能拒绝了权限，或者系统设置里关掉了这项权限。",
        next = "回到准备后重新点「开始采集」，按提示允许权限；也可以改用调试音（不需要麦克风权限）。"
    ),
    BLUETOOTH_NOT_READY(
        code = "BLUETOOTH_NOT_READY",
        title = "蓝牙还没准备好。",
        fact = "蓝牙没有打开，或没有获得「附近的设备」权限，采集没有启动。",
        causes = "手机的蓝牙可能被关掉了，或者拒绝了「附近的设备」权限。",
        next = "回到准备，打开蓝牙并允许「附近的设备」权限，再重新开始采集。"
    ),
    START_FAILED(
        code = "START_FAILED",
        title = "采集没能启动。",
        fact = "系统没有让这次采集开始，电脑收不到声音。",
        causes = "手机可能暂时不允许前台服务，或者当前连接方式还没准备好。",
        next = "回到准备，按当前方式的检查把条件补齐，再重新开始采集。"
    ),
    SEND_FAILED(
        code = "SEND_FAILED",
        title = "声音没能送到电脑。",
        fact = "连续几次发送失败，这次采集已经停止。",
        causes = "电脑端可能没有在接收，地址或端口可能变了，或者手机的网络刚断开。",
        next = "确认电脑上的 MicLink 还在接收、手机和电脑还在同一个网络里，再重新开始采集。"
    ),
    CODEC_FAILED(
        code = "CODEC_INIT_FAILED",
        title = "音频编码没能准备好。",
        fact = "手机没能创建音频编码器，采集没有开始。",
        causes = "这台手机可能缺少可用的 Opus 编码库，或者安装包不完整。",
        next = "点「重新开始采集」再试一次；如果还是不行，把「排查」里的详情发给维护者。"
    ),
    PROTOCOL_NEGOTIATION(
        code = "PROTOCOL_NEGOTIATION",
        title = "电脑发来的音频设置不被支持。",
        fact = "手机和电脑没有谈成这次发送用的音频参数，采集没有开始。",
        causes = "电脑端可能选了手机不支持的采样率或媒体端口。",
        next = "在电脑的 MicLink 里换一个采样率或媒体端口，再重新开始采集。"
    ),
    DIRECT_FAILED(
        code = "DIRECT_FAILED",
        title = "手机没能建好无线直连组。",
        fact = "系统没有完成这次无线直连建组，采集没有开始。",
        causes = "手机的 Wi-Fi 或无线直连可能被关掉了，或者系统暂时没有分配地址。",
        next = "确认 Wi-Fi 已经打开、没有别的无线直连任务，再点「重新开始采集」；还是不行时，把「排查」里的详情发给维护者。"
    ),
    UNKNOWN(
        code = "UNKNOWN",
        title = "采集没能继续。",
        fact = "采集没有继续，具体原因暂时无法判断。",
        causes = "暂时无法判断具体原因。",
        next = "点「重新开始采集」再试一次；如果还是不行，把「排查」里的详情发给维护者。"
    )
}

/** 一条错误的人话解释 + 只给「排查」的原始码 / 技术细节。 */
data class ErrorStory(
    val kind: ErrorKind,
    /** 已遮盖敏感值、单行、有长度上限的原始错误文本（只在排查里显示）。 */
    val technical: String
) {
    val code: String get() = kind.code
    val title: String get() = kind.title
    val fact: String get() = kind.fact
    val causes: String get() = kind.causes
    val next: String get() = kind.next
}

/** 系统剪贴板写入接缝：只有系统接受这次写入才返回 true；拒绝 / 异常返回 false。 */
fun interface ClipboardWriter {
    fun write(label: String, text: String): Boolean
}

/** 复制当前快照后的可见反馈（成功或失败都如实显示）。 */
data class CopyFeedback(val success: Boolean, val message: String)

object Troubleshooting {

    private const val TECHNICAL_MAX = 512
    private const val MISSING_DETAIL = "采集服务没有回报具体错误。"

    /**
     * 把服务回报的原始错误文本归到用户能行动的一类。
     *
     * 分类只依据已经存在的错误文本；无法判断时就是 [ErrorKind.UNKNOWN]，
     * 不猜原因。原始文本只经 [SecretScrubber] 清洗后放进 [ErrorStory.technical]。
     */
    fun classify(message: String?): ErrorStory {
        val raw = message.orEmpty().trim()
        val kind = when {
            raw.isEmpty() -> ErrorKind.UNKNOWN
            anyOf(
                raw,
                "应用新采集选项",
                "重建 AudioRecord 失败",
                "AudioRecord 重建失败",
                "重建 AudioRecord 失败",
                "重新初始化 AudioRecord",
                "无法重新初始化",
                "更新采集选项时 AudioRecord"
            ) -> ErrorKind.AUDIO_REBUILD_FAILED
            anyOf(raw, "无法监听控制端口", "Address already in use", "EADDRINUSE", "BindException") ||
                (raw.contains("端口") && raw.contains("占用")) -> ErrorKind.PORT_IN_USE
            anyOf(raw, "控制端口非法", "控制端口须为", "控制端口要在", "端口非法：") ->
                ErrorKind.PORT_INVALID
            anyOf(
                raw,
                "被其他应用占用",
                "被别的应用占用",
                "麦克风被占用",
                "独占",
                "AUDIO_DEVICE_BUSY",
                "录音被系统回收",
                "ERROR_DEAD_OBJECT",
                "startRecording 失败",
                "录音未真正开始",
                "AudioRecord 初始化失败",
                "AudioRecord 连续"
            ) || Regex("连续\\s*\\d+\\s*次失效").containsMatchIn(raw) -> ErrorKind.MIC_BUSY
            anyOf(
                raw,
                "缺少权限",
                "权限被拒",
                "权限未授予",
                "未授予权限",
                "未授予 RECORD_AUDIO",
                "没有麦克风权限",
                "未获得权限"
            ) -> ErrorKind.PERMISSION_DENIED
            anyOf(
                raw,
                "发送失败",
                "UDP sender 为空",
                "UDP 打开失败",
                "音频流断开",
                "音频发送阻塞"
            ) -> ErrorKind.SEND_FAILED
            anyOf(
                raw,
                "控制链路",
                "连接中断",
                "连接断了",
                "连接断开",
                "客户端关闭",
                "客户端断开",
                "LINK_LOST",
                "control channel",
                "Broken pipe",
                "Connection reset",
                "心跳",
                "看门狗超时"
            ) || (raw.contains("电脑") && (raw.contains("没有回应") || raw.contains("未回应"))) ->
                ErrorKind.LINK_LOST
            anyOf(raw, "Opus", "编码器创建失败") -> ErrorKind.CODEC_FAILED
            anyOf(raw, "协商采样率非法", "协商媒体端口非法", "协议表") ->
                ErrorKind.PROTOCOL_NEGOTIATION
            anyOf(
                raw,
                "已建组",
                "直连组",
                "无线直连",
                "系统未接受连接请求",
                "未取得组接口",
                "未取得本机 IPv4"
            ) -> ErrorKind.DIRECT_FAILED
            anyOf(raw, "请先开启蓝牙", "蓝牙已关闭", "开启蓝牙", "蓝牙未打开") ->
                ErrorKind.BLUETOOTH_NOT_READY
            anyOf(
                raw,
                "AudioRecord 参数错误",
                "ERROR_BAD_VALUE",
                "ERROR_INVALID_OPERATION",
                "AudioRecord 状态错误",
                "AudioRecord 构建异常",
                "getMinBufferSize",
                "不支持",
                "平台返回采样率",
                "重建编码器失败",
                "无法读取 AudioRecord",
                "AudioRecord 采样率"
            ) -> ErrorKind.AUDIO_CONFIG
            anyOf(
                raw,
                "无法启动前台服务",
                "启动前台服务失败",
                "启动服务失败",
                "启动请求缺少连接选择",
                "启动请求",
                "音量非法"
            ) -> ErrorKind.START_FAILED
            else -> ErrorKind.UNKNOWN
        }
        return ErrorStory(kind = kind, technical = detail(raw))
    }

    private fun anyOf(raw: String, vararg patterns: String): Boolean =
        patterns.any { raw.contains(it, ignoreCase = true) }

    /** 错误详情同样清洗敏感值、压成单行并限长；只在「排查」里显示。 */
    private fun detail(raw: String): String {
        val safe = SecretScrubber.sanitize(raw)
            .replace('\r', ' ')
            .replace('\n', ' ')
            .trim()
        return safe.ifEmpty { MISSING_DETAIL }.take(TECHNICAL_MAX)
    }
}

/** 「排查」抽屉的纯输入：实时日志、是否暂停 / 冻结快照、当前错误原文与复制反馈。 */
data class TroubleshootingInput(
    val liveLog: EventLog.Snapshot,
    val paused: Boolean = false,
    val frozenLog: EventLog.Snapshot? = null,
    /** 当前错误原文（只给「本次问题」展示分类码与技术详情；主界面不显示）。 */
    val errorMessage: String? = null,
    val copyFeedback: CopyFeedback? = null
)

/** 「本次问题」的原始码与技术详情：只在「排查」里出现。 */
data class TroubleshootingErrorDetail(val code: String, val title: String, val technical: String)

data class TroubleshootingScreen(
    val title: String,
    val subtitle: String,
    val count: Int,
    val countText: String,
    /** 展示用日志行，最新在上；来自实时快照或暂停时的冻结快照。 */
    val lines: List<String>,
    val paused: Boolean,
    val pauseLabel: String,
    val pausedNote: String?,
    val copyLabel: String,
    val canCopy: Boolean,
    val clearLabel: String,
    val emptyText: String,
    val footerNote: String,
    val copyFeedback: CopyFeedback?,
    val errorDetail: TroubleshootingErrorDetail?
)

/**
 * 「排查」抽屉的纯展示派生（不保存任何状态）。
 *
 * 暂停时只读冻结快照；实时快照（后台记录）不参与展示。清空由状态容器执行，
 * 会同时清掉实时日志与冻结快照。原始错误码与技术细节只在这里的 [errorDetail]。
 */
object TroubleshootingSheet {
    private val EMPTY = EventLog.Snapshot(0, "", 0, 0)

    fun screen(input: TroubleshootingInput): TroubleshootingScreen {
        val shown = if (input.paused) input.frozenLog ?: EMPTY else input.liveLog
        val lines = shown.text.lines().filter { it.isNotBlank() }.asReversed()
        val error = input.errorMessage?.takeIf { it.isNotBlank() }?.let { Troubleshooting.classify(it) }
        return TroubleshootingScreen(
            title = "发生的事情，都在这里",
            subtitle = "主界面只留你能采取行动的部分；细节、原始字段和完整记录收在这里。",
            count = shown.count,
            countText = "${shown.count} 条 · 最新在上",
            lines = lines,
            paused = input.paused,
            pauseLabel = if (input.paused) "继续更新" else "暂停更新",
            pausedNote = if (input.paused) {
                "已暂停：这里和复制用的都是按下暂停时的 ${shown.count} 条记录；后台仍然继续记着新事件。"
            } else {
                null
            },
            copyLabel = "复制当前快照",
            canCopy = shown.count > 0,
            clearLabel = "清空",
            emptyText = "还没有记录。开始采集、切换方式、权限被拒或出错时，这里会记下来。",
            footerNote = "只保留最近的记录，仅本次运行期间有效。这里不含音频内容和口令；" +
                "原始错误码只在这一页出现。",
            copyFeedback = input.copyFeedback,
            errorDetail = error?.let {
                TroubleshootingErrorDetail(code = it.code, title = it.title, technical = it.technical)
            }
        )
    }
}
