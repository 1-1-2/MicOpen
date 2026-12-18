# 04 跨平台产品验收记录（Windows + Android）

日期：2026-12-19（Asia/Shanghai）

分支：`ticket/17-cross-platform-product-acceptance`

起点：`de8fd36`（`feat/calm-helper`，Windows 01–09、Android 10–16 及排版修复已合入）

> **状态：验收已完成，等待用户确认。** 未 push、未创建 Release；推送仍需用户单独授权。本记录不登记私有工作区、未入库证据目录或本机绝对路径；含口令的原始值未写入任何证据或本文档。临时环境操作（防火墙规则、ADB 副本、官方客户端配置、VC++ 运行库）见文末，均已恢复/删除（VC++ 运行库除外，见说明）。

## 1. 范围与结论摘要

按 04 规格做两端联合产品验收：主流程与关键异常文案、正式“手机建组、电脑加入”无线直连两轮、四种连接方式短时真实使用与真实采集质量、断网恢复、Android 与官方 WO Mic Windows 客户端互操作、第三方 WO Mic 驱动再分发合规、Ring Out / SpeexDSP AEC 真实手机/扬声器/房间尝试、字体与字号缩放，以及全量自动化回归与协议/端口/ABI/CI 审计。

结论：

- **自动化门槛全部通过**：Android 单元测试（app 276 + core 27 = 303，0 失败/0 跳过）、`:app:assembleDebug`；Windows `verify_architecture.ps1`（architecture 217、ui_model 570、font probe 0 失败、drvbridge 11、流式回放、媒体端口）、`test_ui.py`、`test_accessibility.py`、`test_layout.py`、`test_monitor_dsp.exe`、`test_monitor_host.exe` 全部 exit 0。
- **正式无线直连两轮通过**：手机建组并显示组名与掩码口令 → Windows 普通界面输入并只选 WLAN2 加入 →“正在接收” → 虚拟麦克风回读到 440Hz 真实声音 → 手机停止 → 再次建组/加入/接收/停止。WLAN1 全程未断开/重置/改配置；结束后默认 IPv4 路由只走 WLAN1，WLAN2 Disconnected、无有效 IPv4/默认路由。
- **四条连接链路短时真机通过**：Wi-Fi、蓝牙、USB、无线直连，真实麦克风 + PC 扬声器 440Hz；虚拟麦克风 PCM 回读均有明确 440Hz 信号（详见第 5 节）。
- **Android ↔ 官方 WO Mic Windows 客户端 Wi-Fi 互操作通过**（官方 6.4，仅 Wi-Fi 连接方式；BT/USB/P2P 未与官方客户端测试）。官方客户端显示 Connected/Wi-Fi，虚拟麦克风回读到 440Hz；官方客户端断开后手机回到等待；重连后再次收到；手机停止后官方客户端提示连接中止。
- **第三方驱动再分发合规检查通过**：仓库无第三方 SYS/INF/CAT；公开 v0.1.2 发布包无驱动文件；v0.1.2 的 `womic-drvinst.exe` 内嵌合法**空包**（`MICLDRV1`、ver=1、count=0）；许可文件未被修改。
- **字体/字号**：Windows 三套系统字体实测（SimSun 600 为 GDI 合成加粗，无独立 600 面，样本 missingGlyphs=0）；Android 系统无衬线字体在 130% 字号、360dp 下无横向溢出、关键标签完整，焦点环/方向键/主题/读屏语义脚本通过。
- **协议、端口、无线直连 ABI、CI 工作流未改动**：相对 04 起点 `3895bc9`，`.github/`、`docs/protocol/`、`android/core/`、`android/app/src/main/cpp/` 无差异；未发现隐藏 API 清理系统持久组。
- 其余未覆盖与风险见第 13 节；最终“可交付”仍以用户确认为准。

## 2. 构建、设备与环境

- Android：荣耀 8X（JSN-AL00a，Android 10，版本 `JSN-AL00a 10.0.0.168(C00E70R3P4)`）；屏幕 1080×2340 / 480dpi（360dp）；本分支评审修复后 `:app:assembleDebug` 产物，SHA-256 `aa36c87bdceeb5be4f38bf289a3b20496ba1328d9b477d6e37dbf3e3d9fcec8c`，覆盖安装（保留原数据）。
- Windows：Microsoft Windows 10 IoT Enterprise LTSC 10.0.19044；PC WLAN1 为 Intel Wireless-AC 8265（唯一上网网卡），WLAN2 为 Realtek RTL8188EU（仅用于无线直连）；WO Mic 虚拟麦克风驱动 Wolicheng Tech Ltd. 2.1.0.0（已安装）。
- Windows 客户端：本分支评审修复后 `client/build/womic.exe`（verify 重建），SHA-256 `8487a97f453162b47bf2968ecd840a34fee8cbe056a1d03a41faf94f78c1f68f`；`miclink-speex.dll` `de695d470da28fd674db4666baf52ba68150289eea296f515e6ff62548b2a26f`；`miclink-ringout.dll` `6d76d685cbe6ad5f11abb214ad9b076e96c18a46617f9c9773ca056ac20a2102`。
- 真机流程使用隔离的非敏感偏好文件（不写入用户现有偏好、不保存口令）；Windows UI 通过应用自身可访问性动作与真实的字符消息输入驱动，Android 通过 ADB 点击/方向键驱动；正式路径不使用命令行客户端或隐藏入口。

## 3. 主流程与关键异常走查

- **Android 准备态**：无记忆方式时显示“请选择一个连接方式”，点“开始采集”被“还不能开始：请选择方式。”拦下（130% 截图）；选择后显示“已选择 · 方式”和该方式专属说明/检查；运行中显示“正在发送 · 方式”；“停止采集”走确认弹窗并回到准备态。调试音开启时文案为“调试音 · 不打开麦克风、不经过系统效果”。
- **Android 发射态**：四站进度轨与“等待电脑 · 方式”→“正在发送 · 方式”；电平、推流音量档位、发送静音、只读启动条件等由现有测试和 130% 实机脚本覆盖；无原型演示/模拟系统控件。
- **Windows**：Wi-Fi 连接过程中实际观察到中间态 **“已连接 · 尚无媒体”**，随后才进入“正在接收。声音正在写入虚拟麦克风。”；停止手机后回到“需要处理。没有连上手机。”；直连停止后为“需要处理。没有加入手机组。”。未知读数显示“— / 无信号”；本地静音、手机推流 0 档、驱动未就绪等文案与行为由 `test_ui_model`（570 checks）、`test_ui.py`、`test_accessibility.py` 覆盖。
- **错误分层**：接入栏就地显示事实/下一步，原始错误码只在排查；`test_ui.py` 验证排查/复制诊断、口令不出现在诊断文本；Android 错误与排查由现有单元测试与 130% 脚本覆盖。

## 4. 正式无线直连（两轮，普通用户界面）

手机：选“无线直连”→ 开始采集，系统建组后界面显示组名 `DIRECT-mg-bbbb`，口令默认以圆点掩码显示，仅有“显示口令”按钮可临时明文；口令只读入内存，不落盘、不写日志、不写入证据。Windows：选“无线直连”，候选只列无线网卡，承载上网的 WLAN 被禁用选择，选中 **WLAN 2**；输入组名与口令后点“加入手机无线直连组”（未使用旧“电脑建组、手机加入”，未用命令行或隐藏入口）。

| 轮次 | 手机/Windows 结果 | 虚拟麦克风 440Hz 回读 |
|---|---|---|
| 第 1 轮 | 手机建组 → Windows 加入成功并显示“正在接收。正在接收声音。”→ 输出“正在写入” → 手机停止确认 → Windows“需要处理。没有加入手机组。” | RMS −14.77 dBFS、峰值 −10.57 dBFS、440Hz −13.48 dBFS（192000 样本） |
| 第 2 轮 | 手机再次开始建组 → Windows 再次加入（**无需重启 WLAN2**）→ 正在接收/正在写入 → 手机停止确认 | RMS −13.51 dBFS、峰值 −8.67 dBFS、440Hz −14.98 dBFS（192000 样本） |

- 两轮之间与结束后默认 IPv4 路由：测试前仅 `ifIndex 17 WLAN → 192.168.2.1`；直连回滚后 Windows/Realtek 仍可能给已断开的 WLAN2 留下 Deprecated IPv4/默认路由（既有系统残留）；有效路由到 `223.5.5.5` 始终走 WLAN1。清理时仅重启 **WLAN2**，之后默认路由只余 `ifIndex 17 WLAN → 192.168.2.1`，WLAN2 为 Disconnected、无有效 IPv4/默认路由；WLAN1 保持 Up、同一 SSID、同一 Private 配置。
- 无持久组清理操作：没有删除系统保存的直连持久组，没有调用隐藏 API；产品只移除本会话创建的组。
- 证据：两轮 Windows/手机截图、PCM 原始文件与汇总日志、网络前后快照（未入库私有验收区）。

## 5. 四种连接方式短时实测与真实采集质量

关闭 Android 调试音，使用手机真实麦克风；PC 扬声器播放 2 秒循环 440Hz 正弦，经手机采集、Opus/UDP（蓝牙/USB 为控制流）发送、Windows 解码写入 WO Mic 虚拟麦克风；从本机 ` 麦克风 (WO Mic Device)` 以 48 kHz / 16-bit / 单声道回读 PCM，计算 RMS、峰值与 440Hz 幅度。无流基线：RMS −96.70 dBFS、440Hz −146.84 dBFS。

| 连接方式 | Windows 状态/输出 | PCM 回读（4s，除注明外） | 手机停止后 Windows |
|---|---|---|---|
| Wi-Fi | 已连接·尚无媒体 → 正在接收 / 正在写入 | 环境声（无 PC 音调，3s）RMS −54.59、440Hz −110.63 dBFS；440Hz 时 RMS −12.03、峰值 −7.08、440Hz −13.16 dBFS | “需要处理。没有连上手机。” |
| 蓝牙（已配对设备，未重新配对） | 正在接收 / 正在写入 | RMS −15.52、峰值 −11.22、440Hz −16.40 dBFS | “需要处理。没有连上手机。” |
| USB（已授权，临时在客户端旁放 ADB 文件，结束后删除） | 正在接收 / 正在写入 | RMS −12.90、峰值 −8.05、440Hz −10.09 dBFS | “需要处理。没有连上手机。” |
| 无线直连第 1/2 轮 | 正在接收。正在接收声音。/ 正在写入 | 见第 4 节（RMS −14.77 / −13.51 dBFS） | “需要处理。没有加入手机组。” |

- 蓝牙用已配对设备 `bbbb`，未重新配对/撤销授权；USB 使用既有授权，不重置手机。
- Wi-Fi 环境声与 440Hz 对比说明采集不是固定合成音：调试音已关闭，440Hz 由真实麦克风拾取。
- 未评估长时间稳定性、语音音质主观听感、蓝牙编码质量；见第 13 节。

## 6. 断网恢复

方法：Wi-Fi 会话中（真实麦克风，PC 扬声器 440Hz；断网前 2s 回读 RMS −12.41 dBFS、440Hz −11.75 dBFS）**只对手机**执行 `svc wifi disable`（不碰 PC WLAN1），观察 18 秒后再 `svc wifi enable`。

- 原验收（评审修复前构建）观察到：断网 18 秒内手机界面回到“等待电脑 · Wi-Fi”，Windows 仍显示“正在接收。声音正在写入虚拟麦克风。”，约 18–20 秒（TCP 超时后）才自动转为“需要处理。没有连上手机。”并给出“重新连接”。该延迟已由评审修复处理（见下）。
- 评审修复后的当前实现：引擎在每帧到达/成功写入时记录时间戳（`EngineStats.last_frame_ms/last_inject_ms`），界面只在最新帧仍落在 `UI_MEDIA_STALE_MS`（1.5 秒）内时才显示“正在接收/正在写入”；有历史帧但断流后降级为“已连接 · 没有声音”/“没有收到声音”，主表回“— / 无信号”，恢复新帧后回到“正在接收/正在写入”。`test_ui_model` 覆盖“有历史帧→断流→降级→恢复”、边界、静音叠加、无线直连与“媒体在但写入停”的情况；`ui_state_input` 把真实引擎时间戳交给显示派生。本轮未重新执行真机断网复测，因此不把新的降级时间记作真机通过。
- 手机 Wi-Fi 恢复：系统自动关联到 `ExampleWiFi-5G`（5 GHz，5200 MHz）；之后通过系统 WLAN 设置选回已保存的 `ExampleWiFi`（2.4 GHz），`mWifiInfo` 验证 `SSID: ExampleWiFi ... Frequency: 2417MHz`。测试没有改 WLAN1；手机 Wi-Fi 关闭/开启是唯一的网络开关操作。
- 恢复操作走普通界面：停止手机旧会话并重新开始 Wi-Fi 采集（“等待电脑 · Wi-Fi”）→ Windows 点“重新连接” → “正在接收。声音正在写入虚拟麦克风。”→ 3s 回读 RMS −11.58 dBFS、440Hz −10.62 dBFS。自动重连默认关闭，因此本轮恢复是手动重试，没有观察到自动恢复；这与“自动重连默认关闭、手动断线不自动重连”的约定一致。
- 结论：断网后可恢复，WLAN1 未被触碰；评审修复前观察到的“仍显示正在接收约 18–20 秒”已通过按最新帧时间降级修正，并由 `test_ui_model` 覆盖；新降级行为尚未重新做真机断网复测。

## 7. Android 与官方 WO Mic Windows 客户端互操作

- 官方来源：<https://wolicheng.com/womic/download.html> 的 “WO Mic Installer for Windows”，下载地址 <https://wolicheng.com/womic/downloads/WOMicClientSetup6.4.exe>；下载到的文件 3,797,913 字节，SHA-256 `3e246a963e247f07c0c6ac01c2eb3989715f8a15f93491886107aacf89497f32`，官网标注 Client 6.4 / Driver 2.1.0.0；官网说明该安装器未签名（`Get-AuthenticodeSignature` 为 NotSigned）。
- 为不改动机器既有驱动/安装状态，没有运行安装器写入系统：用归档工具解出官方 `WOMicClient.exe` 与资源 DLL，在独立目录运行（未替换本项目的 `womic.exe`，未改动官方客户端/驱动包内容）。
- 官方客户端依赖 VC++ 运行库（x86）。本次从官网给出的 Microsoft 官方链接取得“Microsoft Visual C++ 2015-2019 Redistributable (x86) 14.29.30157”（SHA-256 `38c9437e6e9ef1db2671b3f0c879febec08521bd2c23231199f626b69ae1c65e`，Authenticode 签名者 Microsoft Corporation，状态 Valid）并安装到本机；这是唯一保留的系统安装项。
- 测试过程：手机本分支 APK 以 Wi-Fi 模式开始采集（真实麦克风，调试音关闭），等待于 `192.168.2.4:8125`；官方客户端通过自身 Connect 对话框选择 Wi-Fi 并填手机 IP，在官方客户端自身设置中配置控制端口 8125 / 媒体端口 5010，连接成功后状态栏显示**Connected · Wi-Fi**，TCP 8125 为 Established。测试期间仅临时为本机官方客户端可执行文件增加 UDP 5010 入站允许规则（私有网络/本地子网），结束后删除。
- 结果（虚拟麦克风 PCM，48 kHz/16-bit/mono）：未播放音调时 3s RMS −52.40、440Hz −96.56 dBFS；PC 扬声器播放 440Hz 时 4s RMS −14.03、峰值 −9.18、440Hz −11.33 dBFS。官方客户端用 Connection → Disconnect 后手机回到“等待电脑 · Wi-Fi”；重新连接再次成功并回读 3s RMS −13.75、440Hz −11.37 dBFS；手机点停止采集并确认后，官方客户端弹出“Connection aborted. Do you want to connect again?”（连接已中止，询问是否重连），手机回到准备态。
- 结论：**Android 本分支与官方 WO Mic Windows 客户端 6.4 的 Wi-Fi 互操作通过**（连接、持续收音、停止、重连）。官方客户端的蓝牙/USB/Wi-Fi Direct 方式未测试；官方 Android app 与本项目 Windows 接收端的组合不在本次范围。

## 8. 第三方 WO Mic 驱动再分发合规

- 仓库：`git ls-files` 中 `*.sys` / `*.cat` / `*.inf` 数量为 **0**；驱动相关只在 `client/tools/pack_driver.py`、`client/src/drvpkg.c` 等打包/管理代码与文档中。`client/res/drvpkg.bin`、`client/src/drvpkg_data.h` 为 `.gitignore` 忽略的生成物；干净构建在无 `WOMIC_DRIVER_DIR` 时用 `pack_driver.py --empty` 生成 16 字节空包（输出：`magic=MICLDRV1 ver=1 count=0`，往返校验 OK）。
- 公开 v0.1.2 发布合集（工作区现有 `MicOpen-v0.1.2-Android-Windows.zip`）：条目中没有 `.sys/.cat/.inf` 或官方 Setup；其 `womic-drvinst.exe` 内含 `MICLDRV1 ver=1 count=0` 空驱动包（唯一有效 blob），`womic.exe` 无内嵌驱动 blob。安装器为空包，不能单独安装驱动。
- `NOTICE.md` 与本项目 `LICENSE` 相对 04 起点无修改；`NOTICE.md` 明确第三方驱动不属于 MIT、公开源码不包含 SYS/INF/CAT/官方安装包；发布包保留 Opus/SpeexDSP/Ring Out 等许可与对应源码。
- 未修改许可、驱动包内容或官方客户端；工作区中不在 `source` 仓库内的第三方驱动参考资料仅用于维护者版本核对，不在 `source` 仓库/公开发布包中。
- 结论：**没有发现违规内置第三方驱动**；公开源码与 v0.1.2 发布产物符合现有说明。

## 9. Ring Out / SpeexDSP AEC 真实手机、扬声器、房间尝试

条件：荣耀 8X 置于 PC 旁（ADB 线连接），手机 Wi-Fi 采集真实麦克风；Windows 本机监听输出到系统默认扬声器（Realtek），监听音量 100%；PC 扬声器循环播放 440Hz；从虚拟麦克风回读手机收到的信号，比较监听原声（未处理）、Ring Out 与 SpeexDSP AEC。无人在场主观听音；只测这一套设备/房间布局、约数十秒。

- 监听关闭 + 440Hz：RMS −13.62、440Hz −11.91 dBFS（正常接收）。
- 开监听“原声”100%：出现真实声学回授/啸叫，5s 内削波（峰值 0.00 dBFS、RMS −2.98 dBFS）。
- Ring Out（重置后持续 440Hz 7s + 再测 5s）：前 2s RMS −1.56 → 后 2s −9.46 dBFS；下一次 5s RMS −7.11 dBFS、峰值不再为 0。啸叫被压低约 8–9 dB RMS，不再持续削波。纯持续 440Hz 也可能触发反馈判定/陷波（与模块说明一致）。
- SpeexDSP AEC（重置后）：
  - 默认 100 ms 延迟：8s RMS −3.13 dBFS、峰值 0.00 dBFS（仍削波）；末 2s −2.54 dBFS。
  - 170 ms：7s RMS −4.24 dBFS、峰值 0.00 dBFS（仍削波）；末 2s −3.87 dBFS。
  - 250 ms：7s RMS −3.11 dBFS、峰值 0.00 dBFS（仍削波）；末 2s −3.02 dBFS。
  - SpeexDSP 自身输出 “echo canceller started acting funny and got slapped (reset)” 警告。
- 结论：**Ring Out 在本轮真实循环中可观察地抑制啸叫；SpeexDSP AEC 在 100/170/250 ms 下没有压住本轮 100% 监听造成的啸叫，仍削波。** AEC 是实验模块，模块说明已写明不能保证效果；该结果作为真实房间负向证据与风险登记，**不能记为“AEC 真实房间通过”**，也不通过改算法来掩盖。未做人工主观听感（语音/音乐是否被误伤、音色变化、不同音量/距离、蓝牙设备切换）；不能据此判断 AEC 在其他位置/音量/延迟的值，也不能把合成测试当作真实房间结果。

## 10. 字体、字号、布局与可访问性

### Windows

- `font_probe.exe`（真实 Windows GDI 选面，verify 内自动运行）：Microsoft YaHei UI 请求 400/600 均选到同名字体，样本 missingGlyphs=0；Consolas 400/600 同名字体，missingGlyphs=0；SimSun/宋体系统只有 400 面，请求 600 得到**合成加粗**（28px 行墨迹 5892 vs 6965、hash 不同），样本 missingGlyphs=0；本机 `GetTextFaceW` 返回本地化面名“宋体”。
- `test_layout.py`（5 组 PASS）：1024×768 日/夜、1440×900 日间关键控件在窗口内、三栏有序且不被底栏覆盖；125% DPI（1280×960 物理）缩放正确；900×640 键盘聚焦“打开监听实验室”自动滚入视野。日/夜与 1440×900 截图已复核，关键文案无截断、无错字。
- `test_accessibility.py`（exit 0，全部通过）：MSAA 名称/角色/值/状态、Tab 焦点与焦点框、原生 EDIT 的 Tab/Esc、滑杆键盘、Space/默认动作切换、直连组名/口令隐藏时受保护、抽屉焦点循环与 Esc 归还、空闲接力句不声称写入；`test_ui.py` 另覆盖真实 SpeexDSP 的监听实验室路径。

### Android

- 系统无衬线字体（`CalmTypography.kt`）与 04 字号/字重规则由 `TypographyRulesTest` 等单测约束；无内嵌字体/网络字体。
- 真机 `android/verify/appearance_a11y_ui.py`（荣耀 8X，1080×2340 / 480dpi = 360dp）在评审修复后的新构建上重跑通过：`ALL ANDROID 16 APPEARANCE / ACCESSIBILITY UI CHECKS PASSED`（exit 0）。系统字号 1.0→1.3 时准备页说明“准备 · 从手机开始”宽 290→369px；360dp、130% 的准备态/发射态/滚动区无横向溢出，关键标签单行完整；焦点环像素计数 2480（顶栏“外观”入口）/6320（方式块）/10880（滑杆）/12912（发送静音）；方向键切方式、滑杆方向键/PageUp/PageDown 更新读屏名称、发送静音 D-pad 切换、停止确认均通过；暖纸 `(246,241,231)`、夜墨 `(23,29,25)` 在准备/发射态以及“跟随系统”浅/深色下均正确；读屏 `content-desc` 含采集主表/发送副表读数与无读数说明。顶栏已收口为品牌 + “外观/更多”，旧“连接/音源/高级”三段入口不再出现；`android/verify/aux_sheets_ui.py` 另通过（含旧页面能力在采集设置抽屉可达、帮助抽屉返回键只关抽屉）。结束后 font_scale/animator 恢复 1.0、深色模式关闭、密度 480、暖纸、音量 8；调试音由脚本 finally 恢复为脚本开始时的关，全部真机测试结束后再恢复为验收前偏好的开（见第 14 节）。
- 为使既有脚本在最终构建上稳定，修正了 `android/verify/appearance_a11y_ui.py` 的 `ensure_debug_tone`：当“调试音”标题已进入可访问树但可勾选行还未滚入时，继续向下滚动到含“440 Hz”的可勾选行再读取/切换。这只是验收脚本的滚动健壮性修复，不改产品行为或功能。
- 130% 下准备态、发射态、滚动区与抽屉均无横向溢出，关键标签（Wi-Fi/无线直连/蓝牙/USB/开始采集/停止采集/推流音量/发送静音/采集设置/本次连接/排查等）保持单行完整；细节与 430dp 手工证据见[Android 外观与可访问性验收记录](04-android-appearance-accessibility-acceptance.md)。本轮未重跑 430dp（沿用 16 号记录中的 `wm density 402` 手工检查）。
- 真实 TalkBack 未运行；读屏语义通过 uiautomator 无障碍树与单测检查。

## 11. 全量回归

工作目录 `<worktree>/android`，JDK 17、SDK、`--offline`：

| 检查 | 命令 | 结果 |
|---|---|---|
| Android 单元测试（无缓存） | `gradlew.bat :core:test :app:testDebugUnitTest --rerun-tasks --console=plain --offline` | **BUILD SUCCESSFUL**；app 276 + core 27 = 303 tests，0 failures/0 errors/0 skipped |
| Android debug APK | `gradlew.bat :app:assembleDebug --console=plain --offline` | **BUILD SUCCESSFUL**（APK SHA-256 见第 2 节） |
| Android 辅助抽屉 UI 脚本 | `ADB_SERIAL=<序列号> python3 verify/aux_sheets_ui.py` | `ALL AUX SHEET UI CHECKS PASSED`（exit 0；旧三段入口已移除、采集设置抽屉覆盖旧能力） |
| Android 130% / 可访问性 UI 脚本 | `ADB_SERIAL=<序列号> python3 verify/appearance_a11y_ui.py` | `ALL ANDROID 16 APPEARANCE / ACCESSIBILITY UI CHECKS PASSED`（exit 0，评审修复后重跑） |

工作目录 `<worktree>/client`，便携 Zig 0.17.1、Python 3.12：

| 检查 | 命令 | 结果 |
|---|---|---|
| 全量 verify | `powershell -NoProfile -ExecutionPolicy Bypass -File tools\verify_architecture.ps1 -Zig <zig> -Python <python>` | **PASSED**，exit 0：architecture 217 checks、test_ui_model 570 checks/0 failures、font probe PASS（0 failures）、drvbridge 11 checks、窗口模式拒绝 `--transport tcp`、流式回放、媒体端口端到端（`--no-wine`） |
| 既有 UI 自动化（真实 SpeexDSP） | `MICLINK_DPI=96 <python> monitor\test_ui.py build\womic.exe` | exit 0（含监控实验室模块切换、AEC、延迟/重置、排查、截图） |
| MSAA / 键盘 | `MICLINK_DPI=96 <python> monitor\test_accessibility.py build\womic.exe` | exit 0，`ALL ACCESSIBILITY CHECKS PASSED` |
| 布局 / DPI | `<python> monitor\test_layout.py build\womic.exe` | exit 0，`ALL LAYOUT/DPI CHECKS PASSED` |
| monitor DSP（真实 SpeexDSP） | `build\test_monitor_dsp.exe build\miclink-ringout.dll build\miclink-speex.dll` | `RESULT=PASS failures=0` |
| monitor host | `build\test_monitor_host.exe` | `RESULT=PASS` |

- `test_ui.py` 使用 DPI-aware 运行器与隔离偏好（`MICLINK_DPI=96`）；`MICLINK_SHOW_MONITOR` 等仅由既有测试脚本使用，不属于普通用户入口。
- 既有 04 状态、加入、绑定、回滚、权限检查在这些套件内全部通过（`test_architecture.c` 的 direct-join 本机绑定/失败回滚用例、Android `DirectSessionTest` 等）。

## 12. 协议、端口、无线直连 ABI、CI 与清理边界审计

- 04 改动范围 `3895bc9..HEAD` 内：`.github/`（CI 工作流/actions/脚本）无差异；`docs/protocol/`、`android/core/`、`android/app/src/main/cpp/` 无差异；控制端口默认 8125 与媒体端口（102 CONFIG）的协议说明/核心包化/编解码未改。
- `client/src/engine.c` 的 04 变化是启动单/生命周期、本地绑定（direct-join 的 P2P 地址绑定）、电平计量接缝与错误处理；`do_handshake` 仅移除未用局部变量，未改握手字节/端口/包格式。`TransportCapabilities` 新增字段是进程内能力交接，不是对外通信协议/ABI。
- 无线直连 ABI：未新增 DLL 导出/协议 ABI；正式加入复用既有 `join.c` 的公共 WLAN API 与既有 `miclink-direct.dll` 加载边界，仅新增内部会话封装与绑定地址传递。
- 清理边界：Android 只在 `DirectSession` 中通过 `mayRemoveCreated(interfaceName)` 调用平台 `removeGroup`，仅本会话 `createGroup` 成功且归属可确认时移除；无 `deletePersistentGroup`、`requestPersistentGroupInfo`、`wifi` shell 或 `setWifiEnabled` 等隐藏/系统持久组清理路径。Windows 仅回滚本次加入尝试创建/修改的 profile/规则（`WlanDeleteProfile` 只作用于本次 profile，受 `test_architecture.c` 回滚用例约束），不全局断开/不删其他网络配置。
- 未做旧反馈状态对账（范围外）；未创建 Release、未 push。

## 13. 未覆盖项与后续风险

1. **真实读屏软件未运行**：Windows 仅进程外 MSAA `IAccessible` 实测；UIA-only 读屏客户端可见性未验证。Android 未运行 TalkBack，只有 uiautomator 无障碍树与单测；`liveRegion` 实际播报未听。
2. **人工主观听感/房间条件**：四种连接与官方客户端互操作用 440Hz 与虚拟麦克风 PCM 客观核对；未评估语音自然度、音质、蓝牙编码质量、房间声学、小时级稳定性。Ring Out/AEC 见第 9 节。
3. **官方客户端互操作仅 Wi-Fi**：官方 6.4 的蓝牙/USB/Wi-Fi Direct 未测；仅用于外部验收，不在仓库/CI。官方安装器未签名是官网明示状态；本次未运行安装器，验证对象为解出的官方客户端与既有 2.1.0.0 驱动。
4. **驱动安装/UAC/重启、跨显示器 DPI 移动、真实驱动重装**未在本轮执行；驱动状态为既有已就绪。
5. **SimSun 600**：系统只有 400 面，600 为 GDI 合成粗体；字形与可读性需用户最终目视确认。
6. **直连残留路由**：Windows/Realtek 在回滚后可能给已断开 WLAN2 留 Deprecated IPv4/默认路由；产品不清理系统残留（也不应改其他网络），本轮仅重启 WLAN2 清理。再次选择/加入已由 ticket 09 修复支持。
7. **Android 430dp 未在本轮重跑**；沿用 16 号记录的密度模拟手工结果。系统“跟随深色”的定时/自动模式未测。
8. **断网恢复限制**：见第 6 节；未测小时级断线/休眠/路由器重启。
9. 新 worktree 首次构建需要从主工作树复制被忽略的本地依赖（Opus 源码/deps、构建产物模板），这些均未提交。
10. **断网后的界面降级**：原验收在修复前构建上观察到约 18–20 秒才降级；评审修复后改为按最新帧时间（1.5 秒阈值）降级为“已连接 · 没有声音”/“没有收到声音”，恢复后回到正在接收/写入。已由 `test_ui_model` 覆盖，尚未重新做真机断网复测。自动重连默认关闭，本轮恢复为手动重试。
11. **SpeexDSP AEC 真实房间负向证据**：100% 监听 + 近距离手机/扬声器时，100/170/250 ms 延迟都没有压住啸叫，仍削波（SpeexDSP 内部出现重置警告）；Ring Out 在相同条件下压低约 8–9 dB RMS 并停止削波。仅一次房间布局、无人工听感，不构成对所有房间/音量的结论，但本次不能把 AEC 记为真实房间通过。

## 14. 环境操作与恢复记录（未入库）

- 为仅本 worktree 的 `womic.exe` 临时添加私有网络/本地子网入站防火墙规则，测试结束删除；测试期间没有入站规则遗留在 WLAN1 上，也没有修改 WLAN1 配置。
- USB 实测时临时把 `adb.exe`/`AdbWinApi.dll`/`AdbWinUsbApi.dll` 放到 `womic.exe` 同目录供探测，结束后删除。
- 无线直连只使用 WLAN2；WLAN2 在本轮识别为 Private（既有设置，未再修改），结束后仅重启 WLAN2 清除系统残留路由，WLAN1 未动。
- 断网恢复测试只开关手机 Wi-Fi（`svc wifi disable/enable`），不改 WLAN1；恢复后确认手机回到原 2.4GHz SSID（系统在开启 Wi-Fi 时先自动连到 5GHz 的 `ExampleWiFi-5G`，随即通过系统 WLAN 设置选回已保存的 `ExampleWiFi` 并以 `mWifiInfo` 验证 2417MHz）；结束后手机 App force-stop，手机系统设置/偏好恢复为测试前值（font_scale 1.0、animator/transition/window 1.0、density 480、深色模式关闭、暖纸、调试音开、音量 8、记住 Wi-Fi）。
- 官方客户端测试：Microsoft VC++ x86 14.29.30157 运行库保留安装（官方 WO Mic 的前置依赖，Microsoft 签名有效）；官方客户端文件、下载的安装器与提取物只放在未入库的私有验收区；官方客户端临时防火墙规则已删除，测试写入的官方客户端 HKCU 配置已删除，官方进程已退出。

## 15. 确认状态

- 本票不替代用户确认：**等待用户确认**。
- 完成验收并获用户确认前不 push、不创建 Release；推送仍需用户单独授权。
