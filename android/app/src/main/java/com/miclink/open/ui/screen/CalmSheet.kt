package com.miclink.open.ui.screen

import android.provider.Settings
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.outlined.Close
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Text
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.KeyEventType
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.onPreviewKeyEvent
import androidx.compose.ui.input.key.type
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.miclink.open.ui.component.LocalMicLinkTokens
import com.miclink.open.ui.component.calmFocusRing
import kotlinx.coroutines.delay

/** 抽屉展开后等待焦点落点的时长；系统关闭动画（animator_duration_scale = 0）时立即到位。 */
fun sheetFocusWaitMs(animatorDurationScale: Float): Long =
    if (animatorDurationScale > 0f) 450L else 0L

/**
 * 04 底部抽屉的统一外壳：采集设置、更多、本次连接、外观、帮助与关于共用。
 *
 * 负责：
 *  - 自下而上的 ModalBottomSheet；点空白处（scrim）或按返回键由系统关闭；
 *  - 内容可纵向滚动；
 *  - 关闭按钮是抽屉里唯一的初始焦点，也是 Tab 顺序的第一个控件；Compose 在
 *    Dialog 窗口内对 Tab / Shift+Tab 做首尾循环（拖动手柄不进入焦点顺序，
 *    所以焦点不会跑出抽屉）；
 *  - Esc 关闭（与原型一致；Android 返回键同样关闭）；
 *  - 打开后把焦点放到关闭按钮上；关闭后由外层把焦点还给触发入口。
 */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun CalmSheet(
    tag: String,
    title: String,
    subtitle: String?,
    closeDescription: String,
    onDismiss: () -> Unit,
    content: @Composable ColumnScope.() -> Unit
) {
    val tokens = LocalMicLinkTokens.current
    val context = LocalContext.current
    val sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true)
    val closeFocus = remember { FocusRequester() }

    ModalBottomSheet(
        onDismissRequest = onDismiss,
        sheetState = sheetState,
        containerColor = MaterialTheme.colorScheme.surface,
        contentColor = MaterialTheme.colorScheme.onSurface,
        // M3 的拖动条槽位（包括自定义内容）会被包成一个额外的可聚焦点击目标，
        // 抢在关闭按钮之前进入 Tab 顺序、还会漏掉 Esc。这里不用它，改在内容顶部
        // 自绘一个纯装饰的拖动条：焦点顺序只包含关闭按钮与真正的抽屉控件。
        dragHandle = null
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .onPreviewKeyEvent { event ->
                    if (event.type == KeyEventType.KeyDown && event.key == Key.Escape) {
                        onDismiss()
                        true
                    } else {
                        false
                    }
                }
                .verticalScroll(rememberScrollState())
                .padding(horizontal = 16.dp)
                .padding(bottom = 24.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Box(
                modifier = Modifier.fillMaxWidth(),
                contentAlignment = Alignment.Center
            ) {
                Box(
                    modifier = Modifier
                        .padding(top = 9.dp, bottom = 1.dp)
                        .size(width = 36.dp, height = 4.dp)
                        .clip(RoundedCornerShape(2.dp))
                        .background(tokens.border)
                )
            }
            CalmSheetHeader(
                tag = tag,
                title = title,
                subtitle = subtitle,
                closeDescription = closeDescription,
                onDismiss = onDismiss,
                closeModifier = Modifier.focusRequester(closeFocus)
            )
            content()
        }
    }

    LaunchedEffect(Unit) {
        // 抽屉有展开动画；等窗口与内容稳定后再把焦点放到关闭按钮上。
        // 系统关闭动画（animator_duration_scale = 0）时抽屉立即到位，不再空等 450ms。
        val animatorScale = runCatching {
            Settings.Global.getFloat(
                context.contentResolver,
                Settings.Global.ANIMATOR_DURATION_SCALE,
                1f
            )
        }.getOrDefault(1f)
        val waitMs = sheetFocusWaitMs(animatorScale)
        if (waitMs > 0L) delay(waitMs)
        runCatching { closeFocus.requestFocus() }
    }
}

@Composable
fun CalmSheetHeader(
    tag: String,
    title: String,
    subtitle: String?,
    closeDescription: String,
    onDismiss: () -> Unit,
    closeModifier: Modifier = Modifier
) {
    val tokens = LocalMicLinkTokens.current
    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.Top
    ) {
        Column(modifier = Modifier.weight(1f)) {
            Text(
                text = tag,
                style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp),
                color = tokens.text3
            )
            Text(
                text = title,
                style = MaterialTheme.typography.headlineSmall.copy(
                    fontSize = 20.sp,
                    lineHeight = 28.sp,
                    fontWeight = FontWeight.SemiBold
                ),
                color = tokens.text1,
                modifier = Modifier.semantics { heading() }
            )
            if (subtitle != null) {
                Text(
                    text = subtitle,
                    style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp, lineHeight = 22.sp),
                    color = tokens.text2
                )
            }
        }
        IconButton(onClick = onDismiss, modifier = closeModifier.calmFocusRing(24.dp)) {
            Icon(
                imageVector = Icons.Outlined.Close,
                contentDescription = closeDescription,
                tint = tokens.text2
            )
        }
    }
}
