package com.miclink.open

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.junit.runners.JUnit4

/**
 * 04「排查」的错误分类（纯 JVM）：
 * 主界面拿到的是事实 / 可能原因 / 下一步这类人话，原始错误码、系统返回码与
 * 技术细节只留在 [ErrorStory.technical] / [ErrorStory.code] 供「排查」展示。
 */
@RunWith(JUnit4::class)
class TroubleshootingTest {

    private fun assertHumanCopy(story: ErrorStory) {
        for (text in listOf(story.title, story.fact, story.causes, story.next)) {
            assertTrue("文案不能为空", text.isNotBlank())
            assertFalse("主界面文案不应出现分类码 ${story.code}：$text", text.contains(story.code))
            assertFalse("主界面文案不应出现系统符号 AudioRecord：$text", text.contains("AudioRecord"))
            assertFalse("主界面文案不应出现系统返回码：$text", text.contains("ERROR_"))
        }
    }

    @Test
    fun linkLostTellsTheFactOneLikelyCauseAndTheNextStep() {
        val raw = "控制链路中断：电脑 12 秒未回应，已停止发送（LINK_LOST · control channel closed）"
        val story = Troubleshooting.classify(raw)
        assertEquals(ErrorKind.LINK_LOST, story.kind)
        assertEquals("LINK_LOST", story.code)
        assertEquals("和电脑的连接断了。", story.title)
        assertTrue(story.fact.contains("连接中断"))
        assertTrue(story.causes.contains("电脑"))
        assertTrue(story.next.contains("重新开始采集"))
        assertTrue(story.next.contains("网络"))
        assertHumanCopy(story)
        assertEquals(raw, story.technical)
    }

    @Test
    fun microphoneBusyIsExplainedInUserWords() {
        val raw = "AudioRecord 初始化失败：麦克风可能被其他应用独占，或未授予 RECORD_AUDIO 权限"
        val story = Troubleshooting.classify(raw)
        assertEquals(ErrorKind.MIC_BUSY, story.kind)
        assertEquals("AUDIO_DEVICE_BUSY", story.code)
        assertEquals("麦克风被别的应用占用了。", story.title)
        // 旧错误路径测试依赖的用户可见事实仍然保留。
        assertTrue(story.fact.contains("麦克风被其他应用占用"))
        assertTrue(story.causes.contains("录音"))
        assertTrue(story.next.contains("重新开始采集"))
        assertTrue(story.next.contains("调试音"))
        assertHumanCopy(story)
        assertTrue(story.technical.contains("ERROR_") || story.technical.contains("AudioRecord"))
    }

    @Test
    fun portAlreadyInUsePointsAtThePortNextStep() {
        val story = Troubleshooting.classify("无法监听控制端口 8125：bind failed: EADDRINUSE (Address already in use)（可能被其他应用占用）")
        assertEquals(ErrorKind.PORT_IN_USE, story.kind)
        assertEquals("PORT_IN_USE", story.code)
        assertEquals("控制端口被占用了。", story.title)
        assertTrue(story.next.contains("端口"))
        assertHumanCopy(story)
    }

    @Test
    fun invalidPortExplainsTheAllowedRange() {
        val story = Troubleshooting.classify("控制端口须为 1-65535 的整数")
        assertEquals(ErrorKind.PORT_INVALID, story.kind)
        assertEquals("PORT_INVALID", story.code)
        assertTrue(story.fact.contains("1–65535"))
        assertTrue(story.next.contains("采集设置"))
        assertHumanCopy(story)
    }

    @Test
    fun missingPermissionNamesTheRecoveryPathAndDebugTone() {
        val raw = "缺少权限：麦克风，请返回连接页点击「开始采集」并授权"
        val story = Troubleshooting.classify(raw)
        assertEquals(ErrorKind.PERMISSION_DENIED, story.kind)
        assertEquals("PERMISSION_DENIED", story.code)
        assertTrue(story.next.contains("权限"))
        assertTrue(story.next.contains("调试音"))
        assertHumanCopy(story)
    }

    @Test
    fun bluetoothNotReadyIsItsOwnClass() {
        val story = Troubleshooting.classify("请先开启蓝牙并授予附近设备权限，再启动等待连接")
        assertEquals(ErrorKind.BLUETOOTH_NOT_READY, story.kind)
        assertEquals("BLUETOOTH_NOT_READY", story.code)
        assertTrue(story.next.contains("蓝牙"))
        assertHumanCopy(story)
    }

    @Test
    fun audioRebuildFailureKeepsTechnicalDetailOnlyForTroubleshooting() {
        val raw = "应用新采集选项时 AudioRecord 重建失败：设备不支持所选输入"
        val story = Troubleshooting.classify(raw)
        assertEquals(ErrorKind.AUDIO_REBUILD_FAILED, story.kind)
        assertEquals("AUDIO_REBUILD_FAILED", story.code)
        assertEquals("麦克风没能重新打开。", story.title)
        assertTrue(story.fact.contains("调整采集设置后"))
        assertTrue(story.causes.contains("输入设备"))
        assertTrue(story.next.contains("采集设置"))
        assertHumanCopy(story)
        assertEquals(raw, story.technical)
    }

    @Test
    fun unsupportedCaptureConfigurationIsClassified() {
        val raw = "该设备不支持 48000Hz 单声道 16bit 采集（getMinBufferSize=-2）"
        val story = Troubleshooting.classify(raw)
        assertEquals(ErrorKind.AUDIO_CONFIG, story.kind)
        assertEquals("AUDIO_CONFIG", story.code)
        assertHumanCopy(story)
        assertEquals(raw, story.technical)

        val systemCode = Troubleshooting.classify("AudioRecord 参数错误（ERROR_BAD_VALUE）")
        assertEquals(ErrorKind.AUDIO_CONFIG, systemCode.kind)
        assertFalse(systemCode.fact.contains("ERROR_BAD_VALUE"))
        assertTrue(systemCode.technical.contains("ERROR_BAD_VALUE"))
    }

    @Test
    fun sendFailureCodecProtocolDirectAndStartHaveTheirOwnStories() {
        val send = Troubleshooting.classify("连续 5 次发送失败，已停止：发送失败(SocketException)：Network is unreachable")
        assertEquals(ErrorKind.SEND_FAILED, send.kind)
        assertEquals("SEND_FAILED", send.code)
        assertTrue(send.fact.contains("发送失败"))
        assertHumanCopy(send)

        val codec = Troubleshooting.classify("Opus 编码器创建失败：libopus 未加载")
        assertEquals(ErrorKind.CODEC_FAILED, codec.kind)
        assertEquals("CODEC_INIT_FAILED", codec.code)
        assertHumanCopy(codec)

        val protocol = Troubleshooting.classify("协商采样率非法：44100（协议表 [8000, 16000, 48000]）")
        assertEquals(ErrorKind.PROTOCOL_NEGOTIATION, protocol.kind)
        assertEquals("PROTOCOL_NEGOTIATION", protocol.code)
        assertTrue(protocol.next.contains("电脑"))
        assertHumanCopy(protocol)

        val direct = Troubleshooting.classify("已建组，但 20 秒内未取得组接口 IPv4（DHCP），请复制日志")
        assertEquals(ErrorKind.DIRECT_FAILED, direct.kind)
        assertEquals("DIRECT_FAILED", direct.code)
        assertTrue(direct.next.contains("重新开始采集"))
        assertHumanCopy(direct)

        val start = Troubleshooting.classify("无法启动前台服务，请稍后重试或检查系统限制")
        assertEquals(ErrorKind.START_FAILED, start.kind)
        assertEquals("START_FAILED", start.code)
        assertHumanCopy(start)
    }

    @Test
    fun unknownErrorSaysItCannotTellInsteadOfGuessing() {
        val story = Troubleshooting.classify("something unexpectedly exploded")
        assertEquals(ErrorKind.UNKNOWN, story.kind)
        assertEquals("UNKNOWN", story.code)
        assertEquals("采集没能继续。", story.title)
        assertTrue(story.causes.contains("无法判断"))
        assertFalse(story.fact.contains("exploded"))
        assertEquals("something unexpectedly exploded", story.technical)

        val blank = Troubleshooting.classify("   ")
        assertEquals(ErrorKind.UNKNOWN, blank.kind)
        assertTrue(blank.fact.contains("无法判断"))
        assertTrue(blank.technical.isNotBlank())
    }

    @Test
    fun transmitErrorScreenUsesTheClassifiedStoryAndKeepsRawDetailsOutOfTheMainScreen() {
        val raw = "应用新采集选项时 AudioRecord 重建失败：设备不支持所选输入"
        val screen = Transmit.screen(
            TransmitInput(state = MicCaptureService.STATE_ERROR, mode = ConnectionMode.WIFI, errorMessage = raw)
        )!!
        assertEquals("麦克风没能重新打开。", screen.title)
        assertEquals("没能继续", screen.eyebrowState)
        assertTrue(screen.errorFact!!.contains("调整采集设置后"))
        assertEquals("所选的输入设备可能不被系统支持，或者刚被其他应用占用。", screen.errorCauses)
        assertTrue(screen.nextText.contains("重新开始采集"))
        val mainCopy = listOf(
            screen.title,
            screen.errorFact.orEmpty(),
            screen.errorCauses.orEmpty(),
            screen.nextText,
            screen.dockNote.orEmpty(),
            screen.eyebrowMeta.orEmpty()
        )
        assertTrue(
            "主界面不应出现原始技术细节：$mainCopy",
            mainCopy.none {
                it.contains("AudioRecord") || it.contains("AUDIO_REBUILD_FAILED") ||
                    it.contains("设备不支持所选输入")
            }
        )
        assertEquals("重新开始采集", screen.primaryLabel)
        assertTrue(screen.showReturnToPrepare)
    }

    @Test
    fun linkLostErrorMessageAlsoUsesTheHumanStoryOnTheMainScreen() {
        val screen = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_ERROR,
                mode = ConnectionMode.WIFI,
                errorMessage = "控制链路中断：电脑 12 秒未回应，已停止发送（LINK_LOST · control channel closed）"
            )
        )!!
        assertEquals("和电脑的连接断了。", screen.title)
        assertTrue(screen.errorFact!!.contains("连接中断"))
        assertTrue(screen.errorCauses!!.contains("电脑"))
        assertTrue(screen.nextText.contains("重新开始采集"))
        assertTrue(screen.nextText.contains("网络"))
        val mainCopy = listOf(screen.title, screen.errorFact.orEmpty(), screen.errorCauses.orEmpty(), screen.nextText)
        assertTrue(mainCopy.none { it.contains("LINK_LOST") || it.contains("control channel") })
    }

    @Test
    fun unknownErrorNeverShowsTheRawMessageOnTheMainScreen() {
        val screen = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_ERROR,
                errorMessage = "something unexpectedly exploded"
            )
        )!!
        assertEquals("采集没能继续。", screen.title)
        assertFalse(screen.errorFact!!.contains("exploded"))
        assertTrue(screen.errorCauses!!.contains("无法判断"))
        assertEquals("UNKNOWN", Troubleshooting.classify("something unexpectedly exploded").code)
    }

    @Test
    fun errorDetailsAndLogsNeverCarryThePlainPassphrase() {
        val raw = "建组失败：口令：linen-8426 不匹配；passphrase=hunter2-pass；pwd=abc12345；密码：swordfish99"
        val story = Troubleshooting.classify(raw)
        val everythingVisible = listOf(story.title, story.fact, story.causes, story.next, story.technical)
        for (secret in listOf("linen-8426", "hunter2-pass", "abc12345", "swordfish99")) {
            assertTrue("错误详情不应包含明文口令 $secret", everythingVisible.none { it.contains(secret) })
        }
        assertTrue(story.technical.contains("已隐藏"))

        val log = EventLog(clock = { 0L })
        log.append("ERROR", "test", raw)
        val logged = log.snapshot().text
        for (secret in listOf("linen-8426", "hunter2-pass", "abc12345", "swordfish99")) {
            assertFalse("日志不应包含明文口令 $secret", logged.contains(secret))
        }
    }
}
