package com.miclink.open.ui.screen

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.miclink.open.MainViewModel
import com.miclink.open.TroubleshootingErrorDetail
import com.miclink.open.TroubleshootingInput
import com.miclink.open.TroubleshootingScreen
import com.miclink.open.TroubleshootingSheet
import com.miclink.open.ui.component.LocalMicLinkTokens
import com.miclink.open.ui.component.calmFocusRing

/**
 * 04「排查」底部抽屉：最新在上的事件、暂停（冻结快照，后台继续记录）、
 * 复制当前快照与清空，以及只在这里出现的原始错误码 / 技术详情。
 *
 * 可见文字与可用性全部来自 [TroubleshootingSheet.screen] 的纯展示派生；
 * 本文件只绘制并把动作交回 [MainViewModel]，不另存一份日志或暂停状态。
 */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun TroubleshootingDrawer(
    vm: MainViewModel,
    onDismiss: () -> Unit
) {
    val state = vm.uiState
    val screen = TroubleshootingSheet.screen(
        TroubleshootingInput(
            liveLog = state.eventLog,
            paused = state.logPaused,
            frozenLog = state.frozenLog,
            errorMessage = state.serviceError,
            copyFeedback = state.logCopyFeedback
        )
    )
    val tokens = LocalMicLinkTokens.current
    // 与其他 04 辅助抽屉共用同一张可滚动纸片：无额外可聚焦拖动条、Tab 在抽屉内循环、
    // Esc / 返回键 / 点空白处关闭，关闭后由 AppNav 把焦点还给触发入口。
    CalmSheet(
        tag = "排查",
        title = screen.title,
        subtitle = screen.subtitle,
        closeDescription = "关闭排查",
        onDismiss = onDismiss
    ) {
        Column(
            modifier = Modifier.fillMaxWidth(),
            verticalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            // ---------------- 工具条：暂停 / 复制当前快照 / 清空 ----------------
            // FlowRow：系统字号放大时按钮自然换行，不挤成两行单字或截断。
            FlowRow(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(8.dp),
                verticalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                ToolButton(
                    label = screen.pauseLabel,
                    active = screen.paused,
                    enabled = true,
                    modifier = Modifier.semantics {
                        stateDescription = if (screen.paused) "已暂停" else "未暂停"
                    },
                    onClick = { vm.toggleLogPause() }
                )
                ToolButton(
                    label = screen.copyLabel,
                    active = false,
                    enabled = screen.canCopy,
                    onClick = { vm.copyLogSnapshot() }
                )
                ToolButton(
                    label = screen.clearLabel,
                    active = false,
                    enabled = true,
                    onClick = { vm.clearEventLog() }
                )
            }
            Text(
                text = screen.countText,
                style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp),
                color = tokens.text3,
                modifier = Modifier.fillMaxWidth()
            )

            screen.pausedNote?.let { note ->
                val shape = RoundedCornerShape(8.dp)
                Text(
                    text = note,
                    style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp, lineHeight = 22.sp),
                    color = tokens.text1,
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(shape)
                        .background(tokens.accentContainer)
                        .padding(horizontal = 12.dp, vertical = 9.dp)
                        .semantics { liveRegion = LiveRegionMode.Polite }
                )
            }

            screen.copyFeedback?.let { feedback ->
                Text(
                    text = feedback.message,
                    style = MaterialTheme.typography.bodyMedium.copy(
                        fontSize = 14.sp,
                        lineHeight = 22.sp,
                        fontWeight = FontWeight.SemiBold
                    ),
                    color = if (feedback.success) tokens.ok else tokens.err,
                    modifier = Modifier
                        .fillMaxWidth()
                        .semantics { liveRegion = LiveRegionMode.Polite }
                )
            }

            // ---------------- 本次问题：原始错误码 / 系统返回码 / 技术细节只在这里 ----------------
            screen.errorDetail?.let { detail ->
                HorizontalDivider(color = tokens.border)
                ErrorDetailSection(detail)
            }

            HorizontalDivider(color = tokens.border)

            // ---------------- 日志：最新在上 ----------------
            if (screen.lines.isEmpty()) {
                Text(
                    text = screen.emptyText,
                    style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp, lineHeight = 23.sp),
                    color = tokens.text3
                )
            } else {
                SelectionContainer {
                    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                        screen.lines.forEach { line ->
                            val lineColor = when {
                                line.contains(" ERROR ") -> tokens.err
                                line.contains(" WARN ") -> tokens.warn
                                else -> tokens.text2
                            }
                            Text(
                                text = line,
                                style = MaterialTheme.typography.bodySmall.copy(
                                    fontSize = 12.sp,
                                    lineHeight = 19.sp,
                                    fontFamily = FontFamily.SansSerif
                                ),
                                color = lineColor
                            )
                        }
                    }
                }
            }

            Text(
                text = screen.footerNote,
                style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp, lineHeight = 19.sp),
                color = tokens.text3
            )
        }
    }
}

@Composable
private fun ToolButton(
    label: String,
    active: Boolean,
    enabled: Boolean,
    modifier: Modifier = Modifier,
    onClick: () -> Unit
) {
    val tokens = LocalMicLinkTokens.current
    val shape = RoundedCornerShape(9.dp)
    val background = when {
        !enabled -> Color.Transparent
        active -> tokens.text1
        else -> Color.Transparent
    }
    val content = when {
        !enabled -> tokens.text3
        active -> MaterialTheme.colorScheme.surface
        else -> tokens.text1
    }
    Box(
        modifier = modifier
            .heightIn(min = 44.dp)
            .calmFocusRing(9.dp, enabled = enabled)
            .clip(shape)
            .background(background)
            .border(1.dp, if (enabled) tokens.border else tokens.border.copy(alpha = 0.5f), shape)
            .clickable(enabled = enabled, role = Role.Button, onClick = onClick)
            .padding(horizontal = 6.dp, vertical = 6.dp),
        contentAlignment = Alignment.Center
    ) {
        Text(
            text = label,
            style = MaterialTheme.typography.bodyMedium.copy(
                fontSize = 14.sp,
                lineHeight = 20.sp,
                fontWeight = if (active) FontWeight.SemiBold else FontWeight.Normal
            ),
            color = content
        )
    }
}

@Composable
private fun ErrorDetailSection(detail: TroubleshootingErrorDetail) {
    val tokens = LocalMicLinkTokens.current
    Column(
        modifier = Modifier.fillMaxWidth(),
        verticalArrangement = Arrangement.spacedBy(4.dp)
    ) {
        Text(
            text = "本次问题",
            style = MaterialTheme.typography.bodyMedium.copy(
                fontSize = 14.sp,
                fontWeight = FontWeight.SemiBold
            ),
            color = tokens.text1
        )
        Text(
            text = detail.title,
            style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp, lineHeight = 22.sp),
            color = tokens.text2
        )
        SelectionContainer {
            Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
                Text(
                    text = "原始错误码 · ${detail.code}",
                    style = MaterialTheme.typography.bodySmall.copy(
                        fontSize = 12.sp,
                        lineHeight = 19.sp,
                        fontFamily = FontFamily.SansSerif
                    ),
                    color = tokens.text1
                )
                Text(
                    text = "技术详情 · ${detail.technical}",
                    style = MaterialTheme.typography.bodySmall.copy(
                        fontSize = 12.sp,
                        lineHeight = 19.sp,
                        fontFamily = FontFamily.SansSerif
                    ),
                    color = tokens.text3
                )
            }
        }
        Spacer(Modifier.height(2.dp))
    }
}
