package com.miclink.open.ui.screen

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.ScrollState
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsFocusedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.selection.toggleable
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.outlined.VolumeOff
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.KeyEventType
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.onPreviewKeyEvent
import androidx.compose.ui.input.key.type
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.miclink.open.DirectHandoff
import com.miclink.open.MainViewModel
import com.miclink.open.TransmitMeter
import com.miclink.open.TransmitMute
import com.miclink.open.TransmitPhase
import com.miclink.open.TransmitRailNode
import com.miclink.open.TransmitRailState
import com.miclink.open.TransmitScreen
import com.miclink.open.TransmitTurn
import com.miclink.open.TransmitVolume
import com.miclink.open.copyPlainText
import com.miclink.open.ui.component.LocalMicLinkTokens
import com.miclink.open.ui.component.calmFocusRing
import com.miclink.open.ui.component.calmFocusRingVisual
import com.miclink.open.stepVolume
import kotlin.math.roundToInt

/**
 * 04「安静助手」发射态：接力句 + 四站进度 + 两条同尺电平 + 推流音量 / 发送静音 + 唯一主操作。
 *
 * 所有文字、读数、禁用与「轮到谁」都来自 [Transmit.screen] 的展示派生；本文件只绘制。
 * Wi-Fi 地址交接与无线直连组名 / 口令交接卡在这里呈现；底部入口打开 04 的辅助
 * 抽屉（采集设置 / 本次连接 / 排查 / 帮助），不把主界面变成设置树。错误现场的
 * 原始错误码只进「排查」，主界面保留事实、可能原因、下一步与入口。
 */
@Composable
fun TransmitPage(
    vm: MainViewModel,
    screen: TransmitScreen,
    scrollState: ScrollState,
    onStartClicked: () -> Unit,
    onStopRequested: () -> Unit,
    onOpenCaptureSettings: (FocusRequester) -> Unit = {},
    onOpenConnection: (FocusRequester) -> Unit = {},
    onOpenTroubleshooting: (FocusRequester) -> Unit = {},
    onOpenHelp: (FocusRequester) -> Unit = {},
    modifier: Modifier = Modifier
) {
    val tokens = LocalMicLinkTokens.current
    Column(modifier = modifier.fillMaxSize()) {
        Column(
            modifier = Modifier
                .weight(1f)
                .verticalScroll(scrollState)
                .padding(horizontal = 16.dp)
                .padding(top = 14.dp, bottom = 12.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            EyebrowRow(screen)
            Text(
                text = screen.title,
                style = MaterialTheme.typography.headlineSmall.copy(
                    fontSize = 28.sp,
                    lineHeight = 37.sp,
                    fontWeight = FontWeight.SemiBold
                ),
                color = tokens.text1,
                modifier = Modifier.semantics {
                    heading()
                    liveRegion = LiveRegionMode.Polite
                }
            )
            if (screen.phase == TransmitPhase.ERROR) {
                ErrorCard(screen = screen, onOpenTroubleshooting = onOpenTroubleshooting)
                QuietButton(
                    label = "回到准备，不重新开始",
                    onClick = { vm.returnToPreparation() },
                    modifier = Modifier.fillMaxWidth()
                )
                AuxEntryRow(
                    entries = listOf(
                        "采集设置" to onOpenCaptureSettings,
                        "本次连接" to onOpenConnection,
                        "帮助" to onOpenHelp
                    )
                )
            } else {
                RelayNextRow(screen)
                if (screen.showMainBody) {
                    if (screen.rail.isNotEmpty()) {
                        ProgressRail(screen.rail)
                    }
                    if (screen.wifiAddress != null) {
                        WifiHandoffCard(
                            screen = screen,
                            onCopied = { message -> vm.onMessage(message) }
                        )
                    }
                    if (screen.directHandoff != null) {
                        DirectHandoffCard(
                            handoff = screen.directHandoff,
                            onCopied = { message -> vm.onMessage(message) },
                            onReread = { vm.requestDirectReread() }
                        )
                    }
                    MeterSection(screen)
                    VolumeControl(
                        volume = screen.volume,
                        mute = screen.mute,
                        onVolumeChanged = { vm.onVolumeChanged(it) },
                        onMuteChanged = { vm.onMuteChanged(it) }
                    )
                    Spacer(Modifier.height(2.dp))
                    AuxEntryRow(
                        entries = listOf(
                            "采集设置" to onOpenCaptureSettings,
                            "本次连接" to onOpenConnection,
                            "排查" to onOpenTroubleshooting
                        )
                    )
                }
            }
        }
        HorizontalDivider(color = tokens.border)
        TransmitDock(
            screen = screen,
            onStartClicked = onStartClicked,
            onStopRequested = onStopRequested
        )
    }
}

// ------------------------------------------------------------------
// 接力句
// ------------------------------------------------------------------

@Composable
private fun EyebrowRow(screen: TransmitScreen) {
    val tokens = LocalMicLinkTokens.current
    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.Top
    ) {
        Text(
            text = buildString {
                append(screen.eyebrowState)
                screen.eyebrowMeta?.let { append(" · ").append(it) }
            },
            style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp, lineHeight = 18.sp),
            color = tokens.text3,
            modifier = Modifier.weight(1f)
        )
        if (screen.timerText != null) {
            Text(
                text = screen.timerText,
                style = MaterialTheme.typography.bodySmall.copy(
                    fontSize = 12.sp,
                    fontFamily = FontFamily.SansSerif
                ),
                color = tokens.text3
            )
        }
    }
}

@Composable
private fun RelayNextRow(screen: TransmitScreen) {
    val tokens = LocalMicLinkTokens.current
    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.Top
    ) {
        TurnPill(screen.turn)
        Spacer(Modifier.width(8.dp))
        Text(
            text = screen.nextText,
            style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp, lineHeight = 23.sp),
            color = tokens.text2,
            modifier = Modifier.weight(1f)
        )
    }
}

@Composable
private fun TurnPill(turn: TransmitTurn) {
    val tokens = LocalMicLinkTokens.current
    val bg = if (turn.neutral) tokens.bgSunken else tokens.accentContainer
    val fg = if (turn.neutral) tokens.text2 else tokens.accentText
    Row(
        modifier = Modifier
            .clip(RoundedCornerShape(50))
            .background(bg)
            .padding(horizontal = 8.dp, vertical = 2.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Box(
            modifier = Modifier
                .size(5.dp)
                .clip(CircleShape)
                .background(if (turn.neutral) tokens.text3 else tokens.accent)
        )
        Spacer(Modifier.width(5.dp))
        Text(
            text = turn.label,
            style = MaterialTheme.typography.bodyMedium.copy(
                fontSize = 14.sp,
                lineHeight = 20.sp,
                fontWeight = FontWeight.SemiBold
            ),
            color = fg,
            maxLines = 1
        )
    }
}

// ------------------------------------------------------------------
// 四站进度：启动 → 等电脑 → 已连上 → 有声
// ------------------------------------------------------------------

@Composable
private fun ProgressRail(rail: List<TransmitRailNode>) {
    val tokens = LocalMicLinkTokens.current
    val description = "采集进度：" + rail.joinToString("，") { node ->
        node.label + when (node.state) {
            TransmitRailState.DONE -> "已到达"
            TransmitRailState.CURRENT -> "当前"
            TransmitRailState.PENDING -> "未到"
        }
    }
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .padding(top = 2.dp)
            .semantics(mergeDescendants = true) { contentDescription = description },
        verticalAlignment = Alignment.Top
    ) {
        rail.forEachIndexed { index, node ->
            RailNode(node)
            if (index < rail.lastIndex) {
                val done = node.state == TransmitRailState.DONE
                Box(
                    modifier = Modifier
                        .weight(1f)
                        .padding(top = 6.dp, start = 2.dp, end = 2.dp)
                        .height(1.dp)
                        .background(if (done) tokens.text3 else tokens.border)
                )
            }
        }
    }
}

@Composable
private fun RailNode(node: TransmitRailNode) {
    val tokens = LocalMicLinkTokens.current
    val labelColor = when (node.state) {
        TransmitRailState.CURRENT -> tokens.text1
        TransmitRailState.DONE -> tokens.text2
        TransmitRailState.PENDING -> tokens.text3
    }
    Column(
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(5.dp)
    ) {
        Box(
            modifier = Modifier.size(14.dp),
            contentAlignment = Alignment.Center
        ) {
            when (node.state) {
                TransmitRailState.CURRENT -> {
                    Box(
                        modifier = Modifier
                            .size(14.dp)
                            .clip(CircleShape)
                            .background(tokens.accentContainer)
                    )
                    Box(
                        modifier = Modifier
                            .size(8.dp)
                            .clip(CircleShape)
                            .background(tokens.accent)
                    )
                }
                TransmitRailState.DONE -> Box(
                    modifier = Modifier
                        .size(8.dp)
                        .clip(CircleShape)
                        .background(tokens.text3)
                )
                TransmitRailState.PENDING -> Box(
                    modifier = Modifier
                        .size(8.dp)
                        .clip(CircleShape)
                        .border(1.5.dp, tokens.text3, CircleShape)
                )
            }
        }
        Text(
            text = node.label,
            style = MaterialTheme.typography.bodySmall.copy(
                fontSize = 12.sp,
                fontWeight = if (node.state == TransmitRailState.CURRENT) FontWeight.SemiBold else FontWeight.Normal
            ),
            color = labelColor,
            maxLines = 1
        )
    }
}

// ------------------------------------------------------------------
// Wi-Fi 等待交接
// ------------------------------------------------------------------

@Composable
private fun WifiHandoffCard(screen: TransmitScreen, onCopied: (String) -> Unit) {
    val tokens = LocalMicLinkTokens.current
    val context = LocalContext.current
    val shape = RoundedCornerShape(12.dp)
    val address = screen.wifiAddress ?: "—"
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .clip(shape)
            .background(tokens.bgSunken)
            .border(1.dp, tokens.border, shape)
            .padding(horizontal = 14.dp, vertical = 12.dp),
        verticalArrangement = Arrangement.spacedBy(6.dp)
    ) {
        Text(
            text = "在电脑的 MicLink 里选「Wi-Fi」，填这个地址",
            style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp, lineHeight = 19.sp),
            color = tokens.text2
        )
        Text(
            text = address,
            style = MaterialTheme.typography.headlineSmall.copy(
                fontSize = 24.sp,
                lineHeight = 31.sp,
                fontWeight = FontWeight.SemiBold,
                fontFamily = FontFamily.SansSerif
            ),
            color = tokens.text1
        )
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Text(
                text = "控制端口",
                style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp),
                color = tokens.text3
            )
            Spacer(Modifier.width(8.dp))
            Text(
                text = screen.wifiPort ?: "—",
                style = MaterialTheme.typography.bodyMedium.copy(
                    fontSize = 14.sp,
                    fontWeight = FontWeight.SemiBold,
                    fontFamily = FontFamily.SansSerif
                ),
                color = tokens.text1
            )
            Spacer(Modifier.weight(1f))
            val canCopy = address != "—"
            Text(
                text = "复制地址",
                style = MaterialTheme.typography.bodyMedium.copy(
                    fontSize = 14.sp,
                    fontWeight = FontWeight.SemiBold
                ),
                color = if (canCopy) tokens.accentText else tokens.text3,
                modifier = Modifier
                    .calmFocusRing(8.dp, enabled = canCopy)
                    .clip(RoundedCornerShape(8.dp))
                    .clickable(enabled = canCopy) {
                        val copied = copyPlainText(context, "MicLink 本机地址", address)
                        onCopied(
                            if (copied) "已复制地址" else "复制没有成功：系统剪贴板拒绝了这次写入"
                        )
                    }
                    .padding(horizontal = 6.dp, vertical = 6.dp)
            )
        }
        Text(
            text = "端口在电脑的「更多连接设置」里；电脑上的媒体端口留空即可。",
            style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp, lineHeight = 19.sp),
            color = tokens.text3
        )
    }
}

// ------------------------------------------------------------------
// 无线直连等待交接：组名 / 口令（可显示/隐藏）+ 复制 / 缺失时指引与再读取
// ------------------------------------------------------------------

@Composable
private fun DirectHandoffCard(
    handoff: DirectHandoff,
    onCopied: (String) -> Unit,
    onReread: () -> Unit
) {
    val tokens = LocalMicLinkTokens.current
    val context = LocalContext.current
    val shape = RoundedCornerShape(12.dp)
    // 显示/隐藏只是本次界面的瞬态；换组或口令更新后回到隐藏。
    var passphraseVisible by remember(handoff.groupName, handoff.passphrase) { mutableStateOf(false) }
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .clip(shape)
            .background(tokens.bgSunken)
            .border(1.dp, tokens.border, shape)
            .padding(horizontal = 14.dp, vertical = 12.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        Text(
            text = handoff.intro,
            style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp, lineHeight = 19.sp),
            color = tokens.text2
        )
        if (handoff.bandHint.isNotBlank()) {
            Text(
                text = handoff.bandHint,
                style = MaterialTheme.typography.bodySmall.copy(
                    fontSize = 12.sp,
                    lineHeight = 19.sp
                ),
                color = tokens.text2
            )
        }
        DirectHandoffValueRow(label = "组名", value = handoff.groupName)
        if (handoff.passphrase != null) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(
                    text = "口令",
                    style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp),
                    color = tokens.text3,
                    modifier = Modifier.width(40.dp)
                )
                Text(
                    text = if (passphraseVisible) handoff.passphrase else "••••••••",
                    style = MaterialTheme.typography.headlineSmall.copy(
                        fontSize = 20.sp,
                        lineHeight = 27.sp,
                        fontWeight = FontWeight.SemiBold,
                        fontFamily = FontFamily.SansSerif
                    ),
                    color = tokens.text1,
                    modifier = Modifier.weight(1f)
                )
                TextButton(
                    onClick = { passphraseVisible = !passphraseVisible },
                    contentPadding = PaddingValues(horizontal = 8.dp, vertical = 0.dp),
                    modifier = Modifier
                        .calmFocusRing(8.dp)
                        .semantics {
                            stateDescription = if (passphraseVisible) "口令已显示" else "口令已隐藏"
                        }
                ) {
                    Text(
                        text = if (passphraseVisible) "隐藏" else "显示",
                        style = MaterialTheme.typography.bodyMedium.copy(
                            fontSize = 14.sp,
                            fontWeight = FontWeight.SemiBold
                        ),
                        color = tokens.accentText,
                        modifier = Modifier.semantics {
                            contentDescription = if (passphraseVisible) "隐藏口令" else "显示口令"
                        }
                    )
                }
            }
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(
                    text = handoff.passphraseFoot.orEmpty(),
                    style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp, lineHeight = 19.sp),
                    color = tokens.text3,
                    modifier = Modifier.weight(1f)
                )
                Spacer(Modifier.width(8.dp))
                TextButton(
                    onClick = {
                        val passphrase = handoff.passphrase ?: return@TextButton
                        val text = "组名：${handoff.groupName}\n口令：$passphrase"
                        val copied = copyPlainText(context, "MicLink 无线直连组信息", text)
                        onCopied(
                            if (copied) "已复制组名和口令" else "复制没有成功：系统剪贴板拒绝了这次写入"
                        )
                    },
                    modifier = Modifier.calmFocusRing(8.dp),
                    contentPadding = PaddingValues(horizontal = 8.dp, vertical = 0.dp)
                ) {
                    Text(
                        text = handoff.copyLabel.orEmpty(),
                        style = MaterialTheme.typography.bodyMedium.copy(
                            fontSize = 14.sp,
                            fontWeight = FontWeight.SemiBold
                        ),
                        color = tokens.accentText
                    )
                }
            }
        } else if (handoff.missing != null) {
            val missing = handoff.missing
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(
                    text = "口令",
                    style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp),
                    color = tokens.text3,
                    modifier = Modifier.width(40.dp)
                )
                Text(
                    text = missing.fact,
                    style = MaterialTheme.typography.bodyMedium.copy(
                        fontSize = 14.sp,
                        lineHeight = 22.sp,
                        fontWeight = FontWeight.SemiBold
                    ),
                    color = tokens.warn
                )
            }
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(9.dp))
                    .background(tokens.accentContainer)
                    .padding(horizontal = 12.dp, vertical = 8.dp),
                verticalArrangement = Arrangement.spacedBy(2.dp)
            ) {
                Text(
                    text = missing.guidance,
                    style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp, lineHeight = 23.sp),
                    color = tokens.text1
                )
                TextButton(
                    onClick = onReread,
                    modifier = Modifier.calmFocusRing(8.dp),
                    contentPadding = PaddingValues(horizontal = 0.dp, vertical = 0.dp)
                ) {
                    Text(
                        text = missing.rereadLabel,
                        style = MaterialTheme.typography.bodyMedium.copy(
                            fontSize = 14.sp,
                            fontWeight = FontWeight.SemiBold
                        ),
                        color = tokens.accentText
                    )
                }
            }
        }
        Text(
            text = handoff.footNote,
            style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp, lineHeight = 19.sp),
            color = tokens.text3
        )
    }
}

@Composable
private fun DirectHandoffValueRow(label: String, value: String) {
    val tokens = LocalMicLinkTokens.current
    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Text(
            text = label,
            style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp),
            color = tokens.text3,
            modifier = Modifier.width(40.dp)
        )
        Text(
            text = value,
            style = MaterialTheme.typography.headlineSmall.copy(
                fontSize = 20.sp,
                lineHeight = 27.sp,
                fontWeight = FontWeight.SemiBold,
                fontFamily = FontFamily.SansSerif
            ),
            color = tokens.text1,
            modifier = Modifier.weight(1f)
        )
    }
}

// ------------------------------------------------------------------
// 两条同尺电平
// ------------------------------------------------------------------

@Composable
private fun MeterSection(screen: TransmitScreen) {
    val tokens = LocalMicLinkTokens.current
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .padding(top = 2.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.Bottom
        ) {
            Text(
                text = "声音到哪儿了",
                style = MaterialTheme.typography.bodyMedium.copy(
                    fontSize = 14.sp,
                    fontWeight = FontWeight.SemiBold
                ),
                color = tokens.text1,
                modifier = Modifier.weight(1f)
            )
            Text(
                text = "采集为主 · 发送随推流变化",
                style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp),
                color = tokens.text3
            )
        }
        MeterBlock(meter = screen.collect, primary = true)
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .padding(top = 2.dp)
                .height(1.dp)
                .background(tokens.border)
        )
        MeterBlock(meter = screen.send, primary = false)
    }
}

@Composable
private fun MeterBlock(meter: TransmitMeter, primary: Boolean) {
    val tokens = LocalMicLinkTokens.current
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .semantics(mergeDescendants = true) { contentDescription = meter.accessibleText },
        verticalArrangement = Arrangement.spacedBy(5.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.Bottom
        ) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text(
                    text = meter.title,
                    style = MaterialTheme.typography.bodyMedium.copy(
                        fontSize = 14.sp,
                        fontWeight = FontWeight.SemiBold
                    ),
                    color = tokens.text1
                )
                Spacer(Modifier.width(6.dp))
                Text(
                    text = meter.tag,
                    style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp),
                    color = tokens.text3,
                    modifier = Modifier
                        .border(1.dp, tokens.border, RoundedCornerShape(50))
                        .padding(horizontal = 7.dp, vertical = 1.dp)
                )
            }
            Spacer(Modifier.weight(1f))
            Text(
                text = meter.valueText,
                style = MaterialTheme.typography.headlineSmall.copy(
                    fontSize = if (primary) 24.sp else 16.sp,
                    lineHeight = if (primary) 27.sp else 22.sp,
                    fontWeight = FontWeight.SemiBold,
                    fontFamily = FontFamily.SansSerif
                ),
                color = tokens.text1
            )
            Spacer(Modifier.width(4.dp))
            Text(
                text = meter.unit,
                style = MaterialTheme.typography.bodySmall.copy(
                    fontSize = 12.sp,
                    fontFamily = FontFamily.SansSerif
                ),
                color = if (meter.valueText == "—") tokens.text3.copy(alpha = 0.6f) else tokens.text3
            )
            if (meter.flag != null) {
                Spacer(Modifier.width(6.dp))
                Text(
                    text = meter.flag,
                    style = MaterialTheme.typography.bodySmall.copy(
                        fontSize = 12.sp,
                        fontWeight = FontWeight.SemiBold
                    ),
                    color = tokens.accentText,
                    modifier = Modifier
                        .clip(RoundedCornerShape(4.dp))
                        .background(tokens.accentContainer)
                        .padding(horizontal = 5.dp, vertical = 1.dp)
                )
            }
        }
        MeterTrack(fill = meter.fill, peak = meter.peak, send = !primary)
        Row(modifier = Modifier.fillMaxWidth()) {
            Text(
                text = meter.foot,
                style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp, lineHeight = 18.sp),
                color = tokens.text3,
                modifier = Modifier.weight(1f)
            )
            Text(
                text = "−60 → 0 dBFS",
                style = MaterialTheme.typography.bodySmall.copy(
                    fontSize = 12.sp,
                    lineHeight = 18.sp,
                    fontFamily = FontFamily.SansSerif
                ),
                color = tokens.text3,
                textAlign = TextAlign.End
            )
        }
    }
}

/** 两条表共用的 −60…0 dBFS 轨道：10% 网格、−18…−6 常用区间、推流后填充与峰值线。 */
@Composable
private fun MeterTrack(fill: Float, peak: Float?, send: Boolean) {
    val tokens = LocalMicLinkTokens.current
    val shape = RoundedCornerShape(3.dp)
    val trackBg = tokens.bgSunken
    val border = tokens.border
    val zone = tokens.ok.copy(alpha = 0.16f)
    val fillColor = if (send) tokens.ok else tokens.text1
    val peakColor = tokens.accent
    Canvas(
        modifier = Modifier
            .fillMaxWidth()
            .height(14.dp)
            .clip(shape)
    ) {
        val w = size.width
        val h = size.height
        val corner = CornerRadius(3.dp.toPx(), 3.dp.toPx())
        drawRoundRect(color = trackBg, cornerRadius = corner, size = size)
        // 常用区间：−18…−6 dBFS（70%…90%）。
        drawRect(
            color = zone,
            topLeft = Offset(w * 0.70f, 0f),
            size = Size(w * 0.20f, h)
        )
        // 10% 网格；完整范围固定为 −60…0 dBFS。
        for (i in 1..9) {
            val x = w * i / 10f
            drawLine(
                color = border,
                start = Offset(x, 0f),
                end = Offset(x, h),
                strokeWidth = 1.dp.toPx() * 0.6f
            )
        }
        val clampedFill = fill.coerceIn(0f, 1f)
        if (clampedFill > 0f) {
            drawRoundRect(
                color = fillColor,
                cornerRadius = corner,
                size = Size(w * clampedFill, h)
            )
        }
        if (peak != null) {
            val x = (w * peak.coerceIn(0f, 1f)).coerceIn(1.dp.toPx(), w - 1.dp.toPx())
            drawLine(
                color = peakColor,
                start = Offset(x, 0f),
                end = Offset(x, h),
                strokeWidth = 2.dp.toPx()
            )
        }
        drawRoundRect(
            color = border,
            cornerRadius = corner,
            size = size,
            style = Stroke(width = 1.dp.toPx())
        )
    }
}

// ------------------------------------------------------------------
// 推流音量 0–9 档 + 发送静音
// ------------------------------------------------------------------

@Composable
private fun VolumeControl(
    volume: TransmitVolume,
    mute: TransmitMute,
    onVolumeChanged: (Int) -> Unit,
    onMuteChanged: (Boolean) -> Unit
) {
    val tokens = LocalMicLinkTokens.current
    val sliderInteraction = remember { MutableInteractionSource() }
    val sliderFocused by sliderInteraction.collectIsFocusedAsState()
    Column(modifier = Modifier.fillMaxWidth()) {
        HorizontalDivider(color = tokens.border)
        Spacer(Modifier.height(10.dp))
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.Bottom
        ) {
            Text(
                text = "推流音量",
                style = MaterialTheme.typography.bodyMedium.copy(
                    fontSize = 14.sp,
                    fontWeight = FontWeight.SemiBold
                ),
                color = tokens.text1
            )
            Spacer(Modifier.width(6.dp))
            Text(
                text = "每档 6 dB",
                style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp),
                color = tokens.text3
            )
            Spacer(Modifier.weight(1f))
            Text(
                text = volume.label,
                style = MaterialTheme.typography.bodyMedium.copy(
                    fontSize = 14.sp,
                    fontFamily = FontFamily.SansSerif
                ),
                color = tokens.text2
            )
        }
        Slider(
            value = volume.value.toFloat(),
            onValueChange = { onVolumeChanged(it.roundToInt()) },
            valueRange = 0f..9f,
            steps = 8,
            enabled = volume.enabled,
            interactionSource = sliderInteraction,
            modifier = Modifier
                .fillMaxWidth()
                .calmFocusRingVisual(sliderFocused, 24.dp)
                .onPreviewKeyEvent { event ->
                    if (!volume.enabled || event.type != KeyEventType.KeyDown) {
                        return@onPreviewKeyEvent false
                    }
                    val delta = when (event.key) {
                        Key.DirectionLeft, Key.DirectionDown -> -1
                        Key.DirectionRight, Key.DirectionUp -> 1
                        Key.PageDown -> -2
                        Key.PageUp -> 2
                        else -> 0
                    }
                    if (delta == 0) {
                        false
                    } else {
                        onVolumeChanged(stepVolume(volume.value, delta))
                        true
                    }
                }
                .semantics(mergeDescendants = true) {
                    // 读屏名称里带当前档位与增益；stateDescription 同时供读屏作为状态播报。
                    contentDescription = "推流音量，${volume.label}"
                    stateDescription = volume.label
                },
            colors = SliderDefaults.colors(
                thumbColor = tokens.text1,
                activeTrackColor = tokens.text1,
                inactiveTrackColor = tokens.border,
                activeTickColor = tokens.bgSunken,
                inactiveTickColor = tokens.bgSunken,
                disabledThumbColor = tokens.text3,
                disabledActiveTrackColor = tokens.border,
                disabledInactiveTrackColor = tokens.border,
                disabledActiveTickColor = tokens.bgSunken,
                disabledInactiveTickColor = tokens.bgSunken
            )
        )
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Text(
                text = "0 · 不发送",
                style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp),
                color = tokens.text3
            )
            Spacer(Modifier.weight(1f))
            Text(
                text = "5 · 原样",
                style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp),
                color = tokens.text3
            )
            Spacer(Modifier.weight(1f))
            Text(
                text = "9 · +24 dB",
                style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp),
                color = tokens.text3,
                textAlign = TextAlign.End
            )
        }
        Spacer(Modifier.height(10.dp))
        MuteToggle(mute = mute, onMuteChanged = onMuteChanged)
        Spacer(Modifier.height(6.dp))
        Text(
            text = "发送静音只停送出的声音：采集和连接照常继续。推流音量调到 0 档时，电脑同样听不到。",
            style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp, lineHeight = 22.sp),
            color = tokens.text3
        )
    }
}

@Composable
private fun MuteToggle(mute: TransmitMute, onMuteChanged: (Boolean) -> Unit) {
    val tokens = LocalMicLinkTokens.current
    val shape = RoundedCornerShape(12.dp)
    val active = mute.muted && mute.enabled
    val borderColor = when {
        active -> tokens.accent
        mute.enabled -> tokens.border
        else -> tokens.border
    }
    val contentColor = when {
        !mute.enabled -> tokens.text3
        active -> tokens.accentText
        else -> tokens.text1
    }
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .heightIn(min = 44.dp)
            .calmFocusRing(12.dp, enabled = mute.enabled)
            .clip(shape)
            .background(if (active) tokens.accentContainer else Color.Transparent)
            .border(1.dp, borderColor, shape)
            .toggleable(
                value = mute.muted,
                enabled = mute.enabled,
                role = Role.Switch,
                onValueChange = onMuteChanged
            )
            .padding(horizontal = 12.dp, vertical = 10.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Icon(
            imageVector = Icons.AutoMirrored.Outlined.VolumeOff,
            contentDescription = null,
            tint = contentColor,
            modifier = Modifier.size(18.dp)
        )
        Spacer(Modifier.width(8.dp))
        Text(
            text = "发送静音",
            style = MaterialTheme.typography.bodyMedium.copy(
                fontSize = 14.sp,
                fontWeight = FontWeight.SemiBold
            ),
            color = contentColor,
            modifier = Modifier.weight(1f)
        )
        Text(
            text = mute.stateText,
            style = MaterialTheme.typography.bodySmall.copy(
                fontSize = 12.sp,
                fontWeight = if (active) FontWeight.SemiBold else FontWeight.Normal
            ),
            color = if (active) tokens.accent else tokens.text3
        )
    }
}

// ------------------------------------------------------------------
// 错误现场
// ------------------------------------------------------------------

@Composable
private fun ErrorCard(screen: TransmitScreen, onOpenTroubleshooting: (FocusRequester) -> Unit) {
    val tokens = LocalMicLinkTokens.current
    val shape = RoundedCornerShape(12.dp)
    val troubleshootTrigger = remember { FocusRequester() }
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .clip(shape)
            .background(tokens.errContainer)
            .border(1.dp, tokens.border, shape)
            .padding(horizontal = 14.dp, vertical = 12.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        // 事实：发生了什么。
        Text(
            text = screen.errorFact.orEmpty(),
            style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp, lineHeight = 23.sp),
            color = tokens.text1,
            modifier = Modifier.semantics { liveRegion = LiveRegionMode.Polite }
        )
        // 可能原因：明确标注「可能」，无法判断时不猜。
        if (screen.errorCauses != null) {
            Text(
                text = "可能原因",
                style = MaterialTheme.typography.bodySmall.copy(
                    fontSize = 12.sp,
                    fontWeight = FontWeight.SemiBold
                ),
                color = tokens.text3
            )
            Text(
                text = screen.errorCauses,
                style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp, lineHeight = 23.sp),
                color = tokens.text2
            )
        }
        // 下一步：轮到谁、做什么。
        Row(verticalAlignment = Alignment.Top) {
            TurnPill(screen.turn)
            Spacer(Modifier.width(8.dp))
            Text(
                text = screen.nextText,
                style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp, lineHeight = 23.sp),
                color = tokens.text2,
                modifier = Modifier.weight(1f)
            )
        }
        // 原始错误码与技术细节只在「排查」；这里是通往它的入口。
        Box(
            modifier = Modifier
                .heightIn(min = 44.dp)
                .focusRequester(troubleshootTrigger)
                .calmFocusRing(10.dp)
                .clickable(role = Role.Button) { onOpenTroubleshooting(troubleshootTrigger) }
                .padding(horizontal = 2.dp),
            contentAlignment = Alignment.CenterStart
        ) {
            Text(
                text = "去「排查」看详情",
                style = MaterialTheme.typography.bodyMedium.copy(
                    fontSize = 14.sp,
                    fontWeight = FontWeight.SemiBold
                ),
                color = tokens.accentText
            )
        }
    }
}

/**
 * 页面底部的轻量辅助入口（采集设置 / 本次连接 / 帮助）。
 * 每个入口各自持有触发焦点：关闭抽屉后焦点回到点开的那个入口。
 */
@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun AuxEntryRow(entries: List<Pair<String, (FocusRequester) -> Unit>>) {
    FlowRow(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(8.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        entries.forEach { (label, onOpen) ->
            val trigger = remember(label) { FocusRequester() }
            QuietButton(
                label = label,
                onClick = { onOpen(trigger) },
                modifier = Modifier
                    .focusRequester(trigger)
            )
        }
    }
}

@Composable
private fun QuietButton(label: String, onClick: () -> Unit, modifier: Modifier = Modifier) {
    val tokens = LocalMicLinkTokens.current
    val shape = RoundedCornerShape(12.dp)
    Box(
        modifier = modifier
            .heightIn(min = 46.dp)
            .calmFocusRing(12.dp)
            .clip(shape)
            .background(Color.Transparent)
            .border(1.dp, tokens.border, shape)
            .clickable(role = Role.Button, onClick = onClick)
            .padding(horizontal = 14.dp, vertical = 11.dp),
        contentAlignment = Alignment.Center
    ) {
        Text(
            text = label,
            style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp),
            color = tokens.text2
        )
    }
}

// ------------------------------------------------------------------
// 底部唯一主操作
// ------------------------------------------------------------------

@Composable
private fun TransmitDock(
    screen: TransmitScreen,
    onStartClicked: () -> Unit,
    onStopRequested: () -> Unit
) {
    val tokens = LocalMicLinkTokens.current
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .background(MaterialTheme.colorScheme.surface)
            .padding(horizontal = 16.dp, vertical = 10.dp)
    ) {
        if (screen.dockNote != null) {
            Text(
                text = screen.dockNote,
                style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp, lineHeight = 22.sp),
                color = tokens.text2
            )
            Spacer(Modifier.height(8.dp))
        }
        val shape = RoundedCornerShape(14.dp)
        val enabled = screen.primaryEnabled
        val background = when {
            !enabled -> tokens.bgSunken
            screen.primaryStops -> tokens.text1
            else -> tokens.accent
        }
        val content = when {
            !enabled -> tokens.text3
            screen.primaryStops -> MaterialTheme.colorScheme.surface
            else -> tokens.onAccent
        }
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .heightIn(min = 50.dp)
                .calmFocusRing(14.dp, enabled = enabled)
                .clip(shape)
                .background(background)
                .border(
                    width = if (enabled) 0.dp else 1.dp,
                    color = if (enabled) Color.Transparent else tokens.border,
                    shape = shape
                )
                .clickable(enabled = enabled, role = Role.Button) {
                    if (screen.primaryStops) onStopRequested() else onStartClicked()
                }
                .padding(horizontal = 16.dp, vertical = 11.dp),
            contentAlignment = Alignment.Center
        ) {
            Text(
                text = screen.primaryLabel,
                style = MaterialTheme.typography.bodyLarge.copy(
                    fontSize = 16.sp,
                    fontWeight = FontWeight.SemiBold
                ),
                color = content
            )
        }
    }
}
