package com.miclink.open

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.junit.runners.JUnit4

/**
 * 04 辅助抽屉的纯 JVM 展示派生测试：
 *  - 「本次连接」只显示真正用到的信息（地址 / 组信息 / 采样率 / 调试音）；
 *  - 可复制的详情与界面正文绝不包含明文口令；口令缺失时给出去哪里找的说明与相关帮助；
 *  - 「更多」只列出真实存在的辅助入口，会话外不显示「本次连接」；
 *  - 「帮助与关于」保留既有内容，且与 04 当前操作（开始采集 / 停止采集 / 发送静音）一致。
 */
@RunWith(JUnit4::class)
class AuxSheetsTest {

    private fun input(
        state: String = MicCaptureService.STATE_LISTENING,
        stopping: Boolean = false,
        revalidating: Boolean = false,
        adjusting: Boolean = false,
        mode: ConnectionMode? = ConnectionMode.WIFI,
        debugTone: Boolean = false,
        listeningAddress: String = "",
        controlPortText: String = "8125",
        negotiatedSampleRate: Int = 0,
        directGroup: DirectGroupCredential? = null
    ): ConnectionSheetInput = ConnectionSheetInput(
        state = state,
        stopping = stopping,
        revalidating = revalidating,
        adjusting = adjusting,
        mode = mode,
        debugTone = debugTone,
        listeningAddress = listeningAddress,
        controlPortText = controlPortText,
        negotiatedSampleRate = negotiatedSampleRate,
        directGroup = directGroup
    )

    private fun ConnectionSheetScreen.row(label: String): ConnectionInfoRow =
        rows.firstOrNull { it.label == label } ?: error("缺少「$label」一行：${rows.map { it.label }}")

    private fun ConnectionSheetScreen.block(title: String): ConnectionHelpBlock =
        helpBlocks.firstOrNull { it.title == title } ?: error("缺少「$title」说明块")

    // ------------------------------------------------------------------
    // 只显示真正用到的信息
    // ------------------------------------------------------------------

    @Test
    fun idleHasNoCurrentConnectionSheet() {
        assertNull(ConnectionSheet.screen(input(state = MicCaptureService.STATE_IDLE)))
        assertNull(ConnectionSheet.screen(input(state = MicCaptureService.STATE_STOPPED)))
        assertNull(ConnectionSheet.screen(MainUiState().connectionSheetInput()))
    }

    @Test
    fun wifiWaitingShowsRealAddressPortAndNegotiatedSampleRate() {
        val screen = ConnectionSheet.screen(
            input(
                state = MicCaptureService.STATE_LISTENING,
                mode = ConnectionMode.WIFI,
                listeningAddress = "192.168.1.5:8125",
                negotiatedSampleRate = 48000
            )
        )!!
        assertEquals("本次连接", screen.tag)
        assertEquals("正在使用的连接", screen.title)
        assertTrue(screen.subtitle.contains("Wi-Fi"))
        assertTrue(screen.subtitle.contains("等待电脑"))

        assertEquals("192.168.1.5", screen.row("本机地址").value)
        assertEquals("8125", screen.row("控制端口").value)
        assertEquals("48 kHz（本次协商值）", screen.row("采样率").value)
        // Wi-Fi 不使用口令、调试音或 ADB 的说明。
        assertTrue(screen.rows.none { it.label == "口令" || it.label == "声音来自" })
        assertTrue(screen.helpBlocks.none { it.title == "电脑还需要" })

        val howTo = screen.block("电脑上怎么填")
        assertTrue(howTo.body.contains("Wi-Fi"))
        assertTrue(howTo.body.contains("更多连接设置"))
        assertTrue(howTo.body.contains("8125"))
        assertTrue(howTo.body.contains("媒体端口留空"))

        // 可复制详情包含真正用到的字段，不夹带无关内容。
        assertTrue(screen.copyText.contains("本机地址：192.168.1.5"))
        assertTrue(screen.copyText.contains("控制端口：8125"))
        assertTrue(screen.copyText.contains("采样率：48 kHz（本次协商值）"))
        assertEquals("复制连接详情", screen.copyLabel)
    }

    @Test
    fun sampleRateIsHonestBeforeTheComputerNegotiatesIt() {
        val waiting = ConnectionSheet.screen(input(state = MicCaptureService.STATE_LISTENING))!!
        assertEquals("等待电脑协商（默认 48 kHz）", waiting.row("采样率").value)
        val sending = ConnectionSheet.screen(
            input(state = MicCaptureService.STATE_STREAMING, listeningAddress = "192.168.1.5:8125")
        )!!
        // 已推流却还没收到协商值：如实写“尚未协商”，不能假装还在等。
        assertEquals("尚未协商（默认 48 kHz）", sending.row("采样率").value)
        val negotiated = ConnectionSheet.screen(
            input(
                state = MicCaptureService.STATE_STREAMING,
                listeningAddress = "192.168.1.5:8125",
                negotiatedSampleRate = 16000
            )
        )!!
        assertEquals("16 kHz（本次协商值）", negotiated.row("采样率").value)
        val error = ConnectionSheet.screen(
            input(state = MicCaptureService.STATE_ERROR, mode = ConnectionMode.WIFI)
        )!!
        assertEquals("未协商（默认 48 kHz）", error.row("采样率").value)
    }

    @Test
    fun debugToneIsShownAsTheActualSourceWithoutMicrophoneClaims() {
        val screen = ConnectionSheet.screen(
            input(
                state = MicCaptureService.STATE_STREAMING,
                mode = ConnectionMode.WIFI,
                debugTone = true,
                listeningAddress = "192.168.1.5:8125"
            )
        )!!
        val source = screen.row("声音来自").value
        assertTrue(source.contains("调试音"))
        assertTrue(source.contains("不打开麦克风"))
        assertTrue(source.contains("不经过系统效果"))
        assertTrue(screen.notes.any { it.contains("调试音") })
    }

    // ------------------------------------------------------------------
    // 无线直连：组信息 / 口令缺失说明 / 不显示明文口令
    // ------------------------------------------------------------------

    @Test
    fun directWithPassphraseShowsGroupButNeverPlaintextInDetailsOrCopy() {
        val passphrase = "linen-8426"
        val credential = DirectGroupCredential(
            networkName = "MicLink-Quiet-5",
            passphrase = passphrase,
            bandHint = "手机当前 Wi-Fi 在 2.4GHz"
        )
        val screen = ConnectionSheet.screen(
            input(state = MicCaptureService.STATE_LISTENING, mode = ConnectionMode.DIRECT, directGroup = credential)
        )!!
        assertTrue(screen.subtitle.contains("无线直连"))
        assertEquals("MicLink-Quiet-5", screen.row("组名").value)
        val passRow = screen.row("口令").value
        assertTrue(passRow.contains("已由系统提供"))
        assertTrue(passRow.contains("不显示口令"))
        // 正文、说明、备注、可复制详情都不能出现明文口令。
        val visible = buildList {
            add(screen.title)
            add(screen.subtitle)
            screen.rows.forEach { add(it.value) }
            screen.helpBlocks.forEach { add(it.body) }
            addAll(screen.notes)
        }.joinToString("\n")
        assertFalse("界面详情不得显示明文口令", visible.contains(passphrase))
        assertFalse("可复制详情不得显示明文口令", screen.copyText.contains(passphrase))
        assertTrue(screen.copyText.contains("组名：MicLink-Quiet-5"))
        assertTrue(screen.copyText.contains("口令：已由系统提供（详情不显示口令）"))
        // 口令可用时不需要“缺失”说明、再读取或相关帮助。
        assertNull(screen.rereadLabel)
        assertNull(screen.helpLinkLabel)
        assertNull(screen.helpTopic)

        val howTo = screen.block("电脑上怎么填")
        assertTrue(howTo.body.contains("无线直连"))
        assertTrue(howTo.body.contains("组名"))
        assertTrue(howTo.body.contains("口令"))
        assertTrue(howTo.body.contains("无线网卡"))
    }

    @Test
    fun missingPassphraseShowsFactGuidanceRereadAndLinkToRelatedHelp() {
        val credential = DirectGroupCredential(
            networkName = "MicLink-Quiet-5",
            passphrase = null,
            bandHint = "手机当前 Wi-Fi 在 2.4GHz"
        )
        val screen = ConnectionSheet.screen(
            input(state = MicCaptureService.STATE_LISTENING, mode = ConnectionMode.DIRECT, directGroup = credential)
        )!!
        assertEquals("MicLink-Quiet-5", screen.row("组名").value)
        assertEquals("系统未提供", screen.row("口令").value)
        assertTrue(screen.notes.any { it.contains("设置 › WLAN › 高级 › 无线直连") })
        assertEquals("再读取一次", screen.rereadLabel)
        assertNotNull(screen.helpLinkLabel)
        assertTrue(screen.helpLinkLabel!!.contains("帮助"))
        assertEquals(HelpTopic.PASSPHRASE, screen.helpTopic)
        // 可复制详情写明缺失事实，不出现空口令，也不伪造口令。
        assertTrue(screen.copyText.contains("口令：系统未提供"))
        assertFalse(screen.copyText.contains("口令：\n"))
        assertFalse(screen.copyText.contains("口令： "))

        // 空白口令同样按缺失处理，不当作真实口令展示。
        for (blank in listOf("", "   ", "\t")) {
            val blankScreen = ConnectionSheet.screen(
                input(
                    state = MicCaptureService.STATE_LISTENING,
                    mode = ConnectionMode.DIRECT,
                    directGroup = credential.copy(passphrase = blank)
                )
            )!!
            assertEquals("系统未提供", blankScreen.row("口令").value)
            assertEquals(HelpTopic.PASSPHRASE, blankScreen.helpTopic)
        }
    }

    @Test
    fun directPendingGroupIsHonestInsteadOfClaimingPassphraseIsMissing() {
        val screen = ConnectionSheet.screen(
            input(state = MicCaptureService.STATE_LISTENING, mode = ConnectionMode.DIRECT, directGroup = null)
        )!!
        assertEquals("尚未读取到", screen.row("组名").value)
        assertEquals("尚未读取到", screen.row("口令").value)
        assertTrue(screen.notes.any { it.contains("正在向系统读取") })
        assertTrue(screen.rows.none { it.value == "系统未提供" })
        assertEquals("再读取一次", screen.rereadLabel)
        assertNull(screen.helpTopic)
        assertFalse(screen.copyText.contains("系统未提供"))
    }

    @Test
    fun directGroupWithBlankNameIsNotShownAsARealGroup() {
        val credential = DirectGroupCredential(networkName = "   ", passphrase = "linen-8426", bandHint = "")
        val screen = ConnectionSheet.screen(
            input(state = MicCaptureService.STATE_LISTENING, mode = ConnectionMode.DIRECT, directGroup = credential)
        )!!
        assertEquals("尚未读取到", screen.row("组名").value)
        assertFalse(screen.copyText.contains("linen-8426"))
    }

    // ------------------------------------------------------------------
    // 蓝牙 / USB：不显示用不到的字段
    // ------------------------------------------------------------------

    @Test
    fun bluetoothShowsPairingGuidanceAndNoPort() {
        val screen = ConnectionSheet.screen(
            input(state = MicCaptureService.STATE_LISTENING, mode = ConnectionMode.BLUETOOTH)
        )!!
        assertEquals(listOf("采样率"), screen.rows.map { it.label })
        val howTo = screen.block("电脑上怎么填")
        assertTrue(howTo.body.contains("蓝牙"))
        assertTrue(howTo.body.contains("配对"))
        assertFalse(screen.copyText.contains("控制端口"))
        assertFalse(screen.copyText.contains("本机地址"))
    }

    @Test
    fun usbShowsAdbRequirementAndNoPort() {
        val screen = ConnectionSheet.screen(
            input(state = MicCaptureService.STATE_LISTENING, mode = ConnectionMode.USB)
        )!!
        assertEquals(listOf("采样率"), screen.rows.map { it.label })
        val needs = screen.block("电脑还需要")
        assertTrue(needs.body.contains("ADB"))
        assertTrue(needs.body.contains("Platform-Tools"))
        val howTo = screen.block("电脑上怎么填")
        assertTrue(howTo.body.contains("USB"))
        assertTrue(howTo.body.contains("数据线"))
        assertFalse(screen.copyText.contains("控制端口"))
        assertFalse(screen.copyText.contains("本机地址"))
    }

    // ------------------------------------------------------------------
    // 状态：错误后的“刚才的连接”、运行中不可换方式
    // ------------------------------------------------------------------

    @Test
    fun errorStateShowsTheFinishedConnectionAndHowToStartOver() {
        val screen = ConnectionSheet.screen(
            input(
                state = MicCaptureService.STATE_ERROR,
                mode = ConnectionMode.WIFI,
                listeningAddress = "192.168.1.5:8125"
            )
        )!!
        assertEquals("刚才的连接", screen.title)
        assertTrue(screen.subtitle.contains("Wi-Fi"))
        assertTrue(screen.subtitle.contains("已结束"))
        assertTrue(screen.notes.any { it.contains("这次采集已经结束") })
        assertTrue(screen.copyText.contains("状态：已结束"))
        assertTrue(screen.copyText.contains("本机地址：192.168.1.5"))
        assertTrue(screen.copyText.contains("控制端口：8125"))
    }

    @Test
    fun liveSessionSaysModeAndStartConditionsCannotChangeUntilStopped() {
        val screen = ConnectionSheet.screen(
            input(state = MicCaptureService.STATE_STREAMING, listeningAddress = "192.168.1.5:8125")
        )!!
        assertTrue(screen.notes.any { it.contains("现在不能换连接方式") && it.contains("停止采集后") })
        assertTrue(screen.notes.any { it.contains("控制端口") && it.contains("停止后才能改") })
    }

    @Test
    fun mainUiStateForwardsSessionFieldsIntoTheConnectionSheet() {
        val state = MainUiState(
            state = MicCaptureService.STATE_LISTENING,
            selection = TransportSelection(ConnectionMode.WIFI, directPhoneGo = true),
            listeningAddress = "192.168.1.5:8125",
            controlPortText = "8125",
            negotiatedSampleRate = 48000
        )
        val screen = ConnectionSheet.screen(state.connectionSheetInput())!!
        assertEquals("192.168.1.5", screen.row("本机地址").value)
        assertEquals("48 kHz（本次协商值）", screen.row("采样率").value)

        val direct = state.copy(
            selection = TransportSelection(ConnectionMode.DIRECT, directPhoneGo = true),
            directGroup = DirectGroupCredential("MicLink-Quiet-5", "linen-8426", "")
        )
        val directScreen = ConnectionSheet.screen(direct.connectionSheetInput())!!
        assertEquals("MicLink-Quiet-5", directScreen.row("组名").value)
        assertFalse(directScreen.copyText.contains("linen-8426"))
    }

    // ------------------------------------------------------------------
    // 「更多」：只列真实辅助入口
    // ------------------------------------------------------------------

    @Test
    fun moreSheetListsAuxiliaryEntriesAndOnlyShowsCurrentConnectionDuringASession() {
        val idle = MoreSheet.screen(connection = null)
        assertEquals("更多", idle.tag)
        assertEquals(
            listOf(
                AuxSheet.CAPTURE_SETTINGS,
                AuxSheet.APPEARANCE,
                AuxSheet.TROUBLESHOOTING,
                AuxSheet.HELP
            ),
            idle.rows.map { it.sheet }
        )
        assertEquals(
            listOf("采集设置", "外观", "排查", "帮助与关于"),
            idle.rows.map { it.title }
        )

        val connection = ConnectionSheet.screen(
            input(state = MicCaptureService.STATE_LISTENING, listeningAddress = "192.168.1.5:8125")
        )!!
        val live = MoreSheet.screen(connection = connection)
        assertEquals(
            listOf(
                AuxSheet.CONNECTION,
                AuxSheet.CAPTURE_SETTINGS,
                AuxSheet.APPEARANCE,
                AuxSheet.TROUBLESHOOTING,
                AuxSheet.HELP
            ),
            live.rows.map { it.sheet }
        )
        assertEquals(connection.subtitle, live.rows.first().subtitle)
        // 排查入口指向真实的日志抽屉（票 15），不出现原型演示字样。
        val troubleshooting = live.rows.first { it.sheet == AuxSheet.TROUBLESHOOTING }
        assertTrue(troubleshooting.subtitle.contains("日志"))
        assertTrue(troubleshooting.subtitle.contains("复制"))
        val allText = live.rows.joinToString("\n") { it.key + it.title + it.subtitle }
        assertFalse(allText.contains("原型"))
    }

    // ------------------------------------------------------------------
    // 帮助与关于：保留既有内容，与 04 当前操作一致
    // ------------------------------------------------------------------

    @Test
    fun helpKeepsExistingContentAndMatches04Operations() {
        assertTrue(HelpContent.USAGE_BODY.contains("开始采集"))
        assertTrue(HelpContent.USAGE_BODY.contains("停止采集"))
        assertFalse("旧版的「启动」说法已过时", HelpContent.USAGE_BODY.contains("点「启动」"))
        assertTrue(HelpContent.PROTOCOL_BODY.contains("虚拟麦克风"))
        assertTrue(HelpContent.PROTOCOL_NOTE.contains("WO Mic"))
        assertTrue(HelpContent.EDITION.contains("04"))

        // 原型的四条 FAQ 一条不少，且补上口令找不到时的相关帮助。
        val questions = HelpContent.faqs.map { it.question }
        assertTrue(questions.any { it.contains("电脑找不到手机") })
        assertTrue(questions.any { it.contains("电脑连上了，却没有声音") })
        assertTrue(questions.any { it.contains("为什么停止后") })
        assertTrue(questions.any { it.contains("设置选了，为什么和实际不一样") })

        val passphrase = HelpContent.faqs.first { it.topic == HelpTopic.PASSPHRASE }
        assertTrue(passphrase.question.contains("口令"))
        assertTrue(passphrase.answer.contains("设置 › WLAN › 高级 › 无线直连"))
        assertTrue(passphrase.answer.contains("再读取一次"))

        // 开源许可与既有关于页一致：只列运行时真正进入 APK 的组件。
        val licenses = HelpContent.licenses.joinToString("\n") { it.name + " " + it.license }
        assertTrue(licenses.contains("AndroidX"))
        assertTrue(licenses.contains("Kotlin"))
        assertTrue(licenses.contains("material-kolor"))
        assertTrue(licenses.contains("libopus"))
        assertTrue(licenses.contains("Apache License 2.0"))
        assertTrue(licenses.contains("MIT License"))
        assertTrue(licenses.contains("BSD-style License"))
    }

    @Test
    fun appearanceContentStillPointsToLegacyPaletteAndAmoled() {
        val legacy = AppearanceContent.legacyTitle
        assertTrue(legacy.contains("更多配色"))
        assertTrue(AppearanceContent.legacyHint.contains("动态取色"))
        assertTrue(AppearanceContent.legacyHint.contains("AMOLED"))
        // 主选项只有暖纸 / 夜墨 / 跟随系统三档，不把旧 8 套配色摊到第一层。
        assertEquals(3, AppearanceContent.options.size)
    }
}
