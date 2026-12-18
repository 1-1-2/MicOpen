package com.miclink.open.ui.screen

import android.os.SystemClock
import androidx.compose.foundation.ScrollState
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.miclink.open.AudioSourceOption
import com.miclink.open.CaptureSettings
import com.miclink.open.ConnectionMode
import com.miclink.open.MainUiState
import com.miclink.open.MainViewModel
import com.miclink.open.MicCaptureService
import com.miclink.open.Prefs
import com.miclink.open.R
import com.miclink.open.ReconcileStatus
import com.miclink.open.ReconcileText
import com.miclink.open.theme.ThemeMode
import com.miclink.open.ui.component.ConnectionLogCard
import com.miclink.open.ui.component.DotTrack
import com.miclink.open.ui.component.HintText
import com.miclink.open.ui.component.LabeledSwitchRow
import com.miclink.open.ui.component.LevelWaveform
import com.miclink.open.ui.component.LocalMicLinkTokens
import com.miclink.open.ui.component.SectionCard
import com.miclink.open.ui.component.StatusBadge
import com.miclink.open.ui.theme.WomicTheme

/**
 * 「连接」页：
 *  - 未运行时（准备态）绘制 04「安静助手」准备页 [PreparationPage]：未选方式不预选，
 *    选择后只看当前方式的说明、准备检查与摘要，按需权限与唯一主按钮；
 *  - 运行中沿用现有发射侧状态、停止、音量、采集摘要与日志，等待后续发射态票替换。
 *
 * 旧直连方向选择（手机加入电脑组）不再出现在普通界面；直连只保留手机建组。
 */
@Composable
fun ConnectPage(
    vm: MainViewModel,
    scrollState: ScrollState,
    onStartClicked: () -> Unit,
    onReauthorizePermissions: () -> Unit = {},
    onRefreshEnvironment: () -> Unit = {},
    modifier: Modifier = Modifier
) {
    val state = vm.uiState
    if (!state.isRunning) {
        PreparationPage(
            vm = vm,
            state = state,
            scrollState = scrollState,
            onStartClicked = onStartClicked,
            onReauthorizePermissions = onReauthorizePermissions,
            onRefreshEnvironment = onRefreshEnvironment,
            modifier = modifier
        )
        return
    }
    RunningConnectPage(
        vm = vm,
        state = state,
        scrollState = scrollState,
        modifier = modifier
    )
}

@Composable
private fun RunningConnectPage(
    vm: MainViewModel,
    state: MainUiState,
    scrollState: ScrollState,
    modifier: Modifier = Modifier
) {
    val mode = state.selection?.mode
    val tokens = LocalMicLinkTokens.current
    // 波形无障碍标签（semantics lambda 不是 @Composable 上下文，组合层先取好）
    val waveformA11y = stringResource(R.string.waveform_caption)

    Column(
        modifier = modifier
            .fillMaxSize()
            .verticalScroll(scrollState)
            .padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        if (mode == ConnectionMode.DIRECT) {
            SectionCard {
                Text("在电脑加入这个组", style = MaterialTheme.typography.titleSmall)
                val group = state.directGroup
                if (group != null) {
                    GoField(label = "组名（SSID）", value = group.networkName)
                    val passphrase = group.passphrase
                    if (passphrase.isNullOrBlank()) {
                        // 系统有限等待后仍未给出口令：明确说明，绝不把空字符串当口令展示。
                        HintText("系统未提供口令，请在系统 WLAN 直连设置中查看本机热点口令；请勿用空口令加入。")
                    } else {
                        GoField(label = "口令", value = passphrase)
                    }
                    HintText(group.bandHint)
                } else {
                    HintText("正在建立直连组，组名与口令就绪后显示…")
                }
            }
        }

        // ---- ① 连接状态卡 ----
        SectionCard {
            Row(verticalAlignment = Alignment.CenterVertically) {
                val (badgeColor, badgeContainer) = statusBadgeColors(state.state)
                StatusBadge(
                    text = MicCaptureService.stateWord(state.state),
                    color = badgeColor,
                    container = badgeContainer
                )
                Spacer(Modifier.weight(1f))
                val address = when {
                    mode == null -> stringResource(R.string.home_value_unknown)
                    !mode.needsAddress -> "无需填写 IP"
                    else -> state.listeningAddress.ifBlank {
                        stringResource(R.string.home_value_unknown)
                    }
                }
                // 无障碍标签在组合层取（semantics lambda 不是 @Composable 上下文）
                val addressLabel = stringResource(R.string.phone_address)
                Text(
                    text = address,
                    style = MaterialTheme.typography.bodyMedium.copy(
                        fontSize = 13.sp,
                        fontFamily = FontFamily.Monospace
                    ),
                    color = tokens.text2,
                    maxLines = 1,
                    // 可见文本只有地址；朗读时补上用途（CI 断言同源）
                    modifier = Modifier.semantics {
                        contentDescription = "$addressLabel $address"
                    }
                )
            }

            Spacer(Modifier.height(12.dp))

            // ② 字段两列并排（R-06）：真实字段只有传输方式与时长，一行放得下
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(16.dp)
            ) {
                FieldCell(
                    label = "所选方式",
                    value = mode?.title ?: stringResource(R.string.home_value_unknown),
                    modifier = Modifier.weight(1f)
                )
                FieldCell(
                    label = stringResource(R.string.home_field_duration),
                    value = formatSessionDuration(
                        startElapsedMs = state.sessionStartElapsedMs,
                        nowElapsedMs = SystemClock.elapsedRealtime()
                    ).ifEmpty { stringResource(R.string.home_value_unknown) },
                    modifier = Modifier.weight(1f)
                )
            }

            // ③ 「最近 10 秒」双层波形（R-14/R-15）：底层=采集电平（暗）、
            //    上层=实际推流电平（亮）；静音 / 0 档时上层归零
            Spacer(Modifier.height(8.dp))
            Text(
                text = stringResource(R.string.waveform_caption),
                style = MaterialTheme.typography.bodySmall.copy(fontSize = 11.sp),
                color = tokens.text2
            )
            Spacer(Modifier.height(4.dp))
            val wf = vm.waveform
            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(8.dp))
                    .background(MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.35f))
                    .border(1.dp, tokens.border, RoundedCornerShape(8.dp))
                    .padding(horizontal = 8.dp, vertical = 4.dp)
            ) {
                LevelWaveform(
                    slots = wf.slots,
                    version = wf.version,
                    modifier = Modifier
                        .fillMaxWidth()
                        .semantics {
                            contentDescription = waveformA11y
                        }
                )
            }

            Spacer(Modifier.height(12.dp))
            HintText(when (state.state) {
                MicCaptureService.STATE_CONNECTED, MicCaptureService.STATE_STREAMING ->
                    "电脑已连接。更换连接方式请先停止。"
                else -> if (state.isRunning) {
                    "3. 在 Windows 选择${mode?.title ?: "当前方式"}，点击连接。"
                } else {
                    "启动后只等待电脑接入，不会自动连接电脑。"
                }
            })
            MainActionButton(
                running = true,
                onStart = {},
                onStopRequest = { vm.requestStopConfirmation() }
            )
        }

        // ---- ② 推流音量 ----
        VolumeSection(
            state = state,
            onVolumeChanged = { vm.onVolumeChanged(it) },
            onMuteChanged = { vm.onMuteChanged(it) }
        )

        // ---- ③ 只读状态栏（现有能力，后续票再替换）----
        val deviceText = when {
            state.capture.micDeviceId == CaptureSettings.MIC_DEVICE_AUTO ->
                stringResource(R.string.capture_mic_auto)
            state.routedDeviceLabel != null -> state.routedDeviceLabel!!
            else -> stringResource(R.string.status_device_selected)
        }
        val rateText = if (state.negotiatedSampleRate > 0) {
            formatRateKHz(state.negotiatedSampleRate)
        } else {
            stringResource(R.string.home_value_unknown)
        }
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(12.dp))
                .background(tokens.bgSunken)
                .border(1.dp, tokens.border, RoundedCornerShape(12.dp))
                .padding(horizontal = 12.dp, vertical = 10.dp),
            verticalArrangement = Arrangement.spacedBy(6.dp)
        ) {
            Text(
                text = stringResource(R.string.capture_status_title),
                style = MaterialTheme.typography.titleSmall,
                color = tokens.text1
            )
            StatusRow(
                leftLabel = stringResource(R.string.home_row_source),
                leftValue = audioSourceLabel(state.capture.audioSource),
                rightLabel = stringResource(R.string.capture_group_device),
                rightValue = deviceText
            )
            StatusRow(
                leftLabel = stringResource(R.string.capture_sample_rate),
                leftValue = rateText,
                rightLabel = stringResource(R.string.label_control_port),
                rightValue = state.controlPortText.ifBlank {
                    Prefs.DEFAULT_CONTROL_PORT.toString()
                }
            )
            StatusRow(
                leftLabel = stringResource(R.string.status_ns),
                leftValue = onOff(state.capture.noiseSuppressor),
                rightLabel = stringResource(R.string.status_aec),
                rightValue = onOff(state.capture.echoCanceler)
            )
            StatusRow(
                leftLabel = stringResource(R.string.status_agc),
                leftValue = onOff(state.capture.gainControl),
                rightLabel = stringResource(R.string.status_sent),
                rightValue = ReconcileText.formatBytes(state.bytes)
            )
            Text(
                text = stringResource(R.string.capture_status_effect_hint),
                style = MaterialTheme.typography.bodySmall.copy(fontSize = 11.sp),
                color = tokens.text2
            )
            // R-38a 回执行：常驻一行（不随状态增减、不抖布局），
            // 未回执时用 WARN 色警示，但**不阻断推流**。
            Text(
                text = ReconcileText.line(state.reconcileStatus, state.reconcileLossPermille),
                style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp),
                color = if (state.reconcileStatus == ReconcileStatus.NO_REPLY) {
                    tokens.warn
                } else {
                    tokens.text2
                }
            )
        }
        ConnectionLogCard(state.eventLog, onClear = vm::clearEventLog)
    }
}

// ------------------------------------------------------------------
// 状态卡零件
// ------------------------------------------------------------------

/** 开 / 关（状态栏三态用，与 settings 里的语义一致）。 */
@Composable
private fun onOff(value: Boolean): String =
    stringResource(if (value) R.string.home_value_on else R.string.home_value_off)

/** 只读状态行（R-34 / R-47）：一行两格，每格只放一个「标签 + 值」。 */
@Composable
private fun StatusRow(
    leftLabel: String,
    leftValue: String,
    rightLabel: String,
    rightValue: String
) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically
    ) {
        StatusItem(
            label = leftLabel,
            value = leftValue,
            modifier = Modifier.weight(1f)
        )
        Spacer(Modifier.width(10.dp))
        StatusItem(
            label = rightLabel,
            value = rightValue,
            modifier = Modifier.weight(1f)
        )
    }
}

@Composable
private fun StatusItem(label: String, value: String, modifier: Modifier = Modifier) {
    val tokens = LocalMicLinkTokens.current
    Row(
        modifier = modifier,
        verticalAlignment = Alignment.CenterVertically
    ) {
        Text(
            text = label,
            style = MaterialTheme.typography.bodySmall.copy(fontSize = 11.sp),
            color = tokens.text2,
            maxLines = 1,
            modifier = Modifier.width(52.dp)
        )
        Spacer(Modifier.width(4.dp))
        Text(
            text = value,
            style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp),
            color = tokens.text1,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis
        )
    }
}

/**
 * 状态字段格（R-06 两列并排用）：标签 13sp text-2 左、值 14sp text-1 右，
 * 行高 24（与 D-16 单行字段同规格，只是两个并排）。
 */
@Composable
private fun FieldCell(label: String, value: String, modifier: Modifier = Modifier) {
    val tokens = LocalMicLinkTokens.current
    Row(
        modifier = modifier.height(24.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Text(
            text = label,
            style = MaterialTheme.typography.bodyMedium.copy(fontSize = 13.sp),
            color = tokens.text2
        )
        Spacer(Modifier.weight(1f))
        Text(
            text = value,
            style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp),
            color = tokens.text1,
            maxLines = 1
        )
    }
}

/** 服务状态 -> 徽标配色（内容色, 容器色 = 语义色 12% 混合 bg-card）。 */
@Composable
private fun statusBadgeColors(state: String): Pair<Color, Color> {
    val tokens = LocalMicLinkTokens.current
    return when (state) {
        MicCaptureService.STATE_STREAMING -> tokens.ok to tokens.okContainer
        MicCaptureService.STATE_CONNECTED -> tokens.accent to tokens.accentContainer
        MicCaptureService.STATE_LISTENING -> tokens.warn to tokens.warnContainer
        MicCaptureService.STATE_STARTING -> tokens.accent to tokens.accentContainer
        MicCaptureService.STATE_ERROR -> tokens.err to tokens.errContainer
        else -> tokens.text2 to tokens.bgSunken
    }
}

/** 会话时长 mm:ss / h:mm:ss；无会话返回空串（UI 显示「—」）。 */
private fun formatSessionDuration(startElapsedMs: Long, nowElapsedMs: Long): String {
    if (startElapsedMs <= 0L) {
        return ""
    }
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

// ------------------------------------------------------------------
// 主按钮（运行中：停止；确认语义沿用现有路径）
// ------------------------------------------------------------------

@Composable
private fun MainActionButton(
    running: Boolean,
    onStart: () -> Unit,
    onStopRequest: () -> Unit
) {
    val tokens = LocalMicLinkTokens.current
    val shape = RoundedCornerShape(8.dp)

    Box(
        modifier = Modifier
            .fillMaxWidth()
            .height(60.dp),
        contentAlignment = Alignment.Center
    ) {
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .height(48.dp)
                .clip(shape)
                .background(if (running) Color.Transparent else tokens.accent)
                .border(
                    width = if (running) 1.dp else 0.dp,
                    color = if (running) tokens.err else Color.Transparent,
                    shape = shape
                )
                .clickable { if (running) onStopRequest() else onStart() },
            contentAlignment = Alignment.Center
        ) {
            Text(
                text = stringResource(
                    if (running) R.string.home_action_stop else R.string.home_action_start
                ),
                style = MaterialTheme.typography.titleMedium,
                fontWeight = FontWeight.Medium,
                color = if (running) tokens.err else tokens.onAccent
            )
        }
    }
}

// ------------------------------------------------------------------
// 音量卡（D-18）
// ------------------------------------------------------------------

@Composable
private fun VolumeSection(
    state: MainUiState,
    onVolumeChanged: (Int) -> Unit,
    onMuteChanged: (Boolean) -> Unit
) {
    val tokens = LocalMicLinkTokens.current
    // 静音联动：静音开 -> 读数固定「档位 0 · 静音」、点轨置灰（协议 0 = 真静音）
    val displayVolume = if (state.muted) 0 else state.volume
    SectionCard {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(
                text = stringResource(R.string.home_volume_title),
                style = MaterialTheme.typography.titleSmall,
                color = tokens.text1
            )
            Spacer(Modifier.weight(1f))
            Text(
                text = stringResource(
                    R.string.home_volume_reading,
                    displayVolume,
                    volumeDb(displayVolume, stringResource(R.string.home_volume_db_mute))
                ),
                style = MaterialTheme.typography.bodyMedium.copy(
                    fontSize = 14.sp,
                    fontFamily = FontFamily.Monospace
                ),
                fontWeight = FontWeight.Medium,
                color = tokens.text1,
                maxLines = 1
            )
        }
        Spacer(Modifier.height(4.dp))
        HintText(text = stringResource(R.string.home_volume_hint))
        Spacer(Modifier.height(8.dp))
        DotTrack(
            value = displayVolume,
            onValueChange = onVolumeChanged,
            enabled = !state.muted
        )
        Spacer(Modifier.height(4.dp))
        LabeledSwitchRow(
            title = stringResource(R.string.home_mute),
            description = stringResource(R.string.home_mute_desc),
            checked = state.muted,
            onCheckedChange = onMuteChanged
        )
    }
}

/**
 * 协议音量档位 -> dB 语义（手册 §7.2）：0 静音；1-4 每档 -6 dB；5 原样；
 * 6-9 每档 +6 dB。
 */
private fun volumeDb(volume: Int, muteLabel: String): String = when {
    volume <= 0 -> muteLabel
    volume == 5 -> "0 dB"
    volume < 5 -> "-${(5 - volume) * 6} dB"
    else -> "+${(volume - 5) * 6} dB"
}

/** 音源 id -> 当前选中档位名（未知 id 回落「默认」，与 sanitize 行为一致）。 */
@Composable
private fun audioSourceLabel(id: Int): String {
    val option = AudioSourceOption.byId(id)
    val res = option?.labelRes ?: R.string.capture_source_default
    return stringResource(res)
}

/** 组名 / 口令只读展示（等宽字体，便于人工抄写到电脑）。 */
@Composable
private fun GoField(label: String, value: String) {
    val tokens = LocalMicLinkTokens.current
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .heightIn(min = 24.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Text(
            text = label,
            style = MaterialTheme.typography.bodyMedium.copy(fontSize = 13.sp),
            color = tokens.text2,
            modifier = Modifier.width(96.dp)
        )
        Text(
            text = value,
            style = MaterialTheme.typography.bodyMedium.copy(
                fontSize = 14.sp,
                fontFamily = FontFamily.Monospace
            ),
            color = tokens.text1
        )
    }
}

@Preview(showBackground = true)
@Composable
private fun ConnectPagePreview() {
    WomicTheme(mode = ThemeMode.LIGHT) {
        ConnectPage(
            vm = MainViewModel(),
            scrollState = ScrollState(0),
            onStartClicked = {}
        )
    }
}
