package com.miclink.open.ui.screen

import android.os.SystemClock
import androidx.compose.foundation.ScrollState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.ui.Modifier
import androidx.compose.ui.tooling.preview.Preview
import com.miclink.open.MainViewModel
import com.miclink.open.MicCaptureService
import com.miclink.open.Transmit
import com.miclink.open.theme.ThemeMode
import com.miclink.open.transmitInput
import com.miclink.open.ui.theme.WomicTheme
import kotlinx.coroutines.delay

/**
 * 「连接」页现在是 04「安静助手」的两态一页：
 *  - 空闲 / 已停止（或错误回到准备后）：[PreparationPage] 准备态；
 *  - 一次采集会话（启动中 / 等电脑 / 已连上 / 正在发送 / 正在调整 / 正在停止 / 错误 /
 *    正在核对）：[TransmitPage] 发射态。
 *
 * 选哪一屏完全由 [Transmit.screen] 从真实状态派生（纯 JVM 单测覆盖），本文件不再读
 * 服务的全局布尔，也不保存第二套会话状态。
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
    var showCaptureSettings by rememberSaveable { mutableStateOf(false) }
    var showTroubleshooting by rememberSaveable { mutableStateOf(false) }
    // 推流中计时用：250ms 刷新只影响顶部小计时；电平原生 20Hz 回调已驱动重组。
    val nowElapsedMs = rememberStreamingClock(
        active = state.state == MicCaptureService.STATE_STREAMING,
        resetKey = state.sessionStartElapsedMs
    )
    val screen = Transmit.screen(state.transmitInput(nowElapsedMs))
    if (screen == null) {
        PreparationPage(
            vm = vm,
            state = state,
            scrollState = scrollState,
            onStartClicked = onStartClicked,
            onReauthorizePermissions = onReauthorizePermissions,
            onRefreshEnvironment = onRefreshEnvironment,
            onOpenCaptureSettings = { showCaptureSettings = true },
            onOpenTroubleshooting = { showTroubleshooting = true },
            modifier = modifier
        )
    } else {
        TransmitPage(
            vm = vm,
            screen = screen,
            scrollState = scrollState,
            onStartClicked = onStartClicked,
            onStopRequested = { vm.requestStopConfirmation() },
            onOpenCaptureSettings = { showCaptureSettings = true },
            onOpenTroubleshooting = { showTroubleshooting = true },
            modifier = modifier
        )
    }
    if (showCaptureSettings) {
        CaptureSettingsDrawer(
            vm = vm,
            onDismiss = { showCaptureSettings = false }
        )
    }
    if (showTroubleshooting) {
        TroubleshootingDrawer(
            vm = vm,
            onDismiss = { showTroubleshooting = false }
        )
    }
}

@Composable
private fun rememberStreamingClock(active: Boolean, resetKey: Long): Long {
    var now by remember { mutableStateOf(SystemClock.elapsedRealtime()) }
    LaunchedEffect(active, resetKey) {
        now = SystemClock.elapsedRealtime()
        if (active) {
            while (true) {
                delay(250L)
                now = SystemClock.elapsedRealtime()
            }
        }
    }
    return now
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
