package com.miclink.open

/**
 * 04「采集设置」抽屉的纯展示派生（不保存任何连接 / 会话事实）。
 *
 * 输入是已保存的采集选项、真实会话状态（是否运行 / 推流 / 调整中 / 停止中）、
 * 系统枚举到的输入设备与能力、服务回报的实际输入设备与系统效果确认结果。
 * 输出是抽屉里每一行可见文字、可用性与读屏语义。界面只绘制，不自己猜。
 */
enum class CaptureEffectState {
    OFF,
    UNSUPPORTED,
    SELECTED_UNCONFIRMED,
    CONFIRMED
}

data class CaptureSourceRow(
    val id: Int,
    val label: String,
    val description: String,
    val selected: Boolean,
    val enabled: Boolean
)

data class CaptureEffectRow(
    val effect: CaptureEffect,
    val title: String,
    val description: String,
    val state: CaptureEffectState,
    val statusText: String,
    val checked: Boolean,
    val enabled: Boolean
)

data class CaptureDeviceChoice(
    val id: Int,
    val label: String,
    val selected: Boolean,
    val enabled: Boolean,
    val available: Boolean,
    val detail: String? = null
)

data class CaptureDeviceSection(
    /** “选择”一行：我们保存的设备偏好（不是系统实际使用的设备）。 */
    val selectionText: String,
    /** “系统实际使用”一行：只来自 AudioRecord.getRoutedDevice；不知道时如实说明。 */
    val actualText: String,
    /** 选择与实际不一致时的说明（未接入 / 没有被系统采用）；一致或未知时为 null。 */
    val fallbackNote: String?,
    val choices: List<CaptureDeviceChoice>,
    val note: String?
)

data class CaptureSheetInput(
    val capture: CaptureSettings = CaptureSettings(),
    val debugTone: Boolean = false,
    /** 在一次采集会话中（含等待 / 已连上 / 推流 / 调整 / 停止中）。 */
    val running: Boolean = false,
    /** 此刻真的在采集并发送（状态为推流中且不在停止流程中）。 */
    val streaming: Boolean = false,
    /** 运行中正在重建采集链路（约 1.5 秒）。 */
    val adjusting: Boolean = false,
    val stopping: Boolean = false,
    val devices: List<AudioDeviceOption> = emptyList(),
    val unprocessedSupported: Boolean = true,
    /** 系统 isAvailable() 的能力结果；缺省视为不支持，不能假装可选。 */
    val effectSupport: Map<CaptureEffect, Boolean> = emptyMap(),
    /** 服务本次会话真实确认已启用的效果（不是用户选择）。 */
    val confirmedEffects: Set<CaptureEffect> = emptySet(),
    val routedDeviceLabel: String? = null,
    /** 最近一次选择该设备时知道的展示名；设备拔出后仍能说清用户选的是哪一个。 */
    val selectedDeviceLabel: String? = null,
    val controlPortText: String = Prefs.DEFAULT_CONTROL_PORT.toString(),
    val controlPortDropped: Int = 0,
    val negotiatedSampleRate: Int = 0
)

data class CaptureSheetScreen(
    val title: String,
    val subtitle: String,
    val debugToneBanner: String?,
    val interruptionNotice: String?,
    val adjustingNotice: String?,
    val sources: List<CaptureSourceRow>,
    val sourceNote: String?,
    val devices: CaptureDeviceSection,
    val effects: List<CaptureEffectRow>,
    val debugTone: Boolean,
    val debugToneLabel: String,
    val debugToneDescription: String,
    val debugToneEnabled: Boolean,
    val sampleRateReadOnly: Boolean,
    val sampleRateValue: String,
    val sampleRateNote: String,
    val controlPortValue: String,
    val controlPortEditable: Boolean,
    val controlPortNote: String,
    val controlPortError: String?
)

object CaptureSheet {

    fun screen(input: CaptureSheetInput): CaptureSheetScreen {
        val debugTone = input.debugTone
        val captureMutable = !input.adjusting && !input.stopping
        val sources = AudioSourceOption.entries.map { option ->
            CaptureSourceRow(
                id = option.id,
                label = sourceLabel(option.id),
                description = sourceDescription(option.id),
                selected = input.capture.audioSource == option.id,
                enabled = captureMutable &&
                    !debugTone &&
                    (option.id != AudioSourceIds.UNPROCESSED || input.unprocessedSupported)
            )
        }
        val sourceNote = when {
            !input.unprocessedSupported -> "设备未声明支持原始音源，暂不可选。"
            debugTone -> "调试音生效中：音源选择不会用于采集。"
            else -> null
        }
        val devices = deviceSection(input, captureMutable)
        val effects = CaptureEffect.entries.map { effect ->
            effectRow(input, effect, captureMutable)
        }
        val portInvalid = input.controlPortText.trim().toIntOrNull()?.let { it !in 1..65535 } ?: true
        val overflow = if (input.controlPortDropped > 0) {
            "最多 5 位数字，已忽略多余的 ${input.controlPortDropped} 位（端口范围 1–65535）"
        } else {
            null
        }
        val controlPortError = when {
            input.running -> null
            overflow != null -> overflow
            portInvalid -> "控制端口须为 1-65535 的整数"
            else -> null
        }
        val controlPortNote = when {
            input.running -> "运行中只读 · 停止后可改"
            overflow != null -> overflow
            else -> "PC 客户端连接的 TCP 端口，默认 8125"
        }
        return CaptureSheetScreen(
            title = "声音怎么采",
            subtitle = "选了什么、系统实际用了什么，都写在下面。",
            debugToneBanner = if (debugTone) {
                "调试音 · 不打开麦克风、不经过系统效果"
            } else {
                null
            },
            interruptionNotice = if (input.streaming && !input.stopping) {
                "采集进行中：改动音源、输入设备、系统效果或调试音，会让声音短暂中断一下，然后自动恢复。"
            } else {
                null
            },
            adjustingNotice = if (input.adjusting) {
                "正在调整采集… 完成后自动回到刚才的状态；这期间电脑听不到声音。"
            } else {
                null
            },
            sources = sources,
            sourceNote = sourceNote,
            devices = devices,
            effects = effects,
            debugTone = debugTone,
            debugToneLabel = "用 440 Hz 测试音代替麦克风",
            debugToneDescription = if (debugTone) {
                "已开启：不打开麦克风、不经过系统效果；不需要麦克风权限。"
            } else {
                "不使用麦克风，也不经过系统效果；打开后不需要麦克风权限，只需要通知权限（可选）。"
            },
            debugToneEnabled = captureMutable,
            sampleRateReadOnly = true,
            sampleRateValue = sampleRateValue(input),
            sampleRateNote = if (input.running) {
                "运行中只读 · 停止后可改"
            } else {
                "编码采样率由 PC 客户端连接时协商决定，手机侧不可选。"
            },
            controlPortValue = input.controlPortText,
            controlPortEditable = !input.running,
            controlPortNote = controlPortNote,
            controlPortError = controlPortError
        )
    }

    private fun deviceSection(
        input: CaptureSheetInput,
        captureMutable: Boolean
    ): CaptureDeviceSection {
        val selectedId = input.capture.micDeviceId
        val lockSelection = !captureMutable || input.debugTone
        val selected = input.devices.firstOrNull { it.id == selectedId }
        val storedLabel = input.selectedDeviceLabel?.takeIf { it.isNotBlank() }
        val selectionText = when {
            selectedId == CaptureSettings.MIC_DEVICE_AUTO -> "跟随系统"
            selected != null -> selected.label
            storedLabel != null -> "$storedLabel（当前未接入）"
            else -> "已选设备（id $selectedId，当前未接入）"
        }
        val actualLabel = input.routedDeviceLabel?.takeIf { it.isNotBlank() }
        val liveActual = if (input.streaming && !input.adjusting) actualLabel else null
        val actualText = when {
            input.debugTone -> "不使用麦克风（调试音）"
            input.adjusting -> "正在调整采集…"
            liveActual != null -> liveActual
            input.streaming -> "系统未回报实际设备"
            input.running -> "电脑开始接收后由系统决定"
            else -> "开始采集后由系统决定"
        }
        val fallbackNote: String? = if (input.debugTone || liveActual == null) {
            null
        } else if (selectedId == CaptureSettings.MIC_DEVICE_AUTO) {
            null
        } else if (selected == null) {
            val chosen = storedLabel ?: "已选设备（id $selectedId）"
            "你选的「$chosen」没有接入，系统沿用了「$liveActual」。插好后，重新选择一次。"
        } else if (!sameDevice(selected.label, liveActual)) {
            "你选的是「${selected.label}」，但系统实际使用「$liveActual」，没有采用所选设备。"
        } else {
            null
        }
        val choices = buildList {
            add(
                CaptureDeviceChoice(
                    id = CaptureSettings.MIC_DEVICE_AUTO,
                    label = "跟随系统",
                    selected = selectedId == CaptureSettings.MIC_DEVICE_AUTO,
                    enabled = !lockSelection,
                    available = true
                )
            )
            input.devices.forEach { device ->
                val usable = device.type != android.media.AudioDeviceInfo.TYPE_REMOTE_SUBMIX
                add(
                    CaptureDeviceChoice(
                        id = device.id,
                        label = device.label,
                        selected = selectedId == device.id,
                        enabled = usable && !lockSelection,
                        available = usable,
                        detail = if (usable) null else "不能作为麦克风输入"
                    )
                )
            }
            if (selectedId != CaptureSettings.MIC_DEVICE_AUTO && selected == null) {
                add(
                    CaptureDeviceChoice(
                        id = selectedId,
                        label = storedLabel ?: "已选设备（id $selectedId）",
                        selected = true,
                        enabled = false,
                        available = false,
                        detail = "当前没有接入"
                    )
                )
            }
        }
        val hasSubmix = input.devices.any {
            it.type == android.media.AudioDeviceInfo.TYPE_REMOTE_SUBMIX
        }
        val note = when {
            input.debugTone -> "调试音开启时，不使用麦克风输入。"
            hasSubmix -> "远程混音捕获的是系统播放声（录屏场景），不能作为麦克风输入。"
            else -> null
        }
        return CaptureDeviceSection(
            selectionText = selectionText,
            actualText = actualText,
            fallbackNote = fallbackNote,
            choices = choices,
            note = note
        )
    }

    private fun effectRow(
        input: CaptureSheetInput,
        effect: CaptureEffect,
        captureMutable: Boolean
    ): CaptureEffectRow {
        val supported = input.effectSupport[effect] == true
        val selected = when (effect) {
            CaptureEffect.NOISE_SUPPRESSOR -> input.capture.noiseSuppressor
            CaptureEffect.ECHO_CANCELER -> input.capture.echoCanceler
            CaptureEffect.GAIN_CONTROL -> input.capture.gainControl
        }
        val confirmed = supported &&
            selected &&
            !input.debugTone &&
            !input.adjusting &&
            !input.stopping &&
            effect in input.confirmedEffects
        val state = when {
            !supported -> CaptureEffectState.UNSUPPORTED
            confirmed -> CaptureEffectState.CONFIRMED
            selected -> CaptureEffectState.SELECTED_UNCONFIRMED
            else -> CaptureEffectState.OFF
        }
        val statusText = when (state) {
            CaptureEffectState.UNSUPPORTED -> "系统不支持"
            CaptureEffectState.CONFIRMED -> "已确认生效"
            CaptureEffectState.SELECTED_UNCONFIRMED -> "已选择 · 系统未确认"
            CaptureEffectState.OFF -> "未选择"
        }
        val (title, description) = when (effect) {
            CaptureEffect.NOISE_SUPPRESSOR -> "降噪（NS）" to "使用系统降噪，效果因设备而异。"
            CaptureEffect.ECHO_CANCELER -> "回声消除（AEC）" to
                "尝试抑制手机端回声；此处没有电脑扬声器的播放参考。"
            CaptureEffect.GAIN_CONTROL -> "自动增益（AGC）" to "使用系统自动调整输入音量。"
        }
        return CaptureEffectRow(
            effect = effect,
            title = title,
            description = description,
            state = state,
            statusText = statusText,
            checked = selected && supported,
            enabled = supported && captureMutable && !input.debugTone
        )
    }

    private fun sampleRateValue(input: CaptureSheetInput): String = when {
        input.negotiatedSampleRate > 0 ->
            "${formatSampleRateKhz(input.negotiatedSampleRate)}（本次协商值）"
        input.running -> "等待电脑协商（默认 48 kHz）"
        else -> "48 kHz（由电脑端协商，默认 48k）"
    }

    /**
     * 设备列表里的同名设备会带「（id N）」消歧后缀，而 routedDevice 只给类型名。
     * 不能因为后缀不同，就把同一个设备说成“没有采用所选设备”。
     */
    private fun sameDevice(selectedLabel: String, routedLabel: String): Boolean =
        selectedLabel == routedLabel || selectedLabel.startsWith("$routedLabel（id ")

    private fun sourceLabel(id: Int): String = when (id) {
        AudioSourceIds.MIC -> "麦克风"
        AudioSourceIds.VOICE_RECOGNITION -> "语音识别"
        AudioSourceIds.VOICE_COMMUNICATION -> "语音通话"
        AudioSourceIds.CAMCORDER -> "摄像录音"
        AudioSourceIds.UNPROCESSED -> "原始数据"
        else -> "默认"
    }

    private fun sourceDescription(id: Int): String = when (id) {
        AudioSourceIds.MIC -> "普通麦克风采集"
        AudioSourceIds.VOICE_RECOGNITION -> "面向语音识别"
        AudioSourceIds.VOICE_COMMUNICATION -> "面向通话，处理因设备而异"
        AudioSourceIds.CAMCORDER -> "随视频录制调优"
        AudioSourceIds.UNPROCESSED -> "尽量减少系统处理"
        else -> "由系统选择处理方式"
    }
}
