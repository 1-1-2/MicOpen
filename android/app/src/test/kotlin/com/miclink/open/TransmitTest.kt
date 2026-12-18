package com.miclink.open

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.junit.runners.JUnit4

/**
 * 04 发射态的纯 JVM 行为测试：主状态派生、四站进度、两条同尺电平、推流音量换算与 0–9 档。
 *
 * 只测公开展示派生（[Transmit.screen] / [AudioScale]），不触达 Compose 或 Android 系统服务。
 */
@RunWith(JUnit4::class)
class TransmitTest {

    // ------------------------------------------------------------------
    // 音度换算：0–9 档 -> dB / 文案；−60…0 dBFS 同尺
    // ------------------------------------------------------------------

    @Test
    fun volumeStepsFollowTheSixDecibelProtocol() {
        assertNull(AudioScale.volumeGainDb(0))
        assertEquals(-24.0, AudioScale.volumeGainDb(1)!!, 0.0)
        assertEquals(-18.0, AudioScale.volumeGainDb(2)!!, 0.0)
        assertEquals(-12.0, AudioScale.volumeGainDb(3)!!, 0.0)
        assertEquals(-6.0, AudioScale.volumeGainDb(4)!!, 0.0)
        assertEquals(0.0, AudioScale.volumeGainDb(5)!!, 0.0)
        assertEquals(6.0, AudioScale.volumeGainDb(6)!!, 0.0)
        assertEquals(12.0, AudioScale.volumeGainDb(7)!!, 0.0)
        assertEquals(18.0, AudioScale.volumeGainDb(8)!!, 0.0)
        assertEquals(24.0, AudioScale.volumeGainDb(9)!!, 0.0)
    }

    @Test
    fun volumeLabelsSpellOutUnityZeroAndSixDecibelSteps() {
        assertEquals("0 档 · 不发送", AudioScale.volumeLabel(0))
        assertEquals("4 档 · −6 dB", AudioScale.volumeLabel(4))
        assertEquals("5 档 · 原样", AudioScale.volumeLabel(5))
        assertEquals("6 档 · +6 dB", AudioScale.volumeLabel(6))
        assertEquals("9 档 · +24 dB", AudioScale.volumeLabel(9))
    }

    @Test
    fun sendLevelAppliesStreamVolumeAndClampsToFullScale() {
        assertEquals(-20.0, AudioScale.sendDb(-20.0, 5, sendMuted = false)!!, 0.0)
        assertEquals(-8.0, AudioScale.sendDb(-20.0, 7, sendMuted = false)!!, 0.0)
        assertEquals(-32.0, AudioScale.sendDb(-20.0, 3, sendMuted = false)!!, 0.0)
        // 0 档与发送静音都不送出声音：没有发送读数。
        assertNull(AudioScale.sendDb(-20.0, 0, sendMuted = false))
        assertNull(AudioScale.sendDb(-20.0, 5, sendMuted = true))
        // +24 dB 不能把发送表推出 0 dBFS，但要标削波。
        val boosted = AudioScale.sendDb(-5.0, 9, sendMuted = false)!!
        assertEquals(0.0, boosted, 0.0)
        assertTrue(AudioScale.isClipping(-5.0, 9, sendMuted = false))
        assertFalse(AudioScale.isClipping(-5.0, 5, sendMuted = false))
        assertFalse(AudioScale.isClipping(-20.0, 7, sendMuted = false))
        assertTrue(AudioScale.isClipping(-20.0, 9, sendMuted = false))
        assertFalse(AudioScale.isClipping(-5.0, 9, sendMuted = true))
        assertFalse(AudioScale.isClipping(-5.0, 0, sendMuted = false))
    }

    @Test
    fun bothMetersShareTheMinus60ToZeroDbfsScale() {
        assertEquals(0.0f, AudioScale.meterFraction(-60.0), 0.0f)
        assertEquals(0.5f, AudioScale.meterFraction(-30.0), 0.0f)
        assertEquals(1.0f, AudioScale.meterFraction(0.0), 0.0f)
        assertEquals(0.0f, AudioScale.meterFraction(-120.0), 0.0f)
        assertEquals(1.0f, AudioScale.meterFraction(3.0), 0.0f)
        assertEquals(0.0f, AudioScale.meterFraction(null), 0.0f)
        // 同一个函数服务两条表：刻度常数只有一份。
        assertEquals(-60.0, AudioScale.FLOOR_DB, 0.0)
        assertEquals(0.0, AudioScale.CEILING_DB, 0.0)
    }

    @Test
    fun silenceIsNotMeaningfulZeroDbfs() {
        assertFalse(AudioScale.hasSignal(-60.0))
        assertTrue(AudioScale.hasSignal(-59.9))
        assertFalse(AudioScale.hasSignal(LevelMeter.SILENCE_DB.toDouble()))
        // 读数只保留一位小数，不把 -0.0 显示成负零。
        assertEquals("-12.3", AudioScale.formatDb(-12.34))
        assertEquals("-60.0", AudioScale.formatDb(-60.0))
        assertEquals("0.0", AudioScale.formatDb(0.0))
        assertEquals("0.0", AudioScale.formatDb(-0.001))
    }

    @Test
    fun effectiveVolumeIsZeroWhileSendMutedAndRestoresChosenGear() {
        assertEquals(5, AudioScale.effectiveVolume(5, sendMuted = false))
        assertEquals(0, AudioScale.effectiveVolume(5, sendMuted = true))
        assertEquals(7, AudioScale.effectiveVolume(7, sendMuted = false))
        assertEquals(0, AudioScale.effectiveVolume(0, sendMuted = false))
        assertEquals(9, AudioScale.effectiveVolume(12, sendMuted = false))
    }

    @Test
    fun levelHistoryGainMatchesTheVolumeConversions() {
        // 既有波形换算（服务/音频测试）与新档位换算同源，不出现两套 dB 语义。
        for (v in 1..9) {
            assertEquals(AudioScale.volumeGainDb(v)!!, LevelHistory.gainDb(v), 0.0)
        }
        assertTrue(LevelHistory.gainDb(0).isInfinite())
    }

    // ------------------------------------------------------------------
    // 主状态与四站进度：只前进到实际达到的站点
    // ------------------------------------------------------------------

    @Test
    fun idleOrStoppedIsPreparationNotTransmit() {
        assertNull(Transmit.screen(TransmitInput(state = MicCaptureService.STATE_IDLE)))
        assertNull(Transmit.screen(TransmitInput(state = MicCaptureService.STATE_STOPPED)))
    }

    @Test
    fun startingShowsOnlyTheStartStationReached() {
        val screen = Transmit.screen(
            TransmitInput(state = MicCaptureService.STATE_STARTING, mode = ConnectionMode.WIFI)
        )!!
        assertEquals(TransmitPhase.STARTING, screen.phase)
        assertEquals("正在开始", screen.eyebrowState)
        assertEquals("正在准备采集…", screen.title)
        assertEquals(
            listOf(
                TransmitRailState.CURRENT,
                TransmitRailState.PENDING,
                TransmitRailState.PENDING,
                TransmitRailState.PENDING
            ),
            screen.rail.map { it.state }
        )
        assertEquals(listOf("启动", "等电脑", "已连上", "有声"), screen.rail.map { it.label })
        assertEquals("停止采集", screen.primaryLabel)
        assertTrue(screen.primaryEnabled)
        assertTrue(screen.primaryStops)
        assertTrue(screen.showMainBody)
    }

    @Test
    fun waitingAdvancesToWaitStationAndAddressesTheComputer() {
        val screen = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_LISTENING,
                mode = ConnectionMode.WIFI,
                listeningAddress = "192.168.1.5:8125",
                controlPortText = "8125"
            )
        )!!
        assertEquals(TransmitPhase.WAITING, screen.phase)
        assertEquals("等待电脑", screen.eyebrowState)
        assertEquals("手机在等电脑。", screen.title)
        assertEquals("电脑", screen.turn.label)
        assertEquals(
            listOf(
                TransmitRailState.DONE,
                TransmitRailState.CURRENT,
                TransmitRailState.PENDING,
                TransmitRailState.PENDING
            ),
            screen.rail.map { it.state }
        )
        assertEquals("192.168.1.5", screen.wifiAddress)
        assertEquals("8125", screen.wifiPort)
    }

    @Test
    fun connectedNeverPretendsAudioHasArrived() {
        val screen = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_CONNECTED,
                mode = ConnectionMode.WIFI,
                rmsDb = -12.0f,
                peakDb = -3.0f
            )
        )!!
        assertEquals(TransmitPhase.CONNECTED, screen.phase)
        assertEquals("电脑已连上", screen.eyebrowState)
        assertEquals("电脑连上了，还没听到声音。", screen.title)
        assertEquals("电脑", screen.turn.label)
        assertEquals(
            listOf(
                TransmitRailState.DONE,
                TransmitRailState.DONE,
                TransmitRailState.CURRENT,
                TransmitRailState.PENDING
            ),
            screen.rail.map { it.state }
        )
        // 电脑连上但还没开始接收：两条表都没有读数，不能显示上一次的旧电平。
        assertEquals("—", screen.collect.valueText)
        assertEquals("—", screen.send.valueText)
        assertEquals(0.0f, screen.collect.fill, 0.0f)
        assertFalse(screen.title.contains("正在发送"))
        assertFalse(screen.nextText.contains("正在发送"))
    }

    @Test
    fun streamingReachesSoundStationAndShowsLiveReadings() {
        val screen = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_STREAMING,
                mode = ConnectionMode.WIFI,
                rmsDb = -20.0f,
                peakDb = -10.0f
            )
        )!!
        assertEquals(TransmitPhase.SENDING, screen.phase)
        assertEquals("正在发送", screen.eyebrowState)
        assertEquals("声音正在送过去。", screen.title)
        assertEquals("电脑", screen.turn.label)
        assertEquals(
            listOf(
                TransmitRailState.DONE,
                TransmitRailState.DONE,
                TransmitRailState.DONE,
                TransmitRailState.CURRENT
            ),
            screen.rail.map { it.state }
        )
        assertEquals("-20.0", screen.collect.valueText)
        assertNull(screen.collect.flag)
        assertEquals(AudioScale.meterFraction(-20.0), screen.collect.fill, 0.0f)
        assertEquals(AudioScale.meterFraction(-10.0), screen.collect.peak!!, 0.0f)
        assertEquals("-20.0", screen.send.valueText)
        assertEquals(AudioScale.meterFraction(-20.0), screen.send.fill, 0.0f)
    }

    @Test
    fun startingTitlesDescribeTheRealMethod() {
        assertEquals(
            "正在建立无线直连组…",
            Transmit.screen(
                TransmitInput(state = MicCaptureService.STATE_STARTING, mode = ConnectionMode.DIRECT)
            )!!.title
        )
        assertEquals(
            "正在准备测试音…",
            Transmit.screen(
                TransmitInput(
                    state = MicCaptureService.STATE_STARTING,
                    mode = ConnectionMode.WIFI,
                    debugTone = true
                )
            )!!.title
        )
    }

    @Test
    fun errorShowsFactAndRetryWithoutRailOrMeters() {
        val screen = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_ERROR,
                mode = ConnectionMode.WIFI,
                errorMessage = "麦克风被其他应用占用"
            )
        )!!
        assertEquals(TransmitPhase.ERROR, screen.phase)
        assertEquals("没能继续", screen.eyebrowState)
        // 错误屏按分类给出人话：麦克风被占用是用户能直接理解的事实。
        assertEquals("麦克风被别的应用占用了。", screen.title)
        assertTrue(screen.errorFact!!.contains("麦克风被其他应用占用"))
        assertTrue(screen.errorCauses!!.contains("录音"))
        assertTrue(screen.nextText.contains("重新开始采集"))
        // 原始错误码 / 技术细节只进「排查」。
        val mainCopy = listOf(screen.title, screen.errorFact.orEmpty(), screen.errorCauses.orEmpty(), screen.nextText)
        assertTrue(mainCopy.none { it.contains("AUDIO_DEVICE_BUSY") || it.contains("AudioRecord") })
        assertEquals("重新开始采集", screen.primaryLabel)
        assertTrue(screen.primaryEnabled)
        assertFalse(screen.primaryStops)
        assertTrue(screen.showReturnToPrepare)
        assertTrue(screen.rail.isEmpty())
        assertFalse(screen.showMainBody)
    }

    @Test
    fun revalidatingDoesNotShowStaleSuccess() {
        val screen = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_STREAMING,
                mode = ConnectionMode.WIFI,
                revalidating = true,
                rmsDb = -10.0f
            )
        )!!
        assertEquals(TransmitPhase.CHECKING, screen.phase)
        assertEquals("正在确认采集状态…", screen.title)
        assertFalse(screen.primaryEnabled)
        assertTrue(screen.rail.isEmpty())
        assertFalse(screen.showMainBody)
        assertFalse(screen.eyebrowState.contains("正在发送"))
        assertFalse(screen.title.contains("正在发送"))
    }

    @Test
    fun stoppingTakesOverTheScreenAndDisablesTheButton() {
        val screen = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_STREAMING,
                mode = ConnectionMode.WIFI,
                stopping = true,
                rmsDb = -10.0f
            )
        )!!
        assertEquals(TransmitPhase.STOPPING, screen.phase)
        assertEquals("正在停止", screen.eyebrowState)
        assertEquals("正在停止采集…", screen.title)
        assertTrue(screen.nextText.contains("马上回到准备"))
        assertEquals("正在停止…", screen.primaryLabel)
        assertFalse(screen.primaryEnabled)
        assertTrue(screen.primaryStops)
        assertTrue(screen.rail.isEmpty())
        assertFalse(screen.showMainBody)
    }

    @Test
    fun timerShowsOnlyWhileStreamingAndFormatsDuration() {
        val sending = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_STREAMING,
                mode = ConnectionMode.WIFI,
                sessionStartElapsedMs = 1_000L,
                nowElapsedMs = 66_000L
            )
        )!!
        assertEquals("01:05", sending.timerText)
        val long = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_STREAMING,
                mode = ConnectionMode.WIFI,
                sessionStartElapsedMs = 1_000L,
                nowElapsedMs = 3_662_000L
            )
        )!!
        assertEquals("1:01:01", long.timerText)
        val waiting = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_LISTENING,
                mode = ConnectionMode.WIFI,
                sessionStartElapsedMs = 1_000L,
                nowElapsedMs = 66_000L
            )
        )!!
        assertNull(waiting.timerText)
    }

    // ------------------------------------------------------------------
    // 推流音量 / 发送静音 / 两条电平
    // ------------------------------------------------------------------

    @Test
    fun sendMuteStopsOnlySendAndLeavesCollectionUntouched() {
        val screen = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_STREAMING,
                mode = ConnectionMode.WIFI,
                rmsDb = -20.0f,
                peakDb = -10.0f,
                volume = 7,
                sendMuted = true
            )
        )!!
        assertEquals(TransmitPhase.SENDING, screen.phase)
        assertEquals("发送已静音，采集还在继续。", screen.title)
        assertEquals("手机", screen.turn.label)
        assertTrue(screen.turn.neutral)
        assertTrue(screen.nextText.contains("取消下面的「发送静音」"))
        // 采集是主表，完全不受发送静音影响。
        assertEquals("-20.0", screen.collect.valueText)
        assertNull(screen.collect.flag)
        assertEquals(AudioScale.meterFraction(-20.0), screen.collect.fill, 0.0f)
        assertEquals(AudioScale.meterFraction(-10.0), screen.collect.peak!!, 0.0f)
        // 发送表只停送出的声音。
        assertEquals("—", screen.send.valueText)
        assertEquals("已静音", screen.send.flag)
        assertEquals("发送静音 · 采集照常", screen.send.foot)
        assertEquals(0.0f, screen.send.fill, 0.0f)
        assertNull(screen.send.peak)
        // 音量档位与静音是两个独立读数：静音时仍显示所选档位。
        assertEquals(7, screen.volume.value)
        assertEquals("7 档 · +12 dB", screen.volume.label)
        assertTrue(screen.volume.enabled)
        assertTrue(screen.mute.muted)
        assertEquals("已开启 · 只停发送", screen.mute.stateText)
        assertTrue(screen.mute.enabled)
        assertEquals("正在发送", screen.eyebrowState)
    }

    @Test
    fun volumeZeroSaysTheComputerCannotHearWhileCollectionContinues() {
        val screen = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_STREAMING,
                mode = ConnectionMode.WIFI,
                rmsDb = -20.0f,
                volume = 0
            )
        )!!
        assertEquals("推流音量是 0，电脑听不到。", screen.title)
        assertEquals("手机", screen.turn.label)
        assertTrue(screen.turn.neutral)
        assertTrue(screen.nextText.contains("调到 1 档以上"))
        assertEquals("-20.0", screen.collect.valueText)
        assertEquals("—", screen.send.valueText)
        assertEquals("0 档", screen.send.flag)
        assertTrue(screen.send.foot.contains("没有送出声音"))
        assertEquals(0.0f, screen.send.fill, 0.0f)
        assertEquals("0 档 · 不发送", screen.volume.label)
        assertFalse(screen.mute.muted)
    }

    @Test
    fun volumeBoostAppliesGainClampsAtFullScaleAndMarksClipping() {
        val boosted = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_STREAMING,
                mode = ConnectionMode.WIFI,
                rmsDb = -20.0f,
                peakDb = -10.0f,
                volume = 7
            )
        )!!
        assertEquals("-20.0", boosted.collect.valueText)
        assertEquals("-8.0", boosted.send.valueText)
        assertNull(boosted.send.flag)
        assertEquals("正在送往电脑", boosted.send.foot)
        assertEquals(AudioScale.meterFraction(-8.0), boosted.send.fill, 0.0f)
        // 峰值 -10 dB + 12 dB = +2 dB -> 发送峰值钳在 0 dBFS。
        assertEquals(1.0f, boosted.send.peak!!, 0.0f)

        val clipped = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_STREAMING,
                mode = ConnectionMode.WIFI,
                rmsDb = -5.0f,
                peakDb = -5.0f,
                volume = 9
            )
        )!!
        assertEquals("-5.0", clipped.collect.valueText)
        assertEquals("0.0", clipped.send.valueText)
        assertEquals("削波", clipped.send.flag)
        assertTrue(clipped.send.foot.contains("已经削波"))
        assertEquals(1.0f, clipped.send.fill, 0.0f)
    }

    @Test
    fun noSignalShowsDashAndItsOwnFlagInsteadOfZeroDbfs() {
        val silent = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_STREAMING,
                mode = ConnectionMode.WIFI,
                rmsDb = LevelMeter.SILENCE_DB,
                peakDb = LevelMeter.SILENCE_DB
            )
        )!!
        assertEquals("—", silent.collect.valueText)
        assertEquals("无信号", silent.collect.flag)
        assertEquals("正在采集", silent.collect.foot)
        assertEquals(0.0f, silent.collect.fill, 0.0f)
        assertNull(silent.collect.peak)
        assertEquals("—", silent.send.valueText)
        assertEquals("无信号", silent.send.flag)
        assertEquals(0.0f, silent.send.fill, 0.0f)

        val atFloor = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_STREAMING,
                mode = ConnectionMode.WIFI,
                rmsDb = -60.0f,
                peakDb = -60.0f
            )
        )!!
        assertEquals("—", atFloor.collect.valueText)
        assertEquals("无信号", atFloor.collect.flag)
        assertEquals("—", atFloor.send.valueText)
        assertEquals("无信号", atFloor.send.flag)

        // 静音优先于「无信号」：发送表说明为什么没有送出声音。
        val mutedSilent = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_STREAMING,
                mode = ConnectionMode.WIFI,
                rmsDb = LevelMeter.SILENCE_DB,
                sendMuted = true
            )
        )!!
        assertEquals("已静音", mutedSilent.send.flag)
        assertEquals("无信号", mutedSilent.collect.flag)

        // 采集仍高于刻度下限，但减档增益后发送低于 −60 dBFS：发送表也不能显示有意义读数。
        val attenuated = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_STREAMING,
                mode = ConnectionMode.WIFI,
                rmsDb = -58.0f,
                peakDb = -58.0f,
                volume = 3
            )
        )!!
        assertEquals("-58.0", attenuated.collect.valueText)
        assertEquals("—", attenuated.send.valueText)
        assertEquals("无信号", attenuated.send.flag)
    }

    @Test
    fun presetsSetWhileWaitingTakeEffectWhenSendingStarts() {
        val waitingZero = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_LISTENING,
                mode = ConnectionMode.WIFI,
                volume = 0
            )
        )!!
        assertEquals("手机在等电脑。", waitingZero.title)
        assertEquals("0 档 · 不发送", waitingZero.volume.label)
        assertEquals("已预置 0 档 · 电脑开始接收后仍听不到", waitingZero.send.foot)
        assertEquals("电脑加入并开始接收后才会打开麦克风", waitingZero.collect.foot)
        assertTrue(waitingZero.volume.enabled)
        assertTrue(waitingZero.mute.enabled)

        val waitingMuted = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_LISTENING,
                mode = ConnectionMode.WIFI,
                volume = 6,
                sendMuted = true
            )
        )!!
        assertEquals("6 档 · +6 dB", waitingMuted.volume.label)
        assertTrue(waitingMuted.mute.muted)
        assertEquals("已开启 · 只停发送", waitingMuted.mute.stateText)
        assertEquals("已预置发送静音 · 电脑开始接收后生效", waitingMuted.send.foot)

        val connectedMuted = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_CONNECTED,
                mode = ConnectionMode.WIFI,
                volume = 6,
                sendMuted = true
            )
        )!!
        assertEquals("电脑连上了，还没听到声音。", connectedMuted.title)
        assertEquals("已预置发送静音 · 电脑开始接收后生效", connectedMuted.send.foot)

        // 发送开始后，同一个静音/档位立即生效。
        val sendingMuted = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_STREAMING,
                mode = ConnectionMode.WIFI,
                rmsDb = -20.0f,
                volume = 6,
                sendMuted = true
            )
        )!!
        assertEquals("发送已静音，采集还在继续。", sendingMuted.title)
        assertEquals("—", sendingMuted.send.valueText)
        assertEquals("-20.0", sendingMuted.collect.valueText)
    }

    @Test
    fun adjustingCaptureZeroesBothMetersInsteadOfClaimingToSend() {
        val screen = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_STREAMING,
                mode = ConnectionMode.WIFI,
                adjusting = true,
                rmsDb = -10.0f,
                peakDb = -4.0f,
                volume = 5
            )
        )!!
        assertEquals(TransmitPhase.ADJUSTING, screen.phase)
        assertEquals("正在调整", screen.eyebrowState)
        assertEquals("正在调整采集…", screen.title)
        assertTrue(screen.nextText.contains("完成后自动回到刚才的状态"))
        assertFalse(screen.title.contains("正在发送"))
        assertFalse(screen.nextText.contains("正在发送"))
        assertFalse(screen.eyebrowState.contains("正在发送"))
        // 两条表归零、读「—」，不再显示旧的 dB 读数。
        assertEquals("—", screen.collect.valueText)
        assertEquals("无信号", screen.collect.flag)
        assertEquals("调整中 · 暂时停止采集", screen.collect.foot)
        assertEquals(0.0f, screen.collect.fill, 0.0f)
        assertNull(screen.collect.peak)
        assertEquals("—", screen.send.valueText)
        assertNull(screen.send.flag)
        assertEquals("调整中 · 暂停发送", screen.send.foot)
        assertEquals(0.0f, screen.send.fill, 0.0f)
        // 进度轨停在已到达的「有声」站，不倒退也不前进；停止仍可用。
        assertEquals(TransmitRailState.CURRENT, screen.rail.last().state)
        assertEquals("停止采集", screen.primaryLabel)
        assertTrue(screen.primaryEnabled)
        assertEquals(TransmitPhase.ADJUSTING, screen.phase)
        assertTrue(screen.volume.enabled)
        assertTrue(screen.mute.enabled)
    }

    @Test
    fun volumeAndMuteControlsDisableOnlyWhenTheyCannotApply() {
        val stopping = Transmit.screen(
            TransmitInput(state = MicCaptureService.STATE_STREAMING, stopping = true)
        )!!
        assertFalse(stopping.volume.enabled)
        assertFalse(stopping.mute.enabled)

        val error = Transmit.screen(
            TransmitInput(state = MicCaptureService.STATE_ERROR, errorMessage = "失败")
        )!!
        assertFalse(error.volume.enabled)
        assertFalse(error.mute.enabled)

        val checking = Transmit.screen(
            TransmitInput(state = MicCaptureService.STATE_STREAMING, revalidating = true)
        )!!
        assertFalse(checking.volume.enabled)
        assertFalse(checking.mute.enabled)

        val waiting = Transmit.screen(
            TransmitInput(state = MicCaptureService.STATE_LISTENING, mode = ConnectionMode.WIFI)
        )!!
        assertTrue(waiting.volume.enabled)
        assertTrue(waiting.mute.enabled)
    }

    @Test
    fun onlyALiveSessionCanRequestStop() {
        assertTrue(Transmit.canRequestStop(MicCaptureService.STATE_STARTING, stopping = false))
        assertTrue(Transmit.canRequestStop(MicCaptureService.STATE_LISTENING, stopping = false))
        assertTrue(Transmit.canRequestStop(MicCaptureService.STATE_CONNECTED, stopping = false))
        assertTrue(Transmit.canRequestStop(MicCaptureService.STATE_STREAMING, stopping = false))
        assertFalse(Transmit.canRequestStop(MicCaptureService.STATE_STREAMING, stopping = true))
        assertFalse(Transmit.canRequestStop(MicCaptureService.STATE_ERROR, stopping = false))
        assertFalse(Transmit.canRequestStop(MicCaptureService.STATE_IDLE, stopping = false))
        assertFalse(Transmit.canRequestStop(MicCaptureService.STATE_STOPPED, stopping = false))
    }

    @Test
    fun wifiHandoffOnlyAppearsWhileWaitingOnWifi() {
        val directWaiting = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_LISTENING,
                mode = ConnectionMode.DIRECT,
                listeningAddress = "192.168.1.5:8125"
            )
        )!!
        assertNull(directWaiting.wifiAddress)
        assertNull(directWaiting.wifiPort)
        val wifiConnected = Transmit.screen(
            TransmitInput(
                state = MicCaptureService.STATE_CONNECTED,
                mode = ConnectionMode.WIFI,
                listeningAddress = "192.168.1.5:8125"
            )
        )!!
        assertNull(wifiConnected.wifiAddress)
        val waitingNoAddress = Transmit.screen(
            TransmitInput(state = MicCaptureService.STATE_LISTENING, mode = ConnectionMode.WIFI)
        )!!
        assertEquals("—", waitingNoAddress.wifiAddress)
        assertEquals("—", waitingNoAddress.wifiPort)
    }
}
