# 04 Android 外观、系统字号、可访问性与验收记录

日期：2026-12-19（Asia/Shanghai）

分支：`ticket/16-android-appearance-accessibility-acceptance`（基线 `a99b67a`）

> **状态**：自动化（Android 单元测试、字体/排版规则扫描、130% 真机 UI 验收脚本）通过；用荣耀 8X（Android 10）完成 Wi-Fi、蓝牙、USB、正式“手机建组、电脑加入”无线直连四条短时真实链路，直连完成两轮 建组→加入→接收→真实声音→停止。系统字体/字号缩放、暖纸/夜墨/跟随系统、焦点边界、方向键/键盘与读屏语义已实际检查。未覆盖项见文末。
>
> **评审修复补记（2026-12-19）**：普通界面移除旧“连接 / 音源 / 高级”三段顶栏与旧页面，顶栏只保留“外观 / 更多”；旧页面能力全部收进 04 底部抽屉。JVM 303 项、`assembleDebug`、`aux_sheets_ui.py`、`appearance_a11y_ui.py` 在评审修复后的构建上重跑通过；本轮未重做四条真机链路。

## 改动摘要

- **系统无衬线字体与字号层级**（新增 `theme/CalmTypography.kt`，`Theme.kt` 使用它）：全部文字用 `FontFamily.SansSerif`（Android 系统无衬线），移除等宽/衬线字体栈与 `FontWeight.Medium`；常规字号严格为 12/14/16/20，展示例外 24（主电平）、28（接力句）；字重只用 400（Normal）/600（SemiBold）；全部用 `sp` 跟随系统字号缩放；`11/13sp` 等越档字号已收起；无内嵌字体、无 `res/font`、不联网。
- **可读性对比度**（`ui/component/DesignTokens.kt`）：暖纸新增 04 的文本强调色 `accentText`（`#8D3D20`）与焦点色 `focus`（`#A84925`）；夜墨 `accentText #F1AE8D`、`focus #F2B68F`；暖纸辅助文字 `text3` 调为 `#5D6960`、警告色 `#A04F0C`，使正文/辅助文字/强调文字在纸面与下沉底上 >= 4.5:1，焦点边界 >= 3:1；强调色作文字时改用 `accentText`，不改 04 的柿子色填充。
- **键盘/方向键与焦点边界**（新增 `ui/component/CalmFocusRing.kt`，用于全部自定义可聚焦控件与 Material 按钮/滑杆/开关）：2dp 外框、画在控件外 2dp，使用 04 焦点色；方式块聚焦时方向键按 Wi-Fi→无线直连→蓝牙→USB 循环选择并把焦点带到新方式块；推流音量滑杆方向键一步一档、PageUp/PageDown 两档，并把档位/增益写入读屏名称；抽屉关闭按钮、顶部入口、主按钮、停止确认、开关等均可 Tab / 方向键到达。
- **读屏语义**（`PreparationPage.kt`、`TransmitPage.kt`、`CaptureSettingsDrawer.kt`、`UiKit.kt` 等）：方式/音源/设备选项为 RadioButton 并带 checked 状态；开关行改为整行单一 `Role.Switch` toggleable（不再“整行可点 + Switch 另可点”双焦点），名称取可见标签，checked 随开关变化；滑杆 `contentDescription` 含当前档位与 dB（如“推流音量，8 档 · +18 dB”）并保留 `stateDescription`；两条电平合并语义文本，含“采集主表/发送推流后 + 读数/无读数 + dBFS/无信号等说明”；传输接力句、错误事实与标题有 `liveRegion`；控制端口输入有名称/“停止后可改”状态。
- **减弱动效**（`ui/navigation/AppNav.kt`、`CalmSheet.kt`）：旧三段切页与 180ms 位移动画随旧页一起移除；抽屉读取系统 `animator_duration_scale`，为 0（系统移除动画/关闭动画）时不再空等 450ms 焦点落点延迟。规则由 `CalmSheet.kt` 的 `sheetFocusWaitMs` 提供并有 JVM 单测。
- **130% 系统字号适配**：检查行在字号放大时改为标签/状态上下两行，避免状态词被挤成两行拆词；` 辅助入口行 ` 改为可换行的 FlowRow，不再强行三等分；`IconChip` 允许长设备名换行且不再固定 32dp 高；控制端口标签改为最小宽度而不是固定 72dp；采集设置抽屉里的说明保持可换行、不截断；Typography 采用段落级换行策略，关键标签保持完整。
- **测试/验证**：新增 `TypographyRulesTest`（系统字体/字号/字重源码规则、无内嵌字体、两套 04 配色对比度）、`KeyboardRulesTest`（方式方向键、滑杆步进、减弱动效）、`CalmNavigationRulesTest`（单一纸页 + 抽屉能力可达 + 用户文案不出现英文 “Wi-Fi Direct”）与 `android/verify/appearance_a11y_ui.py`（真机 130% UI 验收）；旧的 `HomeTabsTest` 随旧三段导航一并删除。未改协议、端口、ABI、CI、发布脚本或 Windows 源码。

## 自动化验证

工作目录 `android/`，JDK 17、SDK 37、`--offline`：

| 检查 | 命令 | 结果 |
|---|---|---|
| Android 单元测试 | `gradlew.bat :core:test :app:testDebugUnitTest --rerun-tasks --console=plain --offline` | **BUILD SUCCESSFUL**：app 276 + core 27 = 303 tests、0 failures/errors/skipped（删除旧 `HomeTabsTest`，含新增 `CalmNavigationRulesTest` 4 项） |
| Debug APK | `gradlew.bat :app:assembleDebug --console=plain --offline` | **BUILD SUCCESSFUL**，安装到真机成功 |
| 真机 130% / 可访问性脚本 | `ADB_SERIAL=<序列号> python3 verify/appearance_a11y_ui.py` | **ALL ANDROID 16 APPEARANCE / ACCESSIBILITY UI CHECKS PASSED**（评审修复后重跑） |
| 真机辅助抽屉脚本 | `ADB_SERIAL=<序列号> python3 verify/aux_sheets_ui.py` | **ALL AUX SHEET UI CHECKS PASSED**（旧三段入口已移除、采集设置抽屉覆盖旧能力） |

`appearance_a11y_ui.py` 在荣耀 8X（1080×2340 / 480dpi，即 360dp 宽；Android 10）上实测：

- 系统字号从 1.0 调为 1.3：准备页说明“准备 · 从手机开始”宽度 `290px → 369px`（证明系统字号缩放生效）；脚本结束时恢复 `font_scale=1.0`。`animator_duration_scale` 测试期间设为 0，结束恢复 1.0。
- 130% 下准备态、发射态（调试音等待电脑）与滚动后的音量/静音区：所有可见节点横向不越过 1080px；关键标签（Wi-Fi/无线直连/蓝牙/USB/开始采集/停止采集/推流音量/发送静音/采集设置/本次连接/排查等）保持完整单行，未发现按字拆词或截断；页面无“原型演示/模拟系统/场记/演示控制”等原型控件文案。
- 焦点边界像素计数（04 焦点色 `#A84925`）：顶栏“外观”入口=2480、Wi-Fi 方式块=6320、推流音量滑杆=10880、发送静音开关=12912；Tab 能到达全部主流程控件。
- 方向键：方式块 DPAD_RIGHT 选中“无线直连”、DPAD_DOWN 选中“蓝牙”、DPAD_LEFT 回到“无线直连”，焦点跟随且 checked 状态正确；Tab 到滑杆后 LEFT/RIGHT 一步一档、PageDown/PageUp 两档（5→4→2→4→5），读屏名称同步更新，最后还原到原音量 8。
- 关闭动画（animator_duration_scale=0）下整套 Tab/方向键/抽屉/启动停止流程正常完成。
- 发送静音开关用 D-pad 中心键切换：checked 由 false↔true，文本“未开启”↔“已开启 ·只停发送”，再还原；停止走统一确认弹窗并回到准备态。
- 读屏语义（uiautomator 树）：方式块/开关/主按钮带可读名称与 checked；采集主表 content-desc 为“采集主表，无读数，…”；发送副表为“发送推流后，无读数，…”；滑杆 `SeekBar` 聚焦节点的子语义带“推流音量，N 档 · ±N dB”。真实读屏软件未运行。
- 外观（准备态/发射态主纸色像素）：暖纸 `(246,241,231)`、夜墨 `(23,29,25)`；跟随系统在系统浅色时为暖纸、系统深色时为夜墨，两种状态都同时验证准备态与发射态。此机 `cmd uimode night yes` 被华为 UiModeManager 锁定忽略，测试通过真实系统设置“设置 › 显示和亮度 › 深色模式 › 全天开启”切换；结束后关回原值（`ui_night_mode=1`，`cmd uimode night` 为 no）。
- 430dp 逻辑宽度（`wm density 402`，1080/2.525dp）：在字号 1.3 下准备态与发射态均无横向溢出；结束后 `wm density reset`（恢复 480dpi）与 `font_scale=1.0`。

## 短时真实使用

以下短时真实使用记录来自评审修复前的构建；评审修复只重跑 UI 脚本与自动化，未重做四条真机链路。

设备：荣耀 8X（JSN-AL00a / Android 10）；手机 Wi-Fi 保持 2.4GHz（2417MHz，未改频段）；PC：Intel 8265 WLAN1（ifIndex 17，唯一上网网卡，全程未断开/重置/改配置），Realtek RTL8188EU WLAN2（ifIndex 4，专用 P2P 网卡）。Windows 端使用主工作树的 `feat/calm-helper` 已构建 `womic.exe`（ticket 09 收口版，未改 Windows 源码），使用隔离偏好文件、MSAA 默认动作与真实 WM_CHAR 字符输入驱动；手机通过 ADB 输入驱动。真实声音均关闭调试音（真实麦克风），由 PC 扬声器播放 440Hz 正弦、经手机麦克风采集、Opus/UDP 发送、Windows 写入 WO Mic 虚拟麦克风，再从虚拟麦克风设备以 48kHz/16bit 单声道回读 PCM 计算 RMS/峰值与 440Hz 功率（无静音基线：RMS −96.70 dBFS，440Hz −147.39 dBFS）：

1. **Wi-Fi**：手机显示等待电脑 `192.168.2.4:8125`（控制端口 8125，媒体端口自动随机）；Windows 选 Wi-Fi、填手机地址、连接 → 当前状态“正在接收。声音正在写入虚拟麦克风。”，输出“正在写入”。回读 PCM：环境声（无 PC 音调）RMS −57.58 dBFS；播放 440Hz 时 RMS −14.41 dBFS、峰值 −9.81 dBFS、440Hz −16.92 dBFS。手机停止确认后 Windows 回到“需要处理。没有连上手机。”（重新连接）。
2. **蓝牙**：使用已配对设备 `bbbb`（未重新配对/撤销授权）→ 手机“等待电脑 · 蓝牙”，Windows 选蓝牙→设备 `bbbb`→“连接蓝牙手机” → 正在接收/正在写入。PCM：RMS −13.22 dBFS、峰值 −8.33 dBFS、440Hz −10.53 dBFS。手机停止后 Windows 显示可重新连接。
3. **USB**：手机选 USB→开始，显示“等待电脑 · USB”；临时把 `adb.exe`/`AdbWinApi.dll`/`AdbWinUsbApi.dll` 放到 `womic.exe` 同目录供探测（结束后已删除），Windows 选 USB →找到 1 台已授权手机 →“连接 USB 手机”→ 正在接收/正在写入。PCM：RMS −12.96 dBFS、峰值 −8.21 dBFS、440Hz −10.14 dBFS。手机停止后 Windows 显示可重新连接。
4. **正式“手机建组、电脑加入”无线直连（两轮）**：手机选无线直连→开始，自动建组并显示组名（本次测试组）与口令（界面默认圆点掩码，读屏/日志不记录明文）；Windows 选无线直连（只列 WLAN2；WLAN 网卡因承载上网被禁用选择），用真实字符输入填组名/口令，点击“加入手机无线直连组” → 当前状态“正在接收。正在接收声音。”，输出“正在写入”。第一轮 PCM：RMS −12.42 dBFS、峰值 −7.56 dBFS、440Hz −16.94 dBFS；手机停止确认后 Windows 显示“需要处理。没有加入手机组。”（重新加入）。第二轮手机再次开始建组、Windows 再次加入并接收，PCM：RMS −11.97 dBFS、峰值 −7.09 dBFS、440Hz −13.44 dBFS；再次手机停止确认后回到准备态。未使用旧“电脑建组、手机加入”，未用隐藏 API，未删除既有组/系统持久组。

**网络前后**：

- 测试前默认 IPv4 路由只有 `ifIndex 17 WLAN → 192.168.2.1`；WLAN1 为 Up（connected，ExampleWiFi-5G）、WLAN2 为 Disconnected、无 IPv4、无默认路由。
- 直连两轮停止后，Windows/Realtek 仍给已断开的 WLAN2 残留 IPv4（192.168.49.164/24）与默认路由 `ifIndex 4 WLAN 2 → 192.168.49.1`（与 ticket 09 已登记的 Windows/Realtek 残留行为一致）；清理时仅重启 WLAN2（`Restart-NetAdapter -Name 'WLAN 2'`），随后默认 IPv4 路由恢复为只有 `ifIndex 17 WLAN → 192.168.2.1`，WLAN2 回到 Disconnected、无 IPv4、无默认路由。
- WLAN1 全程未断开/重置/改配置；无新增防火墙规则（主工作树 `womic.exe` 既有开发允许规则沿用）；未启动 Tailscale；未新建/撤销 OAuth；未删除持久直连组或使用隐藏 API 清组。
- 结束时手机 App 已 force-stop；Windows 客户端已关闭、无残留 `womic.exe`；临时复制到 `client/build` 的 ADB 文件已删除；手机系统设置已恢复：`font_scale=1.0`、`animator_duration_scale=1.0`、`transition_animation_scale=1.0`、`window_animation_scale=1.0`、`wm density=480`、深色模式全天开启关闭（`ui_night_mode=1`、`cmd uimode night` 为 no）；App 偏好恢复为暖纸、调试音开、音量 8、记住 Wi-Fi。

## 未覆盖 / 假设

1. **真实读屏软件未运行**：设备无 TalkBack 服务运行，未做人工听读；名称/状态/数值由 uiautomator 无障碍树与 Compose `semantics` 代码检查证明，`liveRegion` 的实际播报音量/时机未用读屏软件确认。滑杆的读屏名称在当前 Compose 的无障碍树中表现为聚焦 `SeekBar` 节点带一个含名称的子语义节点（` 推流音量，N 档 · …`），未在真实 TalkBack 会话中确认朗读顺序。
2. **人工听感未做**：真实声音以 PC 扬声器 440Hz 正弦经手机真实麦克风采集、Windows 虚拟麦克风回读 PCM 的 RMS/峰值/440Hz 功率客观核对；未评估音质、房间声学、蓝牙编码质量或长时间稳定性（票面只要求短时）。
3. **宽度覆盖**：真机物理宽度为 360dp（1080px/480dpi）；430dp 通过 `wm density 402` 逻辑缩放验证（360–430dp 之间未逐档实测）。430dp 检查为手工执行并已恢复密度，不在提交的 `appearance_a11y_ui.py` 自动流程内。
4. **跟随系统的系统深色**：此机系统夜间模式 `cmd uimode night` 被厂商锁定；通过设置页“显示和亮度 › 深色模式 › 全天开启”切换验证，未测试“定时开启”或自动日落模式。
5. **直连残留路由**：Windows/Realtek 在回滚后留下已断开 WLAN2 的 IPv4/默认路由是系统行为；本轮清理时重启了仅 WLAN2 网卡。产品只保证不再用残留地址拒绝再次加入（ticket 09 修复），不承诺清除系统残留路由。
6. **Windows 验收**：本轮仅以既定 Windows 客户端做四条真实链路的接收端，未重跑 Windows 全量自动化/UI 测试、未改 Windows 源码；Windows 侧完整结果仍以 ticket 09 记录为准。
7. **未 push、未合并、未创建 Release**；合并前需检查 `feat/calm-helper` 是否前进并重测。
8. **评审修复后的真机复测未重做**：USB 设备提示记忆、Windows 断流降级与直连回滚部分失败提示由单元/集成与 UI 自动化覆盖；Android 只重跑了 130% 可访问性脚本与辅助抽屉脚本，未重新走四条真实链路。
