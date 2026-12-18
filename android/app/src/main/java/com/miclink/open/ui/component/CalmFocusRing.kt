package com.miclink.open.ui.component

import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawWithContent
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp

/**
 * 04 键盘 / 方向键焦点边界：2dp 外框，画在控件布局边界外 2dp，颜色取 [MicLinkTokens.focus]
 * （暖纸 #A84925 / 夜墨 #F2B68F，对纸面、下沉底均 >= 3:1，与 04 原型的 2px outline + offset 一致）。
 *
 * 用法：放在可聚焦控件（clickable / selectable / toggleable / TextButton / IconButton）的
 * `modifier` 链里、对应可聚焦修饰符之前，例如：
 *   `Modifier.calmFocusRing(12.dp).clickable(...) { ... }`
 * 触摸点击不会留下焦点框；Tab / 方向键聚焦时才出现。Material 组件（Switch/Slider）把
 * interactionSource 的聚焦态交给 [calmFocusRingVisual] 绘制同一圈边界。
 */
@Composable
fun Modifier.calmFocusRing(cornerRadius: Dp, enabled: Boolean = true): Modifier {
    var focused by remember { mutableStateOf(false) }
    return this
        .onFocusChanged { focused = it.isFocused || it.hasFocus }
        .calmFocusRingVisual(focused = focused && enabled, cornerRadius = cornerRadius)
}

/** 已持有聚焦状态时的焦点边界（给自带 interactionSource 的 Material 控件用）。 */
@Composable
fun Modifier.calmFocusRingVisual(focused: Boolean, cornerRadius: Dp): Modifier {
    val color = LocalMicLinkTokens.current.focus
    if (!focused) return this
    return this.drawWithContent {
        drawContent()
        val gap = 2.dp.toPx()
        val stroke = 2.dp.toPx()
        val radius = cornerRadius.toPx() + gap
        drawRoundRect(
            color = color,
            topLeft = Offset(-gap, -gap),
            size = Size(size.width + gap * 2f, size.height + gap * 2f),
            cornerRadius = CornerRadius(radius, radius),
            style = Stroke(width = stroke)
        )
    }
}
