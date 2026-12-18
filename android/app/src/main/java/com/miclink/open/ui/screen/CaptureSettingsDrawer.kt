package com.miclink.open.ui.screen

import android.media.AudioDeviceCallback
import android.media.AudioDeviceInfo
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.selectableGroup
import androidx.compose.foundation.selection.toggleable
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.outlined.Close
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.RadioButton
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.miclink.open.AudioDeviceManager
import com.miclink.open.CaptureDeviceChoice
import com.miclink.open.CaptureEffect
import com.miclink.open.CaptureEffectRow
import com.miclink.open.CaptureEffectState
import com.miclink.open.CaptureSheet
import com.miclink.open.CaptureSheetInput
import com.miclink.open.CaptureSourceRow
import com.miclink.open.MainViewModel
import com.miclink.open.MicCaptureService
import com.miclink.open.ui.component.LocalMicLinkTokens
import com.miclink.open.ui.component.PortInputField

/**
 * 04「采集设置」底部抽屉：音源、输入设备（选择 vs 系统实际使用）、系统效果、
 * 调试音、采样率与控制端口。
 *
 * 可见文字与可用性全部来自 [CaptureSheet.screen] 的展示派生；本文件只绘制并
 * 把用户动作交回 [MainViewModel]。系统设备枚举 / 能力查询与旧页面共用
 * [AudioDeviceManager]，不新增第二套采集事实。
 */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun CaptureSettingsDrawer(
    vm: MainViewModel,
    onDismiss: () -> Unit
) {
    val context = LocalContext.current
    val manager = remember(context) { AudioDeviceManager(context) }
    var devices by remember(manager) { mutableStateOf(manager.inputDevices()) }
    val unprocessedSupported = remember(manager) { manager.isUnprocessedSupported() }
    val effectSupport = remember(manager) {
        mapOf(
            CaptureEffect.NOISE_SUPPRESSOR to manager.isNoiseSuppressorAvailable(),
            CaptureEffect.ECHO_CANCELER to manager.isEchoCancelerAvailable(),
            CaptureEffect.GAIN_CONTROL to manager.isGainControlAvailable()
        )
    }
    DisposableEffect(manager) {
        val callback = object : AudioDeviceCallback() {
            override fun onAudioDevicesAdded(addedDevices: Array<out AudioDeviceInfo>?) {
                devices = manager.inputDevices()
            }

            override fun onAudioDevicesRemoved(removedDevices: Array<out AudioDeviceInfo>?) {
                devices = manager.inputDevices()
            }
        }
        manager.registerDeviceCallback(callback)
        onDispose { manager.unregisterDeviceCallback(callback) }
    }

    val state = vm.uiState
    val screen = CaptureSheet.screen(
        CaptureSheetInput(
            capture = state.capture,
            debugTone = state.debugTone,
            running = state.isRunning,
            streaming = state.state == MicCaptureService.STATE_STREAMING && !state.stopping,
            adjusting = state.adjustingCapture,
            stopping = state.stopping,
            devices = devices,
            unprocessedSupported = unprocessedSupported,
            effectSupport = effectSupport,
            confirmedEffects = state.confirmedEffects,
            routedDeviceLabel = state.routedDeviceLabel,
            selectedDeviceLabel = state.selectedMicDeviceLabel,
            controlPortText = state.controlPortText,
            controlPortDropped = state.controlPortDropped,
            negotiatedSampleRate = state.negotiatedSampleRate
        )
    )
    val sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true)

    ModalBottomSheet(
        onDismissRequest = onDismiss,
        sheetState = sheetState
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .verticalScroll(rememberScrollState())
                .padding(horizontal = 16.dp)
                .padding(bottom = 24.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            SheetHeader(screenTitle = screen.title, subtitle = screen.subtitle, onDismiss = onDismiss)

            screen.debugToneBanner?.let { NoticeBanner(text = it, accent = true) }
            screen.adjustingNotice?.let { NoticeBanner(text = it, accent = true) }
            screen.interruptionNotice?.let { NoticeBanner(text = it, accent = false) }

            // ---------------- 音源模式 ----------------
            val selectedSource = screen.sources.firstOrNull { it.selected }?.label
            SheetSection(
                title = "音源模式",
                note = if (screen.debugTone) "调试音生效中" else selectedSource?.let { "当前：$it" }
            ) {
                Column(
                    modifier = Modifier.selectableGroup(),
                    verticalArrangement = Arrangement.spacedBy(2.dp)
                ) {
                    screen.sources.forEach { row ->
                        SourceRadioRow(row = row, onClick = { vm.onAudioSourceChanged(row.id) })
                    }
                }
                screen.sourceNote?.let { HintLine(it) }
            }

            HorizontalDivider(color = LocalMicLinkTokens.current.border)

            // ---------------- 输入设备 ----------------
            SheetSection(title = "输入设备", note = "选择") {
                Column(
                    modifier = Modifier.selectableGroup(),
                    verticalArrangement = Arrangement.spacedBy(2.dp)
                ) {
                    screen.devices.choices.forEach { choice ->
                        DeviceRadioRow(
                            choice = choice,
                            onClick = { vm.onMicDeviceChanged(choice.id, choice.label) }
                        )
                    }
                }
                ActualDeviceRow(actualText = screen.devices.actualText)
                screen.devices.fallbackNote?.let { FallbackNote(it) }
                screen.devices.note?.let { HintLine(it) }
            }

            HorizontalDivider(color = LocalMicLinkTokens.current.border)

            // ---------------- 系统效果 ----------------
            SheetSection(title = "系统效果", note = "选择 · 可用性 · 是否确认") {
                Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    screen.effects.forEach { row ->
                        EffectRow(
                            row = row,
                            onCheckedChange = { checked ->
                                when (row.effect) {
                                    CaptureEffect.NOISE_SUPPRESSOR -> vm.onNoiseSuppressorChanged(checked)
                                    CaptureEffect.ECHO_CANCELER -> vm.onEchoCancelerChanged(checked)
                                    CaptureEffect.GAIN_CONTROL -> vm.onGainControlChanged(checked)
                                }
                            }
                        )
                    }
                }
                HintLine(
                    "效果由手机系统提供，MicLink 只能看到系统是否接受请求。" +
                        "「回声消除」由手机系统处理，不能消除电脑外放引起的回声。"
                )
            }

            HorizontalDivider(color = LocalMicLinkTokens.current.border)

            // ---------------- 调试音 ----------------
            SheetSection(title = "调试音") {
                DebugToneRow(
                    checked = screen.debugTone,
                    label = screen.debugToneLabel,
                    description = screen.debugToneDescription,
                    enabled = screen.debugToneEnabled,
                    onCheckedChange = { vm.onDebugToneChanged(it) }
                )
            }

            HorizontalDivider(color = LocalMicLinkTokens.current.border)

            // ---------------- 连接与采样 ----------------
            SheetSection(title = "连接与采样") {
                val tokens = LocalMicLinkTokens.current
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Text(
                        text = "控制端口",
                        style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp),
                        color = tokens.text1,
                        modifier = Modifier.width(72.dp)
                    )
                    Spacer(Modifier.width(8.dp))
                    PortInputField(
                        value = screen.controlPortValue,
                        onValueChange = { vm.onControlPortTextChanged(it) },
                        enabled = screen.controlPortEditable,
                        isError = screen.controlPortError != null,
                        modifier = Modifier.weight(1f)
                    )
                }
                Text(
                    text = screen.controlPortNote,
                    style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp, lineHeight = 19.sp),
                    color = if (screen.controlPortError != null) tokens.err else tokens.text3
                )
                Spacer(Modifier.height(4.dp))
                Text(
                    text = "采样率",
                    style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp, lineHeight = 19.sp),
                    color = tokens.text3
                )
                Text(
                    text = screen.sampleRateValue,
                    style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp, lineHeight = 22.sp),
                    color = tokens.text1
                )
                Text(
                    text = screen.sampleRateNote,
                    style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp, lineHeight = 19.sp),
                    color = tokens.text3
                )
            }
            Spacer(Modifier.height(8.dp))
        }
    }
}

@Composable
private fun SheetHeader(screenTitle: String, subtitle: String, onDismiss: () -> Unit) {
    val tokens = LocalMicLinkTokens.current
    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.Top
    ) {
        Column(modifier = Modifier.weight(1f)) {
            Text(
                text = "采集设置",
                style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp),
                color = tokens.text3
            )
            Text(
                text = screenTitle,
                style = MaterialTheme.typography.headlineSmall.copy(
                    fontSize = 20.sp,
                    lineHeight = 28.sp,
                    fontWeight = FontWeight.SemiBold
                ),
                color = tokens.text1,
                modifier = Modifier.semantics { heading() }
            )
            Text(
                text = subtitle,
                style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp, lineHeight = 22.sp),
                color = tokens.text2
            )
        }
        IconButton(onClick = onDismiss) {
            Icon(
                imageVector = Icons.Outlined.Close,
                contentDescription = "关闭采集设置",
                tint = tokens.text2
            )
        }
    }
}

@Composable
private fun NoticeBanner(text: String, accent: Boolean) {
    val tokens = LocalMicLinkTokens.current
    val shape = RoundedCornerShape(10.dp)
    Text(
        text = text,
        style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp, lineHeight = 22.sp),
        color = if (accent) tokens.text1 else tokens.text2,
        modifier = Modifier
            .fillMaxWidth()
            .clip(shape)
            .background(if (accent) tokens.accentContainer else tokens.warnContainer)
            .border(1.dp, tokens.border, shape)
            .padding(horizontal = 12.dp, vertical = 10.dp)
    )
}

@Composable
private fun SheetSection(
    title: String,
    note: String? = null,
    content: @Composable ColumnScope.() -> Unit
) {
    val tokens = LocalMicLinkTokens.current
    Column(
        modifier = Modifier.fillMaxWidth(),
        verticalArrangement = Arrangement.spacedBy(6.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.Bottom
        ) {
            Text(
                text = title,
                style = MaterialTheme.typography.bodyMedium.copy(
                    fontSize = 14.sp,
                    fontWeight = FontWeight.SemiBold
                ),
                color = tokens.text1,
                modifier = Modifier.weight(1f)
            )
            if (note != null) {
                Text(
                    text = note,
                    style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp),
                    color = tokens.text3
                )
            }
        }
        content()
    }
}

@Composable
private fun HintLine(text: String) {
    Text(
        text = text,
        style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp, lineHeight = 19.sp),
        color = LocalMicLinkTokens.current.text3
    )
}

@Composable
private fun SourceRadioRow(row: CaptureSourceRow, onClick: () -> Unit) {
    val tokens = LocalMicLinkTokens.current
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .heightIn(min = 44.dp)
            .selectable(
                selected = row.selected,
                enabled = row.enabled,
                role = Role.RadioButton,
                onClick = onClick
            )
            .padding(vertical = 2.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        RadioButton(selected = row.selected, onClick = null, enabled = row.enabled)
        Spacer(Modifier.width(4.dp))
        Column(modifier = Modifier.weight(1f)) {
            Text(
                text = row.label,
                style = MaterialTheme.typography.bodyMedium.copy(
                    fontSize = 14.sp,
                    fontWeight = if (row.selected) FontWeight.SemiBold else FontWeight.Normal
                ),
                color = if (row.enabled) tokens.text1 else tokens.text3
            )
            Text(
                text = row.description,
                style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp, lineHeight = 18.sp),
                color = if (row.enabled) tokens.text3 else tokens.text3.copy(alpha = 0.7f)
            )
        }
    }
}

@Composable
private fun DeviceRadioRow(choice: CaptureDeviceChoice, onClick: () -> Unit) {
    val tokens = LocalMicLinkTokens.current
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .heightIn(min = 44.dp)
            .selectable(
                selected = choice.selected,
                enabled = choice.enabled,
                role = Role.RadioButton,
                onClick = onClick
            )
            .padding(vertical = 2.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        RadioButton(selected = choice.selected, onClick = null, enabled = choice.enabled)
        Spacer(Modifier.width(4.dp))
        Column(modifier = Modifier.weight(1f)) {
            Text(
                text = choice.label,
                style = MaterialTheme.typography.bodyMedium.copy(
                    fontSize = 14.sp,
                    fontWeight = if (choice.selected) FontWeight.SemiBold else FontWeight.Normal
                ),
                color = if (choice.enabled || choice.selected) tokens.text1 else tokens.text3
            )
            if (choice.detail != null) {
                Text(
                    text = choice.detail,
                    style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp, lineHeight = 18.sp),
                    color = tokens.text3
                )
            }
        }
    }
}

@Composable
private fun ActualDeviceRow(actualText: String) {
    val tokens = LocalMicLinkTokens.current
    val shape = RoundedCornerShape(10.dp)
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .clip(shape)
            .background(tokens.bgSunken)
            .border(1.dp, tokens.border, shape)
            .padding(horizontal = 12.dp, vertical = 9.dp)
            .semantics(mergeDescendants = true) {},
        verticalArrangement = Arrangement.spacedBy(1.dp)
    ) {
        Text(
            text = "系统实际使用",
            style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp, lineHeight = 18.sp),
            color = tokens.text3
        )
        Text(
            text = actualText,
            style = MaterialTheme.typography.bodyMedium.copy(
                fontSize = 14.sp,
                lineHeight = 21.sp,
                fontWeight = FontWeight.SemiBold
            ),
            color = tokens.text1
        )
    }
}

@Composable
private fun FallbackNote(text: String) {
    val tokens = LocalMicLinkTokens.current
    val shape = RoundedCornerShape(8.dp)
    Text(
        text = text,
        style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp, lineHeight = 22.sp),
        color = tokens.text1,
        modifier = Modifier
            .fillMaxWidth()
            .clip(shape)
            .background(tokens.warnContainer)
            .padding(horizontal = 12.dp, vertical = 9.dp)
    )
}

@Composable
private fun EffectRow(row: CaptureEffectRow, onCheckedChange: (Boolean) -> Unit) {
    val tokens = LocalMicLinkTokens.current
    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Column(modifier = Modifier.weight(1f)) {
            Text(
                text = row.title,
                style = MaterialTheme.typography.bodyMedium.copy(
                    fontSize = 14.sp,
                    fontWeight = FontWeight.SemiBold
                ),
                color = if (row.state == CaptureEffectState.UNSUPPORTED) tokens.text3 else tokens.text1
            )
            Text(
                text = row.description,
                style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp, lineHeight = 18.sp),
                color = tokens.text3
            )
            Text(
                text = row.statusText,
                style = MaterialTheme.typography.bodySmall.copy(
                    fontSize = 12.sp,
                    lineHeight = 18.sp,
                    fontWeight = if (row.state == CaptureEffectState.CONFIRMED) {
                        FontWeight.SemiBold
                    } else {
                        FontWeight.Normal
                    }
                ),
                color = when (row.state) {
                    CaptureEffectState.CONFIRMED -> tokens.ok
                    CaptureEffectState.SELECTED_UNCONFIRMED -> tokens.warn
                    else -> tokens.text3
                }
            )
        }
        Spacer(Modifier.width(8.dp))
        Switch(
            checked = row.checked,
            onCheckedChange = onCheckedChange,
            enabled = row.enabled
        )
    }
}

@Composable
private fun DebugToneRow(
    checked: Boolean,
    label: String,
    description: String,
    enabled: Boolean,
    onCheckedChange: (Boolean) -> Unit
) {
    val tokens = LocalMicLinkTokens.current
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .heightIn(min = 48.dp)
            .toggleable(
                value = checked,
                enabled = enabled,
                role = Role.Switch,
                onValueChange = onCheckedChange
            )
            .padding(vertical = 4.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Column(modifier = Modifier.weight(1f)) {
            Text(
                text = label,
                style = MaterialTheme.typography.bodyMedium.copy(
                    fontSize = 14.sp,
                    fontWeight = FontWeight.SemiBold
                ),
                color = if (enabled || checked) tokens.text1 else tokens.text3
            )
            Text(
                text = description,
                style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp, lineHeight = 19.sp),
                color = tokens.text3
            )
        }
        Spacer(Modifier.width(8.dp))
        Switch(checked = checked, onCheckedChange = null, enabled = enabled)
    }
}
