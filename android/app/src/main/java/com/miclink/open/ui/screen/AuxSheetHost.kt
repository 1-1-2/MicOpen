package com.miclink.open.ui.screen

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.isSystemInDarkTheme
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
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.relocation.BringIntoViewRequester
import androidx.compose.foundation.relocation.bringIntoViewRequester
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.selectableGroup
import androidx.compose.foundation.selection.toggleable
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.outlined.KeyboardArrowRight
import androidx.compose.material.icons.outlined.Check
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.RadioButton
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.miclink.open.AppearanceContent
import com.miclink.open.AppearanceOption
import com.miclink.open.AuxSheet
import com.miclink.open.BuildConfig
import com.miclink.open.ConnectionHelpBlock
import com.miclink.open.ConnectionInfoRow
import com.miclink.open.ConnectionSheet
import com.miclink.open.HelpContent
import com.miclink.open.HelpTopic
import com.miclink.open.MainViewModel
import com.miclink.open.MoreSheet
import com.miclink.open.OpusEncoder
import com.miclink.open.R
import com.miclink.open.connectionSheetInput
import com.miclink.open.copyPlainText
import com.miclink.open.theme.AppPalette
import com.miclink.open.theme.CalmAppearance
import com.miclink.open.theme.CalmColors
import com.miclink.open.theme.ThemeMode
import com.miclink.open.theme.buildColorScheme
import com.miclink.open.theme.resolveForDevice
import com.miclink.open.theme.supportsDynamicColor
import com.miclink.open.ui.component.LocalMicLinkTokens
import com.miclink.open.ui.component.calmFocusRing

/**
 * 04 辅助底部抽屉的宿主：更多、本次连接、外观、帮助与关于，以及现有的采集设置。
 *
 * 所有内容都在 [CalmSheet] 的同一张可滚动纸片里呈现，不新增页面，也不改变
 * 准备 / 发射两态的主结构。抽屉之间可以互相跳转（例如「更多」→「本次连接」），
 * 关闭最后一张抽屉时由外层把焦点还给最初打开它的入口。
 */
@Composable
fun AuxSheetHost(
    vm: MainViewModel,
    active: AuxSheet,
    helpTopic: HelpTopic?,
    onOpen: (AuxSheet, HelpTopic?) -> Unit,
    onClose: () -> Unit
) {
    when (active) {
        AuxSheet.MORE -> MoreSheetView(
            vm = vm,
            onOpen = { sheet -> onOpen(sheet, null) },
            onClose = onClose
        )
        AuxSheet.CONNECTION -> ConnectionSheetView(
            vm = vm,
            onOpenHelp = { topic -> onOpen(AuxSheet.HELP, topic) },
            onClose = onClose
        )
        AuxSheet.APPEARANCE -> AppearanceSheetView(vm = vm, onClose = onClose)
        AuxSheet.TROUBLESHOOTING -> TroubleshootingDrawer(vm = vm, onDismiss = onClose)
        AuxSheet.HELP -> HelpSheetView(topic = helpTopic, onClose = onClose)
        AuxSheet.CAPTURE_SETTINGS -> CaptureSettingsDrawer(vm = vm, onDismiss = onClose)
    }
}

// ----------------------------------------------------------------------
// 更多
// ----------------------------------------------------------------------

@Composable
private fun MoreSheetView(
    vm: MainViewModel,
    onOpen: (AuxSheet) -> Unit,
    onClose: () -> Unit
) {
    val tokens = LocalMicLinkTokens.current
    val connection = ConnectionSheet.screen(vm.uiState.connectionSheetInput())
    val screen = MoreSheet.screen(connection)
    CalmSheet(
        tag = screen.tag,
        title = screen.title,
        subtitle = screen.subtitle,
        closeDescription = "关闭更多",
        onDismiss = onClose
    ) {
        Column(modifier = Modifier.fillMaxWidth()) {
            screen.rows.forEachIndexed { index, row ->
                val isLast = index == screen.rows.lastIndex
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .calmFocusRing(10.dp)
                        .clickable(role = Role.Button) { onOpen(row.sheet) }
                        .padding(vertical = 12.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Text(
                        text = row.key,
                        style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp),
                        color = tokens.text3,
                        modifier = Modifier.width(44.dp)
                    )
                    Column(modifier = Modifier.weight(1f)) {
                        Text(
                            text = row.title,
                            style = MaterialTheme.typography.bodyMedium.copy(
                                fontSize = 14.sp,
                                fontWeight = FontWeight.SemiBold
                            ),
                            color = tokens.text1
                        )
                        Text(
                            text = row.subtitle,
                            style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp, lineHeight = 19.sp),
                            color = tokens.text3
                        )
                    }
                    Icon(
                        imageVector = Icons.AutoMirrored.Outlined.KeyboardArrowRight,
                        contentDescription = null,
                        tint = tokens.text3
                    )
                }
                if (!isLast) HorizontalDivider(color = tokens.border)
            }
        }
    }
}

// ----------------------------------------------------------------------
// 本次连接
// ----------------------------------------------------------------------

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun ConnectionSheetView(
    vm: MainViewModel,
    onOpenHelp: (HelpTopic?) -> Unit,
    onClose: () -> Unit
) {
    val tokens = LocalMicLinkTokens.current
    val context = LocalContext.current
    val screen = ConnectionSheet.screen(vm.uiState.connectionSheetInput())
    if (screen == null) {
        // 会话在抽屉打开期间结束了：没有可展示的“本次连接”，收起而不是留下旧值。
        LaunchedEffect(Unit) { onClose() }
        return
    }
    var feedback by remember(screen.title, screen.subtitle) { mutableStateOf<String?>(null) }
    CalmSheet(
        tag = screen.tag,
        title = screen.title,
        subtitle = screen.subtitle,
        closeDescription = "关闭本次连接",
        onDismiss = onClose
    ) {
        Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
            Column(modifier = Modifier.fillMaxWidth()) {
                screen.rows.forEach { row ->
                    ConnectionRow(row)
                    HorizontalDivider(color = tokens.border)
                }
            }
            screen.helpBlocks.forEach { block -> ConnectionHelp(block) }
            screen.notes.forEach { note ->
                Text(
                    text = note,
                    style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp, lineHeight = 23.sp),
                    color = tokens.text2
                )
            }
            FlowRow(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(4.dp),
                verticalArrangement = Arrangement.spacedBy(0.dp)
            ) {
                TextButton(
                    onClick = {
                        val copied = copyPlainText(context, "MicLink 本次连接", screen.copyText)
                        feedback = if (copied) {
                            "已复制连接详情（不含口令）。"
                        } else {
                            "复制没有成功：系统剪贴板不可用。"
                        }
                    },
                    modifier = Modifier.calmFocusRing(8.dp)
                ) {
                    Text(
                        text = screen.copyLabel,
                        style = MaterialTheme.typography.bodyMedium.copy(
                            fontSize = 14.sp,
                            fontWeight = FontWeight.SemiBold
                        ),
                        color = tokens.accentText
                    )
                }
                if (screen.rereadLabel != null) {
                    TextButton(
                        onClick = {
                            vm.requestDirectReread()
                            feedback = "已请求再读取一次；拿到后这里会更新。"
                        },
                        modifier = Modifier.calmFocusRing(8.dp)
                    ) {
                        Text(
                            text = screen.rereadLabel,
                            style = MaterialTheme.typography.bodyMedium.copy(
                                fontSize = 14.sp,
                                fontWeight = FontWeight.SemiBold
                            ),
                            color = tokens.accentText
                        )
                    }
                }
                if (screen.helpLinkLabel != null) {
                    TextButton(
                        onClick = { onOpenHelp(screen.helpTopic) },
                        modifier = Modifier.calmFocusRing(8.dp)
                    ) {
                        Text(
                            text = screen.helpLinkLabel,
                            style = MaterialTheme.typography.bodyMedium.copy(
                                fontSize = 14.sp,
                                fontWeight = FontWeight.SemiBold
                            ),
                            color = tokens.accentText
                        )
                    }
                }
            }
            feedback?.let { message ->
                Text(
                    text = message,
                    style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp, lineHeight = 22.sp),
                    color = tokens.text2
                )
            }
        }
    }
}

@Composable
private fun ConnectionRow(row: ConnectionInfoRow) {
    val tokens = LocalMicLinkTokens.current
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .padding(vertical = 10.dp),
        verticalAlignment = Alignment.Top
    ) {
        Text(
            text = row.label,
            style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp, lineHeight = 22.sp),
            color = tokens.text3,
            modifier = Modifier
                .width(78.dp)
                .padding(top = 1.dp)
        )
        Text(
            text = row.value,
            style = MaterialTheme.typography.bodyMedium.copy(
                fontSize = 14.sp,
                lineHeight = 22.sp,
                fontWeight = if (row.label == "本机地址" || row.label == "组名") {
                    FontWeight.SemiBold
                } else {
                    FontWeight.Normal
                },
                fontFamily = FontFamily.SansSerif
            ),
            color = tokens.text1,
            modifier = Modifier.weight(1f)
        )
    }
}

@Composable
private fun ConnectionHelp(block: ConnectionHelpBlock) {
    val tokens = LocalMicLinkTokens.current
    Column(
        modifier = Modifier.fillMaxWidth(),
        verticalArrangement = Arrangement.spacedBy(2.dp)
    ) {
        Text(
            text = block.title,
            style = MaterialTheme.typography.bodyMedium.copy(
                fontSize = 14.sp,
                lineHeight = 22.sp,
                fontWeight = FontWeight.SemiBold
            ),
            color = tokens.text2
        )
        Text(
            text = block.body,
            style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp, lineHeight = 23.sp),
            color = tokens.text2
        )
    }
}

// ----------------------------------------------------------------------
// 外观
// ----------------------------------------------------------------------

@Composable
private fun AppearanceSheetView(vm: MainViewModel, onClose: () -> Unit) {
    val tokens = LocalMicLinkTokens.current
    val context = LocalContext.current
    val state = vm.themeState
    var legacyExpanded by rememberSaveable {
        mutableStateOf(state.appearance == CalmAppearance.CUSTOM)
    }
    val dark = when (state.mode) {
        ThemeMode.SYSTEM -> isSystemInDarkTheme()
        ThemeMode.LIGHT -> false
        ThemeMode.DARK -> true
    }
    val dynamicSupported = supportsDynamicColor()
    val effectivePalette = state.palette.resolveForDevice(dynamicSupported)
    val presets = remember { AppPalette.PRESETS }
    val tileSchemes = remember(presets, dark) {
        presets.associateWith { buildColorScheme(context, ThemeMode.SYSTEM, it, false, dark) }
    }

    CalmSheet(
        tag = "外观",
        title = "让它安静一点",
        subtitle = "挑一种你想一直看着的纸面。",
        closeDescription = "关闭外观",
        onDismiss = onClose
    ) {
        Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
            Column(
                modifier = Modifier.selectableGroup(),
                verticalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                AppearanceContent.options.forEach { option ->
                    AppearanceOptionRow(
                        option = option,
                        selected = state.appearance == option.appearance,
                        onClick = { vm.onAppearanceChanged(option.appearance) }
                    )
                }
            }
            Text(
                text = AppearanceContent.note,
                style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp, lineHeight = 22.sp),
                color = tokens.text3
            )
            HorizontalDivider(color = tokens.border)

            // 现有外观能力保留在第二层：动态取色、8 套预置色板、旧主题模式与 AMOLED 纯黑。
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .calmFocusRing(10.dp)
                    .clickable(role = Role.Button) { legacyExpanded = !legacyExpanded }
                    .padding(vertical = 8.dp)
                    .semantics { stateDescription = if (legacyExpanded) "已展开" else "已收起" },
                verticalAlignment = Alignment.CenterVertically
            ) {
                Column(modifier = Modifier.weight(1f)) {
                    Text(
                        text = AppearanceContent.legacyTitle,
                        style = MaterialTheme.typography.bodyMedium.copy(
                            fontSize = 14.sp,
                            fontWeight = FontWeight.SemiBold
                        ),
                        color = tokens.text1
                    )
                    Text(
                        text = AppearanceContent.legacyHint,
                        style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp, lineHeight = 19.sp),
                        color = tokens.text3
                    )
                }
                Text(
                    text = if (legacyExpanded) "收起" else "展开",
                    style = MaterialTheme.typography.bodyMedium.copy(
                        fontSize = 14.sp,
                        fontWeight = FontWeight.SemiBold
                    ),
                    color = tokens.accentText
                )
            }

            if (legacyExpanded) {
                LegacyAppearanceSection(
                    vm = vm,
                    state = state,
                    dark = dark,
                    dynamicSupported = dynamicSupported,
                    effectivePalette = effectivePalette,
                    presets = presets,
                    tileSchemes = tileSchemes
                )
            }
        }
    }
}

@Composable
private fun AppearanceOptionRow(
    option: AppearanceOption,
    selected: Boolean,
    onClick: () -> Unit
) {
    val tokens = LocalMicLinkTokens.current
    val shape = RoundedCornerShape(11.dp)
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .calmFocusRing(11.dp)
            .clip(shape)
            .background(if (selected) tokens.accentContainer else Color.Transparent)
            .border(1.dp, if (selected) tokens.accent else tokens.border, shape)
            .selectable(selected = selected, role = Role.RadioButton, onClick = onClick)
            .padding(horizontal = 12.dp, vertical = 11.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        AppearanceSwatch(option.appearance)
        Spacer(Modifier.width(10.dp))
        Column(modifier = Modifier.weight(1f)) {
            Text(
                text = option.title,
                style = MaterialTheme.typography.bodyMedium.copy(
                    fontSize = 14.sp,
                    fontWeight = FontWeight.SemiBold
                ),
                color = tokens.text1
            )
            Text(
                text = option.description,
                style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp, lineHeight = 18.sp),
                color = tokens.text3
            )
        }
        if (selected) {
            Spacer(Modifier.width(6.dp))
            Icon(
                imageVector = Icons.Outlined.Check,
                contentDescription = null,
                tint = tokens.accentText,
                modifier = Modifier.size(16.dp)
            )
        }
    }
}

/** 暖纸 / 夜墨 / 跟随系统的小色样：纸、墨、强调色三点。 */
@Composable
private fun AppearanceSwatch(appearance: CalmAppearance) {
    val colors = when (appearance) {
        CalmAppearance.PAPER -> listOf(CalmColors.paper, CalmColors.ink, CalmColors.persimmon)
        CalmAppearance.NIGHT -> listOf(CalmColors.night, CalmColors.nightInk, CalmColors.persimmonNight)
        CalmAppearance.SYSTEM, CalmAppearance.CUSTOM ->
            listOf(CalmColors.paper, CalmColors.night, CalmColors.moss)
    }
    Row(horizontalArrangement = Arrangement.spacedBy(4.dp)) {
        colors.forEach { color ->
            Box(
                modifier = Modifier
                    .size(14.dp)
                    .clip(CircleShape)
                    .background(color)
                    .border(1.dp, CalmColors.line.copy(alpha = 0.6f), CircleShape)
            )
        }
    }
}

@Composable
private fun LegacyAppearanceSection(
    vm: MainViewModel,
    state: com.miclink.open.theme.ThemeState,
    dark: Boolean,
    dynamicSupported: Boolean,
    effectivePalette: AppPalette,
    presets: List<AppPalette.Seed>,
    tileSchemes: Map<AppPalette.Seed, androidx.compose.material3.ColorScheme>
) {
    val tokens = LocalMicLinkTokens.current
    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Text(
            text = stringResource(R.string.theme_section_mode),
            style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp),
            color = tokens.text3
        )
        Column(modifier = Modifier.selectableGroup()) {
            ThemeMode.entries.forEach { mode ->
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .heightIn(min = 44.dp)
                        .calmFocusRing(10.dp)
                        .selectable(
                            selected = state.mode == mode,
                            role = Role.RadioButton,
                            onClick = { vm.onThemeModeChanged(mode) }
                        ),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    RadioButton(selected = state.mode == mode, onClick = null)
                    Spacer(Modifier.width(4.dp))
                    Text(
                        text = stringResource(themeModeLabelRes(mode)),
                        style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp),
                        color = tokens.text1
                    )
                }
            }
        }

        Text(
            text = stringResource(R.string.theme_section_palette),
            style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp),
            color = tokens.text3
        )
        if (dynamicSupported) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .heightIn(min = 44.dp)
                    .calmFocusRing(10.dp)
                    .selectable(
                        selected = state.palette == AppPalette.Dynamic,
                        role = Role.RadioButton,
                        onClick = { vm.onThemePaletteChanged(AppPalette.Dynamic) }
                    ),
                verticalAlignment = Alignment.CenterVertically
            ) {
                RadioButton(selected = state.palette == AppPalette.Dynamic, onClick = null)
                Spacer(Modifier.width(4.dp))
                Column {
                    Text(
                        text = stringResource(R.string.palette_dynamic),
                        style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp),
                        color = tokens.text1
                    )
                    Text(
                        text = stringResource(R.string.palette_dynamic_hint),
                        style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp, lineHeight = 18.sp),
                        color = tokens.text3
                    )
                }
            }
        } else {
            Text(
                text = stringResource(
                    R.string.theme_dynamic_unsupported,
                    stringResource(paletteLabelRes(effectivePalette))
                ),
                style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp, lineHeight = 19.sp),
                color = tokens.text3
            )
        }

        presets.chunked(2).forEach { row ->
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                row.forEach { seed ->
                    PaletteTile(
                        seed = seed,
                        scheme = tileSchemes[seed],
                        selected = (state.palette as? AppPalette.Seed)?.id == seed.id,
                        onClick = { vm.onThemePaletteChanged(seed) },
                        modifier = Modifier.weight(1f)
                    )
                }
                if (row.size == 1) Spacer(Modifier.weight(1f))
            }
        }

        Row(
            modifier = Modifier
                .fillMaxWidth()
                .heightIn(min = 48.dp)
                .calmFocusRing(10.dp, enabled = dark)
                .toggleable(
                    value = state.amoled,
                    enabled = dark,
                    role = Role.Switch,
                    onValueChange = { vm.onThemeAmoledChanged(it) }
                ),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = stringResource(R.string.theme_section_amoled),
                    style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp),
                    color = tokens.text1
                )
                Text(
                    text = if (dark) {
                        stringResource(R.string.theme_amoled_hint)
                    } else {
                        stringResource(R.string.theme_amoled_unavailable)
                    },
                    style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp, lineHeight = 18.sp),
                    color = tokens.text3
                )
            }
            Switch(
                checked = state.amoled,
                onCheckedChange = null,
                enabled = dark
            )
        }
    }
}

@Composable
private fun PaletteTile(
    seed: AppPalette.Seed,
    scheme: androidx.compose.material3.ColorScheme?,
    selected: Boolean,
    onClick: () -> Unit,
    modifier: Modifier = Modifier
) {
    val tokens = LocalMicLinkTokens.current
    val shape = RoundedCornerShape(10.dp)
    Column(
        modifier = modifier
            .calmFocusRing(10.dp)
            .clip(shape)
            .border(
                width = if (selected) 1.5.dp else 1.dp,
                color = if (selected) tokens.accent else tokens.border,
                shape = shape
            )
            .selectable(selected = selected, role = Role.RadioButton, onClick = onClick)
            .padding(8.dp)
    ) {
        Row(horizontalArrangement = Arrangement.spacedBy(4.dp)) {
            val swatches = if (scheme != null) {
                listOf(scheme.primary, scheme.secondary, scheme.tertiary, scheme.surfaceContainerHighest)
            } else {
                listOf(seed.seedColor, seed.seedColor, seed.seedColor, seed.seedColor)
            }
            swatches.forEach { color ->
                Box(
                    modifier = Modifier
                        .size(12.dp)
                        .clip(CircleShape)
                        .background(color)
                )
            }
        }
        Spacer(Modifier.height(4.dp))
        Text(
            text = stringResource(seed.labelRes),
            style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp),
            color = tokens.text1
        )
    }
}

private fun themeModeLabelRes(mode: ThemeMode): Int = when (mode) {
    ThemeMode.SYSTEM -> R.string.theme_mode_system
    ThemeMode.LIGHT -> R.string.theme_mode_light
    ThemeMode.DARK -> R.string.theme_mode_dark
}

private fun paletteLabelRes(palette: AppPalette): Int = when (palette) {
    AppPalette.Dynamic -> R.string.palette_dynamic
    is AppPalette.Seed -> palette.labelRes
}

// ----------------------------------------------------------------------
// 帮助与关于
// ----------------------------------------------------------------------

@Composable
private fun HelpSheetView(topic: HelpTopic?, onClose: () -> Unit) {
    val tokens = LocalMicLinkTokens.current
    val passphraseAnchor = remember { BringIntoViewRequester() }
    LaunchedEffect(topic) {
        if (topic == HelpTopic.PASSPHRASE) {
            withFrameNanos { }
            runCatching { passphraseAnchor.bringIntoView() }
        }
    }
    CalmSheet(
        tag = HelpContent.TAG,
        title = HelpContent.TITLE,
        subtitle = null,
        closeDescription = "关闭帮助与关于",
        onDismiss = onClose
    ) {
        Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
            // ---- 关于 ----
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(bottom = 4.dp),
                verticalArrangement = Arrangement.spacedBy(4.dp)
            ) {
                Text(
                    text = "MicLink",
                    style = MaterialTheme.typography.headlineSmall.copy(
                        fontSize = 20.sp,
                        lineHeight = 28.sp,
                        fontWeight = FontWeight.SemiBold
                    ),
                    color = tokens.text1
                )
                Text(
                    text = HelpContent.BRAND_LINE,
                    style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp, lineHeight = 23.sp),
                    color = tokens.text2
                )
                Text(
                    text = HelpContent.EDITION,
                    style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp),
                    color = tokens.text3
                )
            }
            HorizontalDivider(color = tokens.border)

            // ---- 常见问题（保留原型的四条，并补上口令找不到时的相关帮助）----
            HelpSectionTitle("常见问题")
            HelpContent.faqs.forEach { faq ->
                val highlighted = faq.topic != null && faq.topic == topic
                Column(
                    modifier = Modifier
                        .fillMaxWidth()
                        .then(
                            if (faq.topic == HelpTopic.PASSPHRASE) {
                                Modifier.bringIntoViewRequester(passphraseAnchor)
                            } else {
                                Modifier
                            }
                        )
                        .clip(RoundedCornerShape(8.dp))
                        .background(if (highlighted) tokens.accentContainer else Color.Transparent)
                        .padding(
                            horizontal = if (highlighted) 10.dp else 0.dp,
                            vertical = 4.dp
                        ),
                    verticalArrangement = Arrangement.spacedBy(2.dp)
                ) {
                    Text(
                        text = faq.question,
                        style = MaterialTheme.typography.bodyMedium.copy(
                            fontSize = 14.sp,
                            lineHeight = 22.sp,
                            fontWeight = FontWeight.SemiBold
                        ),
                        color = tokens.text1
                    )
                    Text(
                        text = faq.answer,
                        style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp, lineHeight = 23.sp),
                        color = tokens.text2
                    )
                }
            }
            HorizontalDivider(color = tokens.border)

            // ---- 既有帮助内容：使用方式 / 连接与兼容性 / 版本 / 开源许可 ----
            HelpSection(HelpContent.USAGE_TITLE, HelpContent.USAGE_BODY)
            HelpSection(
                HelpContent.PROTOCOL_TITLE,
                HelpContent.PROTOCOL_BODY + "\n" + HelpContent.PROTOCOL_NOTE
            )

            HelpSectionTitle(HelpContent.VERSION_TITLE)
            // remember：nativeVersion() 走 JNI，且会触发 native 库加载，不该随重组反复调。
            val opusVersion = remember { OpusEncoder.libraryVersion() }
            HelpValueRow(
                HelpContent.APP_VERSION_LABEL,
                "${BuildConfig.VERSION_NAME} (${BuildConfig.VERSION_CODE})"
            )
            HelpValueRow(HelpContent.OPUS_VERSION_LABEL, opusVersion)
            HorizontalDivider(color = tokens.border)

            HelpSectionTitle(HelpContent.LICENSES_TITLE)
            Text(
                text = HelpContent.LICENSES_INTRO,
                style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp, lineHeight = 19.sp),
                color = tokens.text3
            )
            HelpContent.licenses.forEach { license ->
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(vertical = 2.dp),
                    horizontalArrangement = Arrangement.spacedBy(12.dp),
                    verticalAlignment = Alignment.Top
                ) {
                    Text(
                        text = license.name,
                        style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp, lineHeight = 22.sp),
                        color = tokens.text1,
                        modifier = Modifier.weight(1f)
                    )
                    Text(
                        text = license.license,
                        style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp, lineHeight = 22.sp),
                        color = tokens.text3,
                        modifier = Modifier.weight(1f)
                    )
                }
            }
        }
    }
}

@Composable
private fun HelpSectionTitle(title: String) {
    Text(
        text = title,
        style = MaterialTheme.typography.bodyMedium.copy(
            fontSize = 14.sp,
            fontWeight = FontWeight.SemiBold
        ),
        color = LocalMicLinkTokens.current.text1
    )
}

@Composable
private fun HelpSection(title: String, body: String) {
    val tokens = LocalMicLinkTokens.current
    Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
        HelpSectionTitle(title)
        Text(
            text = body,
            style = MaterialTheme.typography.bodyMedium.copy(fontSize = 14.sp, lineHeight = 23.sp),
            color = tokens.text2
        )
    }
}

@Composable
private fun HelpValueRow(label: String, value: String) {
    val tokens = LocalMicLinkTokens.current
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .padding(vertical = 2.dp),
        verticalAlignment = Alignment.Top
    ) {
        Text(
            text = label,
            style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.sp, lineHeight = 22.sp),
            color = tokens.text3,
            modifier = Modifier.width(96.dp)
        )
        Text(
            text = value,
            style = MaterialTheme.typography.bodyMedium.copy(
                fontSize = 14.sp,
                lineHeight = 22.sp,
                fontFamily = FontFamily.SansSerif
            ),
            color = tokens.text1,
            modifier = Modifier.weight(1f)
        )
    }
}
