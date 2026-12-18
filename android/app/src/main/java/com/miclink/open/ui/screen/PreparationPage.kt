package com.miclink.open.ui.screen

import android.os.Build
import androidx.compose.foundation.ScrollState
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.IntrinsicSize
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.selectableGroup
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.outlined.KeyboardArrowRight
import androidx.compose.material.icons.outlined.Bluetooth
import androidx.compose.material.icons.outlined.Check
import androidx.compose.material.icons.outlined.Lock
import androidx.compose.material.icons.outlined.Usb
import androidx.compose.material.icons.outlined.Wifi
import androidx.compose.material.icons.outlined.WifiTethering
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.KeyEventType
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.onPreviewKeyEvent
import androidx.compose.ui.input.key.type
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.miclink.open.ConnectionMode
import com.miclink.open.ConnectionSettings
import com.miclink.open.MainUiState
import com.miclink.open.MainViewModel
import com.miclink.open.Preparation
import com.miclink.open.PreparationCheck
import com.miclink.open.PreparationCheckTone
import com.miclink.open.PreparationFix
import com.miclink.open.PreparationModeTile
import com.miclink.open.PreparationNotice
import com.miclink.open.PreparationScreen
import com.miclink.open.PreparationSummaryRow
import com.miclink.open.preparationInput
import com.miclink.open.ui.component.calmFocusRing
import com.miclink.open.ui.component.LocalMicLinkTokens

/**
 * 04「安静助手」准备态：一张竖屏纸页的第一步。
 *
 * 未选方式时只显示“请选择一个连接方式”和 2×2 方式块；选择后才显示该方式的
 * 说明、准备检查、“声音来自 / 系统处理”摘要与记忆提示。权限只在点击“开始采集”
 * 时按需申请；拒绝提示就地显示被拒项、影响和重新授权 / 改用调试音的路径。
 *
 * 所有展示与按钮原因都来自 [Preparation.screen] / [Preparation.decide]；本文件
 * 只绘制，不保存连接事实，也不创建第二套状态。
 */
@Composable
fun PreparationPage(
    vm: MainViewModel,
    state: MainUiState,
    scrollState: ScrollState,
    onStartClicked: () -> Unit,
    onReauthorizePermissions: () -> Unit,
    onRefreshEnvironment: () -> Unit,
    onOpenCaptureSettings: (FocusRequester) -> Unit = {},
    onOpenTroubleshooting: (FocusRequester) -> Unit = {},
    modifier: Modifier = Modifier
) {
    val context = LocalContext.current
    val tokens = LocalMicLinkTokens.current
    val screen = Preparation.screen(state.preparationInput(Build.VERSION.SDK_INT))
    // 四个方式块共用一组 FocusRequester：方向键切换后把焦点带到新选中的方式块上。
    val tileFocus = remember {
        Preparation.MODE_ORDER.associateWith { FocusRequester() }
    }

    Column(modifier = modifier.fillMaxSize()) {
        Column(
            modifier = Modifier
                .weight(1f)
                .verticalScroll(scrollState)
                .padding(horizontal = 16.dp)
                .padding(top = 14.dp, bottom = 12.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            Text(
                text = "准备 · 从手机开始",
                style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp),
                color = tokens.text3
            )
            Text(
                text = screen.heading,
                style = MaterialTheme.typography.bodyLarge.copy(
                    fontSize = 16.sp,
                    lineHeight = 24.sp,
                    fontWeight = FontWeight.SemiBold
                ),
                color = tokens.text1,
                modifier = Modifier.semantics {
                    heading()
                    liveRegion = LiveRegionMode.Polite
                }
            )

        Column(
            modifier = Modifier.selectableGroup(),
            verticalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            screen.modes.chunked(2).forEach { pair ->
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    pair.forEach { tile ->
                        ModeTile(
                            tile = tile,
                            modifier = Modifier
                                .weight(1f)
                                .focusRequester(tileFocus.getValue(tile.mode)),
                            onClick = { vm.onTransportModeChanged(tile.mode) },
                            onMove = { forward ->
                                val next = Preparation.modeAfterArrow(tile.mode, forward)
                                vm.onTransportModeChanged(next)
                                runCatching { tileFocus.getValue(next).requestFocus() }
                            }
                        )
                    }
                }
            }
        }

        if (screen.description != null) {
            MethodNote(
                title = screen.methodTitle.orEmpty(),
                body = screen.description
            )
        }

        if (screen.checks.isNotEmpty()) {
            Spacer(Modifier.height(2.dp))
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(
                    text = "这一步需要",
                    style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp),
                    color = tokens.text2,
                    modifier = Modifier.weight(1f)
                )
                if (screen.checkProgress != null) {
                    Text(
                        text = screen.checkProgress,
                        style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp),
                        color = tokens.text2
                    )
                }
            }
            Column {
                screen.checks.forEach { check ->
                    CheckRow(
                        check = check,
                        onAction = {
                            when (check.fix) {
                                PreparationFix.OPEN_WIFI_SETTINGS ->
                                    ConnectionSettings.open(context, ConnectionMode.WIFI)
                                PreparationFix.OPEN_BLUETOOTH_SETTINGS ->
                                    ConnectionSettings.open(context, ConnectionMode.BLUETOOTH)
                                PreparationFix.OPEN_DEVELOPER_SETTINGS ->
                                    ConnectionSettings.open(context, ConnectionMode.USB)
                                PreparationFix.RECHECK -> onRefreshEnvironment()
                                null -> Unit
                            }
                        }
                    )
                }
            }
        }

        screen.notices.forEach { notice ->
            PermissionNoticeCard(
                notice = notice,
                onReauthorize = onReauthorizePermissions,
                onSwitchDebugTone = {
                    vm.onDebugToneChanged(true)
                    vm.onMessage("已改用 440 Hz 调试音，不打开麦克风。")
                }
            )
        }

        if (screen.summary.isNotEmpty()) {
            Spacer(Modifier.height(4.dp))
            Text(
                text = "开始前，你会用到",
                style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp),
                color = tokens.text2
            )
            Column {
                screen.summary.forEach { row ->
                    val trigger = remember(row.key) { FocusRequester() }
                    SummaryRow(
                        row = row,
                        onClick = { onOpenCaptureSettings(trigger) },
                        modifier = Modifier.focusRequester(trigger)
                    )
                    HorizontalDivider(color = tokens.border)
                }
            }
        }

        if (screen.memoryHint != null) {
            MemoryHint(
                hint = screen.memoryHint,
                onClear = { vm.clearRememberedMode() }
            )
        }

        // 「排查」不占首屏：准备态仅在底部给出一个轻入口；日志与错误细节都在抽屉里。
        val troubleshootTrigger = remember { FocusRequester() }
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.End
        ) {
            TextButton(
                onClick = { onOpenTroubleshooting(troubleshootTrigger) },
                modifier = Modifier
                    .focusRequester(troubleshootTrigger)
                    .calmFocusRing(8.dp)
            ) {
                Text(
                    text = "排查",
                    style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp),
                    color = tokens.text2
                )
            }
        }

        }
        HorizontalDivider(color = tokens.border)
        PreparationDock(
            screen = screen,
            onStartClicked = onStartClicked,
            modifier = Modifier
                .fillMaxWidth()
                .background(MaterialTheme.colorScheme.surface)
                .padding(horizontal = 16.dp, vertical = 10.dp)
        )
    }
}

/** 2×2 方式块中的一个。单选语义：读屏能读出“已选择”；运行中不可切换由调用方决定。 */
@Composable
private fun ModeTile(
    tile: PreparationModeTile,
    modifier: Modifier = Modifier,
    onClick: () -> Unit,
    onMove: (forward: Boolean) -> Unit = {}
) {
    val tokens = LocalMicLinkTokens.current
    val shape = RoundedCornerShape(12.dp)
    val selected = tile.selected
    Row(
        modifier = modifier
            .heightIn(min = 54.dp)
            .calmFocusRing(12.dp)
            .clip(shape)
            .background(if (selected) tokens.accentContainer else Color.Transparent)
            .border(
                width = if (selected) 1.5.dp else 1.dp,
                color = if (selected) tokens.accent else tokens.border,
                shape = shape
            )
            .onPreviewKeyEvent { event ->
                if (event.type != KeyEventType.KeyDown) return@onPreviewKeyEvent false
                when (event.key) {
                    Key.DirectionRight, Key.DirectionDown -> {
                        onMove(true)
                        true
                    }
                    Key.DirectionLeft, Key.DirectionUp -> {
                        onMove(false)
                        true
                    }
                    else -> false
                }
            }
            .selectable(
                selected = selected,
                role = Role.RadioButton,
                onClick = onClick
            )
            .padding(horizontal = 10.dp, vertical = 11.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Icon(
            imageVector = modeIcon(tile.mode),
            contentDescription = null,
            tint = if (selected) tokens.accent else tokens.text2,
            modifier = Modifier.size(20.dp)
        )
        Spacer(Modifier.width(8.dp))
        Text(
            text = tile.title,
            style = MaterialTheme.typography.bodyMedium.copy(
                fontSize = 14.sp,
                lineHeight = 20.sp,
                fontWeight = if (selected) FontWeight.SemiBold else FontWeight.Normal
            ),
            color = tokens.text1,
            modifier = Modifier.weight(1f)
        )
        if (selected) {
            Spacer(Modifier.width(4.dp))
            Icon(
                imageVector = Icons.Outlined.Check,
                contentDescription = null,
                tint = tokens.accent,
                modifier = Modifier.size(16.dp)
            )
        }
    }
}

private fun modeIcon(mode: ConnectionMode): ImageVector = when (mode) {
    ConnectionMode.WIFI -> Icons.Outlined.Wifi
    ConnectionMode.DIRECT -> Icons.Outlined.WifiTethering
    ConnectionMode.BLUETOOTH -> Icons.Outlined.Bluetooth
    ConnectionMode.USB -> Icons.Outlined.Usb
}

@Composable
private fun MethodNote(title: String, body: String) {
    val tokens = LocalMicLinkTokens.current
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .padding(top = 4.dp)
            .height(IntrinsicSize.Min)
    ) {
        Box(
            modifier = Modifier
                .width(2.dp)
                .fillMaxHeight()
                .background(tokens.accent.copy(alpha = 0.55f))
        )
        Spacer(Modifier.width(10.dp))
        Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
            Text(
                text = title,
                style = MaterialTheme.typography.bodyLarge.copy(
                    fontSize = 16.sp,
                    lineHeight = 23.sp,
                    fontWeight = FontWeight.SemiBold
                ),
                color = tokens.text1
            )
            Text(
                text = body,
                style = MaterialTheme.typography.bodyMedium.copy(
                    fontSize = 14.sp,
                    lineHeight = 24.sp
                ),
                color = tokens.text2
            )
        }
    }
}

@Composable
private fun CheckRow(check: PreparationCheck, onAction: () -> Unit) {
    val tokens = LocalMicLinkTokens.current
    // 130% 系统字号下，左标签 + 右状态并排会把「开始采集时由系统询问」这类状态词
    // 挤成两行并按字拆词；放大时改为上下两行，各占整行宽度。
    val stacked = LocalDensity.current.fontScale >= 1.25f
    val labelStyle = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp, lineHeight = 22.sp)
    val stateStyle = labelStyle.copy(
        fontWeight = if (check.tone == PreparationCheckTone.TODO) FontWeight.SemiBold else FontWeight.Normal
    )
    val markerColor = when (check.tone) {
        PreparationCheckTone.READY -> tokens.text2
        PreparationCheckTone.TODO -> tokens.warn
        PreparationCheckTone.INFO -> tokens.text3
    }
    val stateColor = when (check.tone) {
        PreparationCheckTone.READY -> tokens.text2
        PreparationCheckTone.TODO -> tokens.warn
        PreparationCheckTone.INFO -> tokens.text3
    }
    Column {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(vertical = 9.dp),
            verticalAlignment = Alignment.Top
        ) {
            Box(
                modifier = Modifier
                    .padding(top = 2.dp)
                    .size(18.dp)
                    .clip(CircleShape)
                    .border(1.5.dp, markerColor, CircleShape),
                contentAlignment = Alignment.Center
            ) {
                when (check.tone) {
                    PreparationCheckTone.READY -> Icon(
                        imageVector = Icons.Outlined.Check,
                        contentDescription = null,
                        tint = tokens.text2,
                        modifier = Modifier.size(12.dp)
                    )
                    PreparationCheckTone.TODO -> Text(
                        text = "!",
                        color = tokens.warn,
                        fontSize = 12.sp,
                        fontWeight = FontWeight.SemiBold
                    )
                    PreparationCheckTone.INFO -> Text(
                        text = "i",
                        color = tokens.text3,
                        fontSize = 12.sp,
                        fontWeight = FontWeight.SemiBold
                    )
                }
            }
            Spacer(Modifier.width(10.dp))
            Column(modifier = Modifier.weight(1f)) {
                if (stacked) {
                    Text(
                        text = check.label,
                        style = labelStyle,
                        color = tokens.text1,
                        modifier = Modifier.fillMaxWidth()
                    )
                    Text(
                        text = check.stateText,
                        style = stateStyle,
                        color = stateColor,
                        modifier = Modifier.fillMaxWidth()
                    )
                } else {
                    Row(verticalAlignment = Alignment.Top) {
                        Text(
                            text = check.label,
                            style = labelStyle,
                            color = tokens.text1,
                            modifier = Modifier.weight(1f)
                        )
                        Spacer(Modifier.width(8.dp))
                        Text(
                            text = check.stateText,
                            style = stateStyle,
                            color = stateColor,
                            textAlign = TextAlign.End,
                            modifier = Modifier.weight(1f)
                        )
                    }
                }
                if (check.actionLabel != null) {
                    TextButton(
                        onClick = onAction,
                        modifier = Modifier.calmFocusRing(8.dp),
                        contentPadding = PaddingValues(horizontal = 2.dp, vertical = 0.dp)
                    ) {
                        Text(
                            text = check.actionLabel,
                            style = MaterialTheme.typography.bodyMedium.copy(
                                fontSize = 14.sp,
                                fontWeight = FontWeight.SemiBold
                            ),
                            color = tokens.accentText
                        )
                    }
                }
            }
        }
        HorizontalDivider(color = tokens.border)
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun PermissionNoticeCard(
    notice: PreparationNotice,
    onReauthorize: () -> Unit,
    onSwitchDebugTone: () -> Unit
) {
    val tokens = LocalMicLinkTokens.current
    val shape = RoundedCornerShape(12.dp)
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .clip(shape)
            .background(if (notice.optional) tokens.bgSunken else tokens.errContainer)
            .border(1.dp, tokens.border, shape)
            .padding(horizontal = 13.dp, vertical = 12.dp),
        verticalArrangement = Arrangement.spacedBy(2.dp)
    ) {
        Text(
            text = notice.title,
            style = MaterialTheme.typography.bodyMedium.copy(
                fontSize = 14.sp,
                lineHeight = 22.sp,
                fontWeight = FontWeight.SemiBold
            ),
            color = tokens.text1
        )
        Text(
            text = notice.text,
            style = MaterialTheme.typography.bodyMedium.copy(
                fontSize = 14.sp,
                lineHeight = 23.sp
            ),
            color = tokens.text2
        )
        FlowRow(
            modifier = Modifier.padding(top = 2.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp),
            verticalArrangement = Arrangement.spacedBy(0.dp)
        ) {
            TextButton(
                onClick = onReauthorize,
                modifier = Modifier.calmFocusRing(8.dp),
                contentPadding = PaddingValues(horizontal = 4.dp, vertical = 0.dp)
            ) {
                Text(
                    text = "重新授权",
                    style = MaterialTheme.typography.bodyMedium.copy(
                        fontSize = 14.sp,
                        fontWeight = FontWeight.SemiBold
                    ),
                    color = tokens.accentText
                )
            }
            if (notice.canSwitchToDebugTone) {
                TextButton(
                    onClick = onSwitchDebugTone,
                    modifier = Modifier.calmFocusRing(8.dp),
                    contentPadding = PaddingValues(horizontal = 4.dp, vertical = 0.dp)
                ) {
                    Text(
                        text = "改用调试音",
                        style = MaterialTheme.typography.bodyMedium.copy(
                            fontSize = 14.sp,
                            fontWeight = FontWeight.SemiBold
                        ),
                        color = tokens.accentText
                    )
                }
            }
        }
    }
}

@Composable
private fun SummaryRow(
    row: PreparationSummaryRow,
    onClick: () -> Unit,
    modifier: Modifier = Modifier
) {
    val tokens = LocalMicLinkTokens.current
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .then(modifier)
            .calmFocusRing(10.dp)
            .clickable(role = Role.Button, onClick = onClick)
            .padding(vertical = 9.dp),
        verticalAlignment = Alignment.Top
    ) {
        Text(
            text = row.key,
            style = MaterialTheme.typography.bodyMedium.copy(
                fontSize = 14.sp,
                lineHeight = 22.sp
            ),
            color = tokens.text3,
            modifier = Modifier
                .width(78.dp)
                .padding(top = 1.dp)
        )
        Spacer(Modifier.width(8.dp))
        Column(modifier = Modifier.weight(1f)) {
            Text(
                text = row.value,
                style = MaterialTheme.typography.bodyMedium.copy(
                    fontSize = 14.sp,
                    lineHeight = 22.sp,
                    fontWeight = FontWeight.SemiBold
                ),
                color = tokens.text1
            )
            if (row.detail != null) {
                Text(
                    text = row.detail,
                    style = MaterialTheme.typography.bodySmall.copy(
                        fontSize = 12.sp,
                        lineHeight = 19.sp
                    ),
                    color = tokens.text2
                )
            }
        }
        Icon(
            imageVector = Icons.AutoMirrored.Outlined.KeyboardArrowRight,
            contentDescription = null,
            tint = tokens.text3,
            modifier = Modifier.padding(top = 3.dp)
        )
    }
}

@Composable
private fun MemoryHint(hint: String, onClear: () -> Unit) {
    val tokens = LocalMicLinkTokens.current
    Column(modifier = Modifier.padding(top = 4.dp)) {
        Row(verticalAlignment = Alignment.Top) {
            Icon(
                imageVector = Icons.Outlined.Lock,
                contentDescription = null,
                tint = tokens.text3,
                modifier = Modifier
                    .padding(top = 3.dp)
                    .size(14.dp)
            )
            Spacer(Modifier.width(6.dp))
            Text(
                text = hint,
                style = MaterialTheme.typography.bodyMedium.copy(
                    fontSize = 14.sp,
                    lineHeight = 22.sp
                ),
                color = tokens.text3,
                modifier = Modifier.weight(1f)
            )
        }
        TextButton(
            onClick = onClear,
            modifier = Modifier.calmFocusRing(8.dp),
            contentPadding = PaddingValues(horizontal = 0.dp, vertical = 0.dp)
        ) {
            Text(
                text = "清空记住的方式",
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
 * 唯一主操作与旁边的说明：准备态主按钮始终是“开始采集”。
 * 不能开始时原因写在按钮上方；按钮保持可点，点按会再次明确告知“还不能开始”，
 * 不会静默失效或替用户选 Wi-Fi。
 */
@Composable
private fun PreparationDock(
    screen: PreparationScreen,
    onStartClicked: () -> Unit,
    modifier: Modifier = Modifier
) {
    val tokens = LocalMicLinkTokens.current
    val noteColor = if (screen.blocked) tokens.warn else tokens.text2
    Column(modifier = modifier) {
        Row(verticalAlignment = Alignment.Top) {
            if (screen.blocked) {
                Text(
                    text = "!",
                    style = MaterialTheme.typography.bodyMedium.copy(
                        fontSize = 14.sp,
                        lineHeight = 22.sp,
                        fontWeight = FontWeight.SemiBold
                    ),
                    color = noteColor,
                    modifier = Modifier.width(16.dp)
                )
            }
            Text(
                text = screen.note,
                style = MaterialTheme.typography.bodyMedium.copy(
                    fontSize = 14.sp,
                    lineHeight = 22.sp,
                    fontWeight = if (screen.blocked) FontWeight.SemiBold else FontWeight.Normal
                ),
                color = noteColor,
                modifier = Modifier.weight(1f)
            )
        }
        Spacer(Modifier.height(8.dp))
        val shape = RoundedCornerShape(14.dp)
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .heightIn(min = 50.dp)
                .calmFocusRing(14.dp)
                .clip(shape)
                .background(if (screen.blocked) tokens.bgSunken else tokens.accent)
                .border(
                    width = 1.dp,
                    color = if (screen.blocked) tokens.border else Color.Transparent,
                    shape = shape
                )
                .clickable(role = Role.Button, onClick = onStartClicked)
                .padding(horizontal = 16.dp, vertical = 11.dp),
            contentAlignment = Alignment.Center
        ) {
            Text(
                text = screen.primaryLabel,
                style = MaterialTheme.typography.bodyLarge.copy(
                    fontSize = 16.sp,
                    fontWeight = FontWeight.SemiBold
                ),
                color = if (screen.blocked) tokens.text3 else tokens.onAccent
            )
        }
    }
}
