# 04 Windows 可访问性、窗口适配与验收记录

日期：2026-12-18 至 2026-12-19（Asia/Shanghai）

分支：`ticket/09-windows-accessibility-acceptance`（基线 `3a41105`）

> **状态**：自动化（全量 verify、570 项模型检查、MSAA/键盘自动化、布局/DPI、字体探针、真实 SpeexDSP 的 `test_ui.py` 与 monitor DSP/host 测试）已通过；桌面解锁后已完成 Wi-Fi、蓝牙、USB、正式“手机建组、电脑加入”四条短时真实使用，直连完成加入→接收→虚拟麦克风输出→停止→再次加入。剩余未覆盖项见文末。

## 交付内容

- `client/src/ui_a11y.c/.h`：MSAA `IAccessible` 提供者（`WM_GETOBJECT` + `LresultFromObject`）；与键盘焦点清单同源，暴露名称、角色、状态、值、描述与默认动作；口令隐藏为 `STATE_SYSTEM_PROTECTED` 且值为空，显示后才读真实文本；焦点/状态/值变化与 live region 通知。
- `client/src/main.c`、`app.h`、`ui_draw.c`：统一键盘焦点（Tab/Shift+Tab 环、焦点框、自动滚入视野、Space/Enter、方向键/PageUp/PageDown/Home/End、Esc 关闭抽屉并还原入口、原生 EDIT/COMBO 的 Tab/Esc/Enter 预处理）；`WM_DPICHANGED` 更新 DPI / 字体缓存 / 原生控件字体 / 布局，`MICLINK_DPI` 固定逻辑 DPI 保留；`OleInitialize`（成功才反初始化）。
- `client/src/ui_model.c` + `test_ui_model.c`：会话中驱动未就绪的诚实性修复。原实现运行中会走 `running/ST_STREAMING` 分支把接力句写成“声音正在写入虚拟麦克风”，同时输出栏又说没有输出。现在主状态优先 `DRIVER_NOT_READY`；不再声称写入，输出为“没有输出”并指向驱动；真实到达的主表读数保留并注明“主表仍在读；驱动未就绪，声音还没有写入虚拟麦克风”；可断开。新增 24 checks（7 种未就绪态 + 主表/输出/主操作）。
- **评审修复补记（2026-12-19）**：`ui_model.c` 增加媒体/写入新鲜度（`UI_MEDIA_STALE_MS`=1.5 秒，结合引擎 `last_frame_ms/last_inject_ms`）：断流或写入停止后降级为“已连接 · 没有声音”/“没有收到声音”，恢复后回到正在接收/正在写入；抽共享接力文案 helper 与驱动状态表；`join_session.c` 在取消/断开时保留终端回滚错误，`ui_model.c` 把“定向回滚部分失败（n）”连同 profile/规则/metric 残留风险呈现在主界面；`prefs.h` 记住上次 USB 设备序列号提示（不自动连接），`startup.c` 与设置抽屉如实显示；`main.c` 拆出 `ui_app_state.c`（应用状态适配/网卡候选）与 `ui_app_diag.c`（诊断现场与复制）。
- **真机验收中发现并修复的两处连接层缺陷**：
  - `client/src/transport.c`：GUI 在尚未开始任何会话时点“USB → 重新检查”，`transport_usb_probe` 直接调用 `socket()/adb_listening()`，而 Winsock 只在引擎启动时初始化，导致 `WSANOTINITIALISED`，界面误报“电脑上还没有 ADB”。现在探测自己持有 `WSAStartup/WSACleanup` 引用。
  - `client/src/join.c`：Windows/Realtek 在直连回滚后可能给已断开的 WLAN 2 留下 Deprecated IPv4 与默认路由。原逻辑把断开网卡上的残留路由当成“承载默认路由”，永久禁止再次选择；即使放行也会立即接受残留 IPv4 而以 WSA=10065 失败。现在枚举时忽略已断开网卡上的路由，且直连等待在确认所选网卡链路 Up 后才接受 IPv4（通过可选的 `MicJoinSystemApi.iface_link_up` 接缝；测试替身保持 NULL 以沿用原纯 IPv4 行为）。修复后“停止→再次加入”不再需要重启网卡即可成功；残留路由本身仍由 Windows 清理（最终清理时重启过 WLAN 2，见下）。
- `client/tools/font_probe.c` + `ui_draw.c/.h` 的 `ui_font_face_name` 接缝：探针复用产品 `ui_font`/`face_get`，检查真实系统选面与字形覆盖；不安装字体、不联网。`verify_architecture.ps1` 纳入字体探针（其余 UI 自动化单独运行）。
- `client/monitor/test_accessibility.py`（10 组 PASS）、`test_layout.py`（5 组 PASS）；`test_ui.py` 显式 DPI-aware 并使用隔离的 `MICLINK_PREFS_PATH`；`build.sh/.bat` 与 `verify_architecture.ps1` 加入 `ui_a11y.c`/`-loleacc`；`.gitignore` 忽略 `probe-results/`。

## 自动化验证（解锁后，最终构建）

| 检查 | 命令（工作目录 `client`；`<zig>`/`<python>` 为工具占位） | 结果 |
|---|---|---|
| 全量 verify | `powershell -NoProfile -ExecutionPolicy Bypass -File tools/verify_architecture.ps1 -Zig <zig> -Python <python>` | **PASSED**，exit 0：architecture 217 checks、test_ui_model 570 checks/0 failures、font probe PASS、drvbridge 11 checks、窗口模式拒绝 `--transport tcp`、stream transport replay、media port end-to-end（`--no-wine`） |
| 既有 UI 自动化（真实 SpeexDSP） | `MICLINK_DPI=96 <python> monitor\test_ui.py build\womic.exe` | **exit 0**，全量通过（含监听实验室模块切换、AEC 选择、延迟/重置/限幅/帮助窗口）；`gui-monitor.png` 显示“模块可用性：Ring Out 可用；SpeexDSP AEC 可用” |
| MSAA / 键盘 | `MICLINK_DPI=96 <python> monitor\test_accessibility.py build\womic.exe` | exit 0，10 组 PASS |
| 布局 / DPI | `<python> monitor\test_layout.py build\womic.exe` | exit 0，5 组 PASS |
| 系统字体 | `build\font_probe.exe`（verify 内自动构建运行） | `FONT PROBE PASSED (0 failure(s))` |
| monitor DSP（真实 SpeexDSP） | `build\test_monitor_dsp.exe build\miclink-ringout.dll build\miclink-speex.dll` | `RESULT=PASS failures=0` |
| monitor host（真实 SpeexDSP） | `build\test_monitor_host.exe` | `RESULT=PASS`（2 个活动输出端点，模块加载成功） |

评审修复后已重新运行上述全量 verify、`test_ui.py`、`test_accessibility.py`、`test_layout.py`，均 exit 0；Android 侧对应结果为 JVM 303 项、`assembleDebug`、`aux_sheets_ui.py`、`appearance_a11y_ui.py` 通过。本次未重做真机四链路、断网或驱动安装/UAC 实机项目。

说明：`test_monitor_dsp.exe` / `test_monitor_host.exe` 在本分支工作树用 Zig C++ 从 `client/monitor/test_dsp.cpp`、`test_host.cpp` 与 `build/monitor.o` 重新构建，再对本分支的 `miclink-ringout.dll` / 真实 `miclink-speex.dll` 运行通过。

`test_accessibility.py` 覆盖（真实 `womic.exe`）：MSAA 名称/角色/值/状态；Tab 焦点可视（像素变化 743）与 24 个可用停靠点循环（跳过禁用的“本地静音”）；原生 EDIT 中 Tab 经消息循环推进；本地增益与监听音量支持方向键/PageUp/PageDown/Home/End 并更新读屏值（含 100%·0.0 dB → 120%·+1.6 dB → 200%·+6.0 dB；监听音量 70→75→70→60→70→0→100）；Space 与 `accDoDefaultAction` 切换扩展增益；真实 WM_CHAR 输入直连组名和假口令，隐藏时受保护且无值、显示后可读；设置/排查抽屉 Tab 焦点循环与 Esc 归还焦点；空闲时读屏接力句不声称写入。

`test_layout.py` 覆盖：1024×768 日/夜、1440×900 日间关键控件在窗口内、三栏从左到右有序且不被底部条覆盖；`MICLINK_DPI=120`（物理 1280×960）整体缩放正确（连接按钮高 53 物理像素 vs 96-DPI 42）；900×640 最小窗口键盘聚焦“打开监听实验室”后自动滚入视野。

字体实测：Microsoft YaHei UI 与 Consolas 请求 400/600 均实际选到同名字体，样本 missingGlyphs=0；SimSun/宋体仅安装 400 面，GDI 请求 600 得到**合成加粗**（28px 行墨迹 5892 vs 6965、hash 不同），样本 missingGlyphs=0；中文系统 `GetTextFaceW` 返回本地化面名“宋体”（码点 U+5B8B U+4F53）。放大截图已作人工目视检查。

## 短时真实使用（2026-12-19 00:33–01:05）

设备：荣耀 8X（JSN-AL00a / Android 10，已安装 `com.miclink.open`，未重置/重装）；PC 为 Windows，WLAN 为 Intel 8265（ifIndex 17，唯一上网网卡），WLAN 2 为 Realtek RTL8188EU（ifIndex 4，专用 P2P 网卡）。

1. **Wi-Fi**：手机 Wi-Fi 采集（显示 192.168.2.4:8125，正在采集/电脑已连接）→ Windows 填手机地址并连接。为避免本工作树 exe 无入站规则，使用界面支持的固定媒体端口 5004；显示“正在接收。声音正在写入虚拟麦克风。”/输出“正在写入”，会话约 35 s、抖动 24 ms、丢包 0.0%。手机点停止并确认后会话结束。截图 `real-wifi-receiving.png`。
2. **蓝牙**：使用已配对设备（未重新配对）→ 手机蓝牙采集等待 → Windows 连接 →正在接收/正在写入；手机停止后结束。截图 `real-bt-receiving.png`。
3. **USB**：修复上述 Winsock 缺陷后，Windows 重新检查到已授权手机 → 连接 →正在接收/正在写入；手机停止后结束。测试期间临时把 adb.exe/AdbWin*.dll 放在 womic.exe 同目录并在结束后移除。截图 `real-usb-receiving.png`。
4. **正式手机建组、电脑加入（无线直连）**：手机选无线直连→手机建组→启动（2.4 GHz），显示组名/口令；Windows 仅选择 WLAN 2（WLAN 上网网卡被禁用选择），通过真实字符输入填组名与口令并加入。WLAN 2 网络类别原为 Public，导致 UDP 被系统拦截；测试期间将 **仅 WLAN 2** 设为 Private，并为该工作树 womic.exe 加一条窄入站允许规则（结束后已移除）。之后显示“正在接收。正在接收声音。”/输出“正在写入”。停止后再次启动手机建组并加入：修复后**无需重启 WLAN 2** 即再次加入并接收；截图 `real-direct-receiving.png`、`real-direct-rejoin-after-stop.png`。
5. **网络核对**：测试前默认 IPv4 路由只有 ifIndex 17 WLAN → 192.168.2.1；清理后同样只有 ifIndex 17 WLAN → 192.168.2.1（对 223.5.5.5 的有效路由为 ifIndex 17，接口 metric 35）。WLAN1 全程未断开/重置/改配置，保持 Up、Private、原 SSID。最终 WLAN 2 为 Disconnected、无 IPv4、无默认路由；临时防火墙规则已删除；手机 app 已 force-stop；无 womic 残留进程；未启动 Tailscale、未新建/撤销 OAuth、未删除持久直连组或使用隐藏 API 清组。

**残留/诚实记录**：直连回滚后 Windows/Realtek 可能保留 WLAN 2 的 Deprecated IPv4 与默认路由（断开状态下）。产品修复使该残留不再永久禁用 WLAN 2，且重连可成功；但残留路由本身仍需 Windows 自行清除或重启 WLAN 2（本轮最终清理时重启过 WLAN 2，随后路由表恢复为仅 WLAN1）。测试期间 WLAN 2 的 Private 设置与临时入站规则均为环境操作，未入库。

## 仍未覆盖

1. 真实读屏软件（NVDA / JAWS / 讲述人）未安装运行；验证的是进程外 `AccessibleObjectFromWindow` 对 MSAA `IAccessible` 的真实调用。UIAutomation `AutomationElement.FromHandle` 探针仅见两个原生子窗口（EDIT/COMBO），未见自绘 MSAA 子项；UIA-only 读屏客户端可见性未验证。
2. 跨显示器实际 DPI 移动未验证（仅单显示器；已验证 `MICLINK_DPI=120` 启动缩放）。
3. 未执行驱动安装/UAC/重启（本轮不需要，驱动状态为既有已就绪状态）。
4. SimSun 600 为 GDI 合成加粗，无独立 600 面；“可接受”为放大截图目视判断。
5. 未 push、未合并；合并前需检查 `feat/calm-helper` 是否前进并重测。
6. **评审修复后的真机复测未重做**：USB 设备提示记忆、断流降级、定向回滚部分失败提示由单元/集成与 UI 自动化覆盖；未在真机四链路/断网中重新走查，真实设备行为仍以原验收记录为准。
