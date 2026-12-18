package com.miclink.open

import com.miclink.open.theme.CalmAppearance

/**
 * 04 辅助抽屉的纯展示派生（不保存任何连接 / 会话事实）。
 *
 * 「本次连接」「外观」「帮助与关于」「更多」的可见文字与可用性都在这里从现有
 * 状态派生；界面只绘制，不自己猜，也不另存一套连接事实。
 */

/** 04 底部抽屉的种类（辅助入口，不是新页面）。 */
enum class AuxSheet {
    MORE,
    CONNECTION,
    APPEARANCE,
    TROUBLESHOOTING,
    HELP,
    CAPTURE_SETTINGS
}

/** 帮助里的主题锚点：从「找不到口令」进入时能回到相关帮助。 */
enum class HelpTopic { GENERAL, PASSPHRASE }

// ----------------------------------------------------------------------
// 外观
// ----------------------------------------------------------------------

/** 外观三选的一项。 */
data class AppearanceOption(
    val appearance: CalmAppearance,
    val title: String,
    val description: String
)

/** 04 外观：暖纸 / 夜墨 / 跟随系统（旧版配色 / 动态取色 / AMOLED 收在「更多配色」）。 */
object AppearanceContent {
    val options: List<AppearanceOption> = listOf(
        AppearanceOption(CalmAppearance.PAPER, "暖纸", "米白、墨字、一点点柿子色。默认。"),
        AppearanceOption(CalmAppearance.NIGHT, "夜墨", "深色纸面，晚上看不刺眼。"),
        AppearanceOption(CalmAppearance.SYSTEM, "跟随系统", "由手机的浅色 / 深色设置决定。")
    )

    const val note: String = "外观只影响颜色，立即生效，并会被记住。文字大小跟随系统设置。"
    const val legacyTitle: String = "更多配色（沿用旧版外观）"
    const val legacyHint: String = "动态取色、预置色板与 AMOLED 纯黑仍然可用。"
}

// ----------------------------------------------------------------------
// 本次连接
// ----------------------------------------------------------------------

data class ConnectionInfoRow(
    val label: String,
    val value: String,
    val mono: Boolean = false
)

data class ConnectionHelpBlock(
    val title: String,
    val body: String
)

data class ConnectionSheetScreen(
    val tag: String,
    val title: String,
    val subtitle: String,
    val rows: List<ConnectionInfoRow>,
    val helpBlocks: List<ConnectionHelpBlock>,
    val notes: List<String>,
    val copyLabel: String,
    /** 可复制的详情：绝不包含明文口令。 */
    val copyText: String,
    /** 仅无线直连口令未拿到时：重新向系统读取一次。 */
    val rereadLabel: String?,
    /** 仅无线直连口令缺失时：去「帮助与关于」的相关 FAQ。 */
    val helpLinkLabel: String?,
    val helpTopic: HelpTopic?
)

data class ConnectionSheetInput(
    /** 服务状态字符串（[MicCaptureService.STATE_*]）；空闲 / 已停止没有「本次连接」。 */
    val state: String = MicCaptureService.STATE_IDLE,
    val stopping: Boolean = false,
    val revalidating: Boolean = false,
    val adjusting: Boolean = false,
    val mode: ConnectionMode? = null,
    val debugTone: Boolean = false,
    val listeningAddress: String = "",
    val controlPortText: String = "",
    val negotiatedSampleRate: Int = 0,
    val directGroup: DirectGroupCredential? = null
)

object ConnectionSheet {

    const val TAG: String = "本次连接"

    /** 返回 null 表示当前没有会话（准备态不提供「本次连接」）。 */
    fun screen(input: ConnectionSheetInput): ConnectionSheetScreen? {
        // 与发射态共用同一份状态派生：不另写一套「现在是什么阶段」。
        val transmit = Transmit.screen(
            TransmitInput(
                state = input.state,
                mode = input.mode,
                debugTone = input.debugTone,
                stopping = input.stopping,
                adjusting = input.adjusting,
                revalidating = input.revalidating,
                listeningAddress = input.listeningAddress,
                controlPortText = input.controlPortText,
                directGroup = input.directGroup
            )
        ) ?: return null
        val phase = transmit.phase
        val isError = phase == TransmitPhase.ERROR
        val mode = input.mode

        val rows = buildList {
            when (mode) {
                ConnectionMode.WIFI -> {
                    add(ConnectionInfoRow("本机地址", wifiHost(input.listeningAddress), mono = true))
                    add(ConnectionInfoRow("控制端口", wifiPort(input.listeningAddress, input.controlPortText), mono = true))
                    if (input.debugTone) add(debugToneRow())
                    add(sampleRateRow(input, phase))
                }
                ConnectionMode.DIRECT -> {
                    val groupName = input.directGroup?.networkName?.takeIf { it.isNotBlank() }
                    val passphrase = input.directGroup?.passphrase?.takeIf { it.isNotBlank() }
                    add(ConnectionInfoRow("组名", groupName ?: "尚未读取到", mono = true))
                    add(
                        ConnectionInfoRow(
                            "口令",
                            when {
                                groupName == null -> "尚未读取到"
                                passphrase != null -> "已由系统提供（详情不显示口令）"
                                else -> "系统未提供"
                            },
                            mono = passphrase != null
                        )
                    )
                    if (input.debugTone) add(debugToneRow())
                    add(sampleRateRow(input, phase))
                }
                ConnectionMode.BLUETOOTH, ConnectionMode.USB -> {
                    if (input.debugTone) add(debugToneRow())
                    add(sampleRateRow(input, phase))
                }
                null -> {
                    if (input.debugTone) add(debugToneRow())
                    add(sampleRateRow(input, phase))
                }
            }
        }

        val directName = input.directGroup?.networkName?.takeIf { it.isNotBlank() }
        val directPass = input.directGroup?.passphrase?.takeIf { it.isNotBlank() }
        val directPending = mode == ConnectionMode.DIRECT && directName == null
        val directPassMissing = mode == ConnectionMode.DIRECT && directName != null && directPass == null

        val helpBlocks = buildList {
            when (mode) {
                ConnectionMode.WIFI -> add(
                    ConnectionHelpBlock(
                        title = "电脑上怎么填",
                        body = "选「Wi-Fi」，填入这个地址；端口在电脑的「更多连接设置」里，默认就是 " +
                            wifiPort(input.listeningAddress, input.controlPortText) +
                            "。媒体端口留空即可。"
                    )
                )
                ConnectionMode.DIRECT -> add(
                    ConnectionHelpBlock(
                        title = "电脑上怎么填",
                        body = "选「无线直连」，再选「加入手机无线直连组」，填组名、口令，并选一块能加入这个组的无线网卡。"
                    )
                )
                ConnectionMode.BLUETOOTH -> add(
                    ConnectionHelpBlock(
                        title = "电脑上怎么填",
                        body = "先在系统设置里和电脑配对，然后在电脑的 MicLink 里选「蓝牙」，再选择这台手机。"
                    )
                )
                ConnectionMode.USB -> {
                    add(
                        ConnectionHelpBlock(
                            title = "电脑还需要",
                            body = "Google Platform-Tools（ADB）。它不会自动下载，也不会搜索任意子目录。"
                        )
                    )
                    add(
                        ConnectionHelpBlock(
                            title = "电脑上怎么填",
                            body = "用数据线连上电脑，在电脑的 MicLink 里选「USB」，会自动找到这台手机。"
                        )
                    )
                }
                null -> Unit
            }
        }

        val notes = buildList {
            if (isError) {
                add("这次采集已经结束。回到准备后，可以换一种连接方式，再重新开始。")
            } else {
                val portPart = if (mode == ConnectionMode.WIFI || mode == ConnectionMode.DIRECT) {
                    "采样率和控制端口也要停止后才能改。"
                } else {
                    "采样率也要停止后才能改。"
                }
                add("现在不能换连接方式；停止采集后，可以回到准备页重新选择。$portPart")
            }
            if (directPending) {
                add("正在向系统读取组名和口令；拿到后会显示在这里和交接卡上。")
            }
            if (directPassMissing) {
                add("请到手机的 设置 › WLAN › 高级 › 无线直连 里查看这次建组的密码，再填到电脑上。")
            }
            if (input.debugTone) {
                add("调试音生效中：不打开麦克风、不经过系统效果。")
            }
        }

        val statusText = if (isError) "已结束" else transmit.eyebrowState
        val copyText = buildString {
            appendLine("MicLink 本次连接")
            appendLine("连接方式：${mode?.title ?: "未选择"}")
            appendLine("状态：$statusText")
            rows.forEach { appendLine("${it.label}：${it.value}") }
            helpBlocks.forEach { appendLine("${it.title}：${it.body}") }
        }.trimEnd()

        return ConnectionSheetScreen(
            tag = TAG,
            title = if (isError) "刚才的连接" else "正在使用的连接",
            subtitle = "${mode?.title ?: "未选择方式"} · $statusText",
            rows = rows,
            helpBlocks = helpBlocks,
            notes = notes,
            copyLabel = "复制连接详情",
            copyText = copyText,
            rereadLabel = if (mode == ConnectionMode.DIRECT && (directPending || directPassMissing)) {
                "再读取一次"
            } else {
                null
            },
            helpLinkLabel = if (directPassMissing) "找不到口令？看帮助" else null,
            helpTopic = if (directPassMissing) HelpTopic.PASSPHRASE else null
        )
    }

    private fun debugToneRow(): ConnectionInfoRow = ConnectionInfoRow(
        label = "声音来自",
        value = "调试音 · 440 Hz（不打开麦克风、不经过系统效果）"
    )

    private fun sampleRateRow(input: ConnectionSheetInput, phase: TransmitPhase): ConnectionInfoRow {
        val text = when {
            input.negotiatedSampleRate > 0 ->
                "${formatSampleRateKhz(input.negotiatedSampleRate)}（本次协商值）"
            phase == TransmitPhase.ERROR -> "未协商（默认 48 kHz）"
            phase == TransmitPhase.STARTING -> "等待启动（默认 48 kHz）"
            phase == TransmitPhase.WAITING || phase == TransmitPhase.CONNECTED ->
                "等待电脑协商（默认 48 kHz）"
            else -> "尚未协商（默认 48 kHz）"
        }
        return ConnectionInfoRow("采样率", text)
    }

    private fun wifiHost(raw: String): String {
        val value = raw.trim()
        return when {
            value.isBlank() -> "—"
            value.contains(':') -> value.substringBeforeLast(':')
            else -> value
        }
    }

    private fun wifiPort(raw: String, controlPortText: String): String {
        val value = raw.trim()
        return when {
            value.contains(':') -> value.substringAfterLast(':').ifBlank {
                controlPortText.ifBlank { "—" }
            }
            controlPortText.isNotBlank() -> controlPortText
            else -> "—"
        }
    }
}

// ----------------------------------------------------------------------
// 「更多」：只列真实存在的辅助入口
// ----------------------------------------------------------------------

data class MoreSheetRow(
    val sheet: AuxSheet,
    val key: String,
    val title: String,
    val subtitle: String
)

data class MoreSheetScreen(
    val tag: String,
    val title: String,
    val subtitle: String,
    val rows: List<MoreSheetRow>
)

object MoreSheet {
    fun screen(connection: ConnectionSheetScreen?): MoreSheetScreen {
        val rows = buildList {
            if (connection != null) {
                add(MoreSheetRow(AuxSheet.CONNECTION, "连接", "本次连接", connection.subtitle))
            }
            add(
                MoreSheetRow(
                    AuxSheet.CAPTURE_SETTINGS,
                    "声音",
                    "采集设置",
                    "音源、输入设备、系统效果、调试音、采样率"
                )
            )
            add(MoreSheetRow(AuxSheet.APPEARANCE, "界面", "外观", "暖纸、夜墨、跟随系统"))
            add(MoreSheetRow(AuxSheet.TROUBLESHOOTING, "查看", "排查", "运行日志、复制与暂停"))
            add(MoreSheetRow(AuxSheet.HELP, "说明", "帮助与关于", "常见问题与版本"))
        }
        return MoreSheetScreen(
            tag = "更多",
            title = "再往旁边一点",
            subtitle = "主任务都在外面。这里是可以慢慢看的东西。",
            rows = rows
        )
    }
}

// ----------------------------------------------------------------------
// 帮助与关于：保留既有内容，与 04 当前操作一致
// ----------------------------------------------------------------------

data class HelpFaq(
    val id: String,
    val topic: HelpTopic?,
    val question: String,
    val answer: String
)

data class HelpLicense(val name: String, val license: String)

object HelpContent {
    const val TAG: String = "帮助与关于"
    const val TITLE: String = "用得明白就好"
    const val BRAND_LINE: String = "把手机的麦克风，安静地送到电脑上。"
    const val EDITION: String = "Android 采集端 · 04「安静助手」"

    const val USAGE_TITLE: String = "使用方式"
    const val USAGE_BODY: String =
        "1. 在手机先选连接方式（Wi-Fi、无线直连、蓝牙或 USB），按这一项的准备提示做好准备；\n" +
            "2. 点「开始采集」，再按手机上的地址、组名或设备信息在电脑的 MicLink 里加入；\n" +
            "3. 电脑开始接收后，手机才会打开麦克风并发送声音。想结束时点「停止采集」，电脑不能单独把手机的服务恢复。"

    const val PROTOCOL_TITLE: String = "连接与兼容性"
    const val PROTOCOL_BODY: String =
        "手机通过网络向电脑发送声音，采样率由电脑端连接时选择。连接建立后，在录音软件中选择虚拟麦克风即可使用。"
    const val PROTOCOL_NOTE: String = "电脑需要预先安装兼容的 WO Mic 虚拟麦克风驱动。"

    const val VERSION_TITLE: String = "版本"
    const val APP_VERSION_LABEL: String = "应用版本"
    const val OPUS_VERSION_LABEL: String = "libopus 版本"

    const val LICENSES_TITLE: String = "开源许可"
    const val LICENSES_INTRO: String = "本应用运行期使用以下开源组件："
    val licenses: List<HelpLicense> = listOf(
        HelpLicense("AndroidX / Jetpack Compose", "Apache License 2.0"),
        HelpLicense("Kotlin 标准库", "Apache License 2.0"),
        HelpLicense("material-kolor (jordond)", "MIT License"),
        HelpLicense("libopus (Xiph.Org)", "BSD-style License")
    )

    val faqs: List<HelpFaq> = listOf(
        HelpFaq(
            id = "find_phone",
            topic = null,
            question = "电脑找不到手机？",
            answer = "先确认手机还停在「等待电脑」，地址、组名或配对信息与电脑上填的一致。" +
                "Wi-Fi 和无线直连还要确认两边网络对得上；无线直连是手机建组、电脑用无线网卡加入。"
        ),
        HelpFaq(
            id = "no_sound",
            topic = null,
            question = "电脑连上了，却没有声音？",
            answer = "先看「发送」表有没有读数：发送静音打开或推流音量为 0 时，采集还在，但电脑收不到声音。" +
                "也要看电脑端是不是把输出静音了。"
        ),
        HelpFaq(
            id = "stop",
            topic = null,
            question = "为什么停止后，电脑不能自己恢复？",
            answer = "采集由这台手机发起。停下来后，需要你回到这里重新点「开始采集」；" +
                "电脑不能单独把手机的服务打开。"
        ),
        HelpFaq(
            id = "selected_vs_actual",
            topic = null,
            question = "设置选了，为什么和实际不一样？",
            answer = "输入设备和系统效果由手机系统决定。MicLink 会把「你选的」和「系统实际使用 / 是否确认」分开写出来，" +
                "没被系统采用时会明确说明。"
        ),
        HelpFaq(
            id = "passphrase",
            topic = HelpTopic.PASSPHRASE,
            question = "无线直连的口令在哪里找？",
            answer = "口令由这次手机建组生成。若系统没有交出口令，请到手机的 设置 › WLAN › 高级 › 无线直连 里" +
                "查看这次建组的密码，再填到电脑上；也可以在「本次连接」里点「再读取一次」。"
        )
    )

    fun faq(topic: HelpTopic?): HelpFaq? =
        if (topic == null || topic == HelpTopic.GENERAL) null else faqs.firstOrNull { it.topic == topic }
}
