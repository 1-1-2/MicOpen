package com.miclink.open.ui.navigation

import android.provider.Settings
import androidx.activity.compose.BackHandler
import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.tween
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
import androidx.compose.material3.SegmentedButton
import androidx.compose.material3.SegmentedButtonDefaults
import androidx.compose.material3.SingleChoiceSegmentedButtonRow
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
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.pointer.PointerEventPass
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.hideFromAccessibility
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.miclink.open.AuxSheet
import com.miclink.open.HelpTopic
import com.miclink.open.MainViewModel
import com.miclink.open.R
import com.miclink.open.Troubleshooting
import com.miclink.open.ui.screen.AdvancedPage
import com.miclink.open.ui.screen.AuxSheetHost
import com.miclink.open.ui.screen.ConnectPage
import com.miclink.open.ui.screen.SourcePage
import com.miclink.open.ui.component.LocalMicLinkTokens
import com.miclink.open.ui.component.calmFocusRing
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch

/** R-05：设置类提示的停留时长（1.8s 自动消失，不用对话框打断）。 */
private const val SNACKBAR_DURATION_MS: Long = 1800L

/** R-33：切页位移时长（180ms；去 spring 回弹，点击即动）。 */
private const val TAB_SLIDE_MS: Int = 180

/**
 * AppNav -- 顶部三段导航（`连接 / 音源 / 高级`）+ 顶栏「外观」「更多」。
 *
 * 04 的辅助内容不再作为新页面：`外观`、`更多`、`本次连接`、`帮助与关于` 与现有的
 * `采集设置`、`排查` 一样从底部抽屉打开（[AuxSheetHost]），不改变准备 / 发射两态的主结构。
 * 抽屉状态集中在本层：从「更多」里再打开另一个抽屉时保留最初的触发入口，
 * 关闭最后一张抽屉后把焦点还给那个入口。
 *
 * 返回键：在「音源 / 高级」页回「连接」页，不退出 App；已在「连接」页则不拦截。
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

/** 外壳：顶栏 + 内容区（含返回键与 Snackbar）+ 04 辅助底部抽屉。 */
@Composable
private fun HomeShell(
    vm: MainViewModel,
    onStartClicked: () -> Unit,
    onReauthorizePermissions: () -> Unit,
    onRefreshEnvironment: () -> Unit
) {
    val tab = vm.homeTab
    val focus = vm.homeFocus
    val context = LocalContext.current
    val snackbarHostState = remember { SnackbarHostState() }

    // 返回键（R-12）：非「连接」页 → 回「连接」页，不退出 App
    BackHandler(enabled = tab != HomeTab.CONNECT) {
        vm.navigateBackFromTab()
    }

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

    // 三页各自的滚动状态提在本层（AnimatedContent 之上）：切页不重置滚动（R-12）。
    val connectScroll: ScrollState = rememberSaveable(saver = ScrollState.Saver) { ScrollState(0) }
    val sourceScroll: ScrollState = rememberSaveable(saver = ScrollState.Saver) { ScrollState(0) }
    val advancedScroll: ScrollState = rememberSaveable(saver = ScrollState.Saver) { ScrollState(0) }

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
            // 顶栏：普通 Row（无子组合、无槽位约束），三段用 M3 SegmentedButton。
            Surface(tonalElevation = 2.dp) {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .windowInsetsPadding(WindowInsets.statusBars)
                        .height(64.dp)
                        .padding(horizontal = 8.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    HomeTabRow(tab = tab, onSelect = vm::selectTab, modifier = Modifier.weight(1f))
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
            // ---- R-33：三页常驻组合，切页只做绘制层位移 ----
            val posAnim = remember { Animatable(tab.index.toFloat()) }
            LaunchedEffect(tab) {
                // 系统「移除动画」/ animator_duration_scale = 0：直接到位，不播 180ms 过渡。
                val animatorScale = runCatching {
                    Settings.Global.getFloat(
                        context.contentResolver,
                        Settings.Global.ANIMATOR_DURATION_SCALE,
                        1f
                    )
                }.getOrDefault(1f)
                if (tabTransitionEnabled(animatorScale)) {
                    posAnim.animateTo(
                        targetValue = tab.index.toFloat(),
                        animationSpec = tween(TAB_SLIDE_MS, easing = FastOutSlowInEasing)
                    )
                } else {
                    posAnim.snapTo(tab.index.toFloat())
                }
            }

            HomeTab.entries.forEach { page ->
                val active = isPageInteractive(page, tab)
                Box(
                    modifier = Modifier
                        .fillMaxSize()
                        .graphicsLayer {
                            translationX = pageOffsetUnits(page, posAnim.value) * size.width
                            alpha = pageAlpha(page, posAnim.value)
                        }
                        .then(
                            if (active) {
                                Modifier
                            } else {
                                // 非当前页：吞掉一切指针事件（否则点击会落到看不见的页上）
                                Modifier.pointerInput(page) {
                                    awaitPointerEventScope {
                                        while (true) {
                                            val event = awaitPointerEvent(PointerEventPass.Initial)
                                            event.changes.forEach { it.consume() }
                                        }
                                    }
                                }
                            }
                        )
                        .semantics {
                            if (!active) {
                                // 非当前页对无障碍"不存在"（读屏不会念到屏外的页）
                                hideFromAccessibility()
                            }
                        }
                ) {
                    when (page) {
                        HomeTab.CONNECT -> ConnectPage(
                            vm = vm,
                            scrollState = connectScroll,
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
                        HomeTab.SOURCE -> SourcePage(
                            vm = vm,
                            scrollState = sourceScroll,
                            focus = focus
                        )
                        HomeTab.ADVANCED -> AdvancedPage(
                            vm = vm,
                            scrollState = advancedScroll,
                            focus = focus,
                            onOpenAbout = { from ->
                                openSheet(AuxSheet.HELP, from, null)
                            }
                        )
                    }
                }
            }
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
 * 顶栏三段（R-12）：连接 / 音源 / 高级。
 *
 * 用 M3 [SegmentedButton]（`Surface(onClick)` + 48dp 最小触摸目标，与 IconButton
 * 同一家族）而不是裸 `Modifier.clickable`。
 */
@Composable
private fun HomeTabRow(tab: HomeTab, onSelect: (HomeTab) -> Unit, modifier: Modifier = Modifier) {
    SingleChoiceSegmentedButtonRow(modifier = modifier) {
        HOME_TAB_ORDER.forEachIndexed { index, item: HomeTab ->
            key(item) {
                SegmentedButton(
                    selected = item == tab,
                    onClick = { onSelect(item) },
                    shape = SegmentedButtonDefaults.itemShape(
                        index = index,
                        count = HOME_TAB_ORDER.size
                    ),
                    modifier = Modifier
                        .weight(1f)
                        .calmFocusRing(10.dp),
                    label = {
                        Text(
                            text = stringResource(tabLabelRes(item)),
                            style = MaterialTheme.typography.titleSmall,
                            fontWeight = if (item == tab) FontWeight.SemiBold else FontWeight.Normal,
                            maxLines = 1
                        )
                    }
                )
            }
        }
    }
}

/** 三段页 -> 标题文案。 */
private fun tabLabelRes(tab: HomeTab): Int = when (tab) {
    HomeTab.CONNECT -> R.string.tab_connect
    HomeTab.SOURCE -> R.string.tab_source
    HomeTab.ADVANCED -> R.string.tab_advanced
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
