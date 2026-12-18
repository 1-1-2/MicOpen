package com.miclink.open.ui.navigation

import androidx.compose.foundation.ScrollState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.statusBars
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.outlined.MoreHoriz
import androidx.compose.material.icons.outlined.Palette
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Scaffold
import androidx.compose.material3.SnackbarDuration
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.miclink.open.AuxSheet
import com.miclink.open.HelpTopic
import com.miclink.open.MainViewModel
import com.miclink.open.R
import com.miclink.open.Troubleshooting
import com.miclink.open.ui.component.LocalMicLinkTokens
import com.miclink.open.ui.component.calmFocusRing
import com.miclink.open.ui.screen.AuxSheetHost
import com.miclink.open.ui.screen.ConnectPage
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch

/** R-05：设置类提示的停留时长（1.8s 自动消失，不用对话框打断）。 */
private const val SNACKBAR_DURATION_MS: Long = 1800L

/**
 * AppNav -- 04 的单一纸页外壳：`ConnectPage` 在「准备 / 发射」两态之间切换，
 * 顶栏只保留低优先级的「外观」「更多」入口。
 *
 * 旧「连接 / 音源 / 高级」三段顶栏与旧页面已移除；原音源、输入设备、系统效果、
 * 调试音、采样率、控制端口与帮助都在 `采集设置` / `更多` / `帮助与关于` 底部抽屉里。
 * 抽屉状态集中在本层：从「更多」里再打开另一个抽屉时保留最初的触发入口，
 * 关闭最后一张抽屉后把焦点还给那个入口。
 *
 * 「停止」二次确认（C-05）与错误弹窗挂在最外层，覆盖任何目的地。
 */
@Composable
fun AppNav(
    vm: MainViewModel,
    onStartClicked: () -> Unit,
    onStopClicked: () -> Unit,
    onReauthorizePermissions: () -> Unit = {},
    onRefreshEnvironment: () -> Unit = {}
) {
    HomeShell(
        vm = vm,
        onStartClicked = onStartClicked,
        onReauthorizePermissions = onReauthorizePermissions,
        onRefreshEnvironment = onRefreshEnvironment
    )

    // 停止二次确认（C-05 / D-15）：主页按钮与通知「停止」共用
    StopConfirmDialog(vm = vm, onConfirm = onStopClicked)
    // 错误仍用对话框：它是"服务已停止"这类必须被看到的事实，不是设置提示
    ErrorDialog(vm = vm)
}

/** 外壳：顶栏（外观 / 更多）+ 唯一纸页 + 04 辅助底部抽屉。 */
@Composable
private fun HomeShell(
    vm: MainViewModel,
    onStartClicked: () -> Unit,
    onReauthorizePermissions: () -> Unit,
    onRefreshEnvironment: () -> Unit
) {
    val snackbarHostState = remember { SnackbarHostState() }
    val tokens = LocalMicLinkTokens.current

    // R-05：设置类提示走 Snackbar，~1.8s 自动消失，不再用对话框打断操作。
    val message = vm.uiState.message
    LaunchedEffect(message) {
        if (message == null) {
            return@LaunchedEffect
        }
        val autoDismiss = launch {
            delay(SNACKBAR_DURATION_MS)
            snackbarHostState.currentSnackbarData?.dismiss()
        }
        snackbarHostState.showSnackbar(
            message = message,
            duration = SnackbarDuration.Indefinite
        )
        autoDismiss.cancel()
        vm.consumeMessage()
    }

    // 单页滚动状态提在本层：抽屉关闭或重组后仍保持阅读位置。
    val pageScroll: ScrollState = rememberSaveable(saver = ScrollState.Saver) { ScrollState(0) }

    // ---- 04 辅助抽屉：同一时刻只开一张；抽屉之间可以互跳 ----
    var activeSheet by rememberSaveable { mutableStateOf<AuxSheet?>(null) }
    var helpTopic by remember { mutableStateOf<HelpTopic?>(null) }
    val restoreTarget = remember { mutableStateOf<FocusRequester?>(null) }
    val openSheet: (AuxSheet, FocusRequester?, HelpTopic?) -> Unit = { sheet, from, topic ->
        if (activeSheet == null && from != null) restoreTarget.value = from
        helpTopic = if (sheet == AuxSheet.HELP) topic else null
        activeSheet = sheet
    }
    val closeSheet: () -> Unit = {
        activeSheet = null
        helpTopic = null
    }
    LaunchedEffect(activeSheet) {
        if (activeSheet == null) {
            val target = restoreTarget.value
            restoreTarget.value = null
            if (target != null) {
                // 等抽屉的 Dialog 窗口撤下、主窗口重新拿到焦点后，再还给触发入口。
                // 关闭动画 / 窗口焦点回归的时机因输入方式（触摸、键盘、返回键）而异，
                // 多试两次；入口仍在组合里时 requestFocus 才会生效，失败就忽略。
                delay(120)
                runCatching { target.requestFocus() }
                delay(300)
                runCatching { target.requestFocus() }
            }
        }
    }
    val appearanceTrigger = remember { FocusRequester() }
    val moreTrigger = remember { FocusRequester() }

    Scaffold(
        snackbarHost = { SnackbarHost(snackbarHostState) },
        topBar = {
            // 顶栏只保留品牌与「外观」「更多」：不再出现旧三段页签。
            Surface(tonalElevation = 2.dp) {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .windowInsetsPadding(WindowInsets.statusBars)
                        .height(64.dp)
                        .padding(horizontal = 8.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Text(
                        text = "MicLink",
                        style = MaterialTheme.typography.titleLarge,
                        color = tokens.text1,
                        modifier = Modifier
                            .weight(1f)
                            .padding(start = 8.dp)
                    )
                    // 顶部「外观」入口：直接打开 04 外观抽屉（暖纸 / 夜墨 / 跟随系统）。
                    IconButton(
                        onClick = { openSheet(AuxSheet.APPEARANCE, appearanceTrigger, null) },
                        modifier = Modifier
                            .focusRequester(appearanceTrigger)
                            .calmFocusRing(24.dp)
                    ) {
                        Icon(
                            imageVector = Icons.Outlined.Palette,
                            contentDescription = stringResource(R.string.nav_appearance)
                        )
                    }
                    // 顶部「更多」入口：本次连接 / 采集设置 / 外观 / 帮助与关于。
                    IconButton(
                        onClick = { openSheet(AuxSheet.MORE, moreTrigger, null) },
                        modifier = Modifier
                            .focusRequester(moreTrigger)
                            .calmFocusRing(24.dp)
                    ) {
                        Icon(
                            imageVector = Icons.Outlined.MoreHoriz,
                            contentDescription = "更多"
                        )
                    }
                }
            }
        }
    ) { innerPadding ->
        Box(
            modifier = Modifier
                .padding(innerPadding)
                .fillMaxSize()
        ) {
            ConnectPage(
                vm = vm,
                scrollState = pageScroll,
                onStartClicked = onStartClicked,
                onReauthorizePermissions = onReauthorizePermissions,
                onRefreshEnvironment = onRefreshEnvironment,
                onOpenCaptureSettings = { from ->
                    openSheet(AuxSheet.CAPTURE_SETTINGS, from, null)
                },
                onOpenConnection = { from ->
                    openSheet(AuxSheet.CONNECTION, from, null)
                },
                onOpenTroubleshooting = { from ->
                    openSheet(AuxSheet.TROUBLESHOOTING, from, null)
                },
                onOpenHelp = { from ->
                    openSheet(AuxSheet.HELP, from, null)
                }
            )
        }
    }

    val sheet = activeSheet
    if (sheet != null) {
        key(sheet) {
            AuxSheetHost(
                vm = vm,
                active = sheet,
                helpTopic = helpTopic,
                onOpen = { next, topic -> openSheet(next, null, topic) },
                onClose = closeSheet
            )
        }
    }
}

/**
 * 「停止」二次确认弹窗（C-05 / D-15）：覆盖在当前目的地之上。
 *
 * 主页按钮与前台服务通知的「停止」共用本弹窗（同走
 * [MainViewModel.stopConfirmPending]）——单次误操作不应当不可逆。
 */
@Composable
private fun StopConfirmDialog(vm: MainViewModel, onConfirm: () -> Unit) {
    val state = vm.uiState
    val tokens = LocalMicLinkTokens.current
    if (!state.stopConfirmPending) {
        return
    }
    AlertDialog(
        onDismissRequest = { vm.consumeStopConfirmation() },
        title = { Text(stringResource(R.string.home_stop_confirm_title)) },
        text = { Text(stringResource(R.string.home_stop_confirm_text)) },
        confirmButton = {
            TextButton(
                onClick = {
                    vm.consumeStopConfirmation()
                    onConfirm()
                },
                modifier = Modifier.calmFocusRing(8.dp)
            ) {
                Text(
                    text = stringResource(R.string.home_stop_confirm_ok),
                    color = MaterialTheme.colorScheme.error
                )
            }
        },
        dismissButton = {
            TextButton(
                onClick = { vm.consumeStopConfirmation() },
                modifier = Modifier.calmFocusRing(8.dp)
            ) {
                Text(
                    text = stringResource(R.string.home_stop_confirm_cancel),
                    color = tokens.accentText
                )
            }
        }
    )
}

/**
 * 一次性错误弹窗（服务启动失败 / 端口非法等）。
 *
 * 与错误屏同一套分类：只显示事实、可能原因与下一步；原始错误码与技术细节
 * 只进「排查」，不在弹窗里直接抛出服务原文。确认后回到正常界面。
 */
@Composable
private fun ErrorDialog(vm: MainViewModel) {
    val error = vm.uiState.error
    if (error == null) {
        return
    }
    val tokens = LocalMicLinkTokens.current
    val story = Troubleshooting.classify(error)
    AlertDialog(
        onDismissRequest = { vm.consumeMessage() },
        title = { Text(story.title) },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                Text(story.fact)
                Text(
                    text = "可能原因",
                    style = MaterialTheme.typography.bodySmall,
                    fontWeight = FontWeight.SemiBold
                )
                Text(story.causes)
                Text(
                    text = "下一步",
                    style = MaterialTheme.typography.bodySmall,
                    fontWeight = FontWeight.SemiBold
                )
                Text(story.next)
            }
        },
        confirmButton = {
            TextButton(
                onClick = { vm.consumeMessage() },
                modifier = Modifier.calmFocusRing(8.dp)
            ) {
                Text(text = "知道了", color = tokens.accentText)
            }
        }
    )
}
