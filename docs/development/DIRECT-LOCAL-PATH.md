# 无线直连 · 本地已验证路径的产品化契约（手机建组 + 电脑普通 WPA2-PSK 加入）

本文是 t1 需求契约：把 2026-12-08 在本机已跑通的 Wi-Fi Direct 通联路径，整理成 MicOpen 的产品化边界与可测判据，供 Android（t2）、Windows（t3）、本地验证（t4/t5）实现与验收使用。本文只定义契约，不含实现代码。

约束（全文适用）：不 push、不通过 GitHub Actions / SSH / Tailscale / Lab 通信、不新建 Release、不动凭据与 OAuth；本地验证入口是**单个本地脚本**，不是 CI workflow；`source/.github/workflows` 与 `source/.github/scripts` 本轮不改。`source/AGENTS.md` 的既有约定继续有效：作者实机确认前不创建 Release，CI 通过不代替实机复测。

## 1. 已验证事实基线（WorkBuddy 2026-12-08）

来源：`verification/reference/workbuddy-2026-12-08/.workbuddy/memory/2026-12-08.md`、`wifi_p2p/dualnic_plan.md`、`wifi_p2p/dualnic_evidence.md`（2026-12-16 自原 `<user-home>\WorkBuddy\2026-12-08-12-19-11` 迁入本工作区）。原始记录已收尾回滚，APK 与临时文件已删，本轮只引用其事实。

| 环节 | 已验证事实 |
|---|---|
| 手机 | 荣耀 8X（JSN-AL00a，Android 10 / EMUI 13，非 root）。`WifiP2pManager.createGroup()` **无参**建组成功，手机为 GO，组接口 `p2p-p2p0-0`，GO 地址 `192.168.49.1`；组 SSID 形如 `DIRECT-4X-bbbb`，口令由系统生成。 |
| 频段 | 手机普通 Wi-Fi 连 2.4GHz 网络后，无参建组的 GO 落在 2412 MHz。带 `WifiP2pConfig` 的建组重载与反射设频段在 EMUI 10 上均失败（无回调 / 字段不存在），**频段跟随手机自身 STA 连接**是唯一实测可行手段。 |
| 电脑 | Intel AC 8265（`WLAN`）保持 `ExampleWiFi-5G` / `192.168.2.12` 上网；Realtek RTL8188EU USB（`WLAN 2`，仅 2.4GHz，WPA2-PSK/CCMP，Concurrent Channels=1）以**普通 WPA2-PSK STA** 加入：profile（`WPA2PSK`+`AES`、`connectionMode=manual`、`autoSwitch=false`、`nonBroadcast=true`）只装到该接口，`netsh wlan connect name=… ssid=… interface="WLAN 2"`，得到 `192.168.49.164`。 |
| 连通 | `ping 192.168.49.1` 4/4、TTL=64；上网 `ping 223.5.5.5` 3/3；默认路由仍为 `192.168.2.1`（metric 35），P2P 默认路由 `192.168.49.1`（metric 55）不劫持。 |
| 防火墙 | Windows 防火墙三档全开且无对应入站规则时，手机→PC 入站被拦；加限定端口的入站规则后打通。 |
| 业务帧 | 该轮用自己的分帧协议（TCP 8899 / UDP 8900）验证了 TEXT / PING / FILE / AUDIO。这是**该轮自研协议**的证据，不是 MicOpen 协议的证据（见 §6.4）。 |
| 已排除 | PC 做 GO 不可行（UWP Publisher 无法指定接口、`hostednetwork` 不支持）；8265 单射频 Windows 驱动层屏蔽并发（Concurrent=0），单网卡加入 P2P 必然断网。 |

**该基线不证明**：MicOpen 的控制/媒体协议在这条链路上可用；其他手机 ROM 或网卡组合可用；手机未连 2.4GHz 时的行为；5GHz 双频 USB 网卡方案。

## 2. MicOpen 现状（实现必须尊重的既有边界）

- Android `WifiDirectTransport`（`android/app/src/main/java/com/miclink/open/WifiDirectTransport.kt`）：手机做**组客户端**（`groupOwnerIntent=0`、PBC），拒绝接管已有组，并在系统把手机分配为组主时报错退出；组形成后从 `group.interface` 读本机 IPv4，回调 `ready(address)`。
- `MicCaptureService.openServer(address)`：Direct 模式把 TCP 控制服务器（默认 8125）绑定到组接口地址；手机始终是 **TCP 服务端**，媒体为手机→电脑的 UDP（`UdpSender` 目标是电脑 TCP 连接的源地址 + CONFIG 协商的媒体端口）。
- Windows：`miclink-direct.dll`（ABI 3，C++/WinRT）负责发布自主组、用户确认、系统配对（`Custom.PairAsync` / `FromIdAsync` A/B）与端点；`--transport direct --connect` 等待手机；`transport_connect(mode=1)` 把 TCP 源地址绑定到直连本机地址；`engine.c` 的 UDP 媒体 socket 绑定 `INADDR_ANY`（随机端口或 `--media-port` 固定）。
- 实机现状（`verification/external-review/REPORT.md`、`docs/development/DIRECT-DIAGNOSTICS.md`）：OPPO Android 17 与华为 Android 10 均在**系统配对**阶段约 30 秒返回 `Failed(19)`，未入组、未取址、未开始音频握手。

## 3. 方向决定：与现有 WinRT 系统配对路径**并存**，不替换

| 项 | 决定 |
|---|---|
| 关系 | **并存**。现有「电脑发布自主组 + WinRT 系统配对 + 手机做组客户端」路径保持原样、文件不改（`client/direct/*`、现有 `WifiDirectTransport` 的 GC 行为）。新增「手机建组 + 电脑以普通 WPA2-PSK 加入指定无线网卡」（下称 **join 路径**）作为**独立显式入口**。 |
| 理由 | 失败集中在系统配对环节；join 路径不经过 WinRT 配对，也不要求电脑支持 Soft AP / Wi-Fi Direct GO。音频角色不变（手机仍是 TCP 服务端、电脑仍是 TCP 客户端），因此不需要改协议层。 |
| 单会话单方向 | 一次会话只允许一种建组方向。用户显式选择；**禁止**从 WinRT 路径自动回退到 join 路径，也**禁止**两端自动协商角色或同时建组。 |
| 不做的事 | 不合并两个方向的 UI 开关逻辑、不改 ABI 3、不改音频/控制协议、端口、编码与驱动。 |

## 4. 三端改动边界

### 4.1 Android（t2）

新增独立的 GO 传输实现，**不修改**现有 `WifiDirectTransport` 的组客户端行为。

必须：
- 用公开 API **无参** `createGroup()` 建组；不依赖反射、隐藏字段或厂商私有设置。带 `WifiP2pConfig` 的重载与显式频段只可作为后续单独验证的增强，默认路径必须是无参建组。
- 建组前 `requestGroupInfo`：已存在组则**不接管**，报错并提示用户在系统中断开（沿用现有保守策略）。
- 就绪条件：`requestConnectionInfo.isGroupOwner=true` **且** `requestGroupInfo` 非空 **且** 从 `group.interface` 对应 `NetworkInterface` 读到本机 IPv4；随后以该地址回调 `ready(address)`，由现有 `openServer(address)` 绑定 TCP 控制端口。**不得**使用 `WifiP2pGroup` 上不存在的 GO 地址属性，**不得**把手机 `wlan0`（路由器）地址当作组地址。
- 把 `group.networkName` 与 `group.passphrase` 展示在界面上，供用户在电脑侧输入；**日志不记录口令**（沿用现有「不记录 PIN 和密码」）。
- 复用 `DirectAttempt` 的串行检查 / 单次交付 / 有界等待（DHCP 期限沿用 20 秒）与 `DirectGroupOwnership` 的归属思路；GO 模式的归属证据是「本会话 `createGroup` 成功」，停止时只 `removeGroup` 本会话创建的组。
- 频段：提供「GO 频段跟随手机当前 Wi-Fi，建议手机连接 2.4GHz 网络」的可见提示；不承诺 API 强制。频段结论以电脑侧扫描与关联结果为准（§5）。
- 权限沿用 DIRECT 模式现有要求（附近 Wi-Fi 设备、旧系统定位、Android 17 本地网络权限）。

不得：改控制/媒体协议与端口；接管或删除既有组；清系统配对；重置全局 Wi-Fi；把组 SSID/口令写成常量。

### 4.2 Windows（t3）

新增 join 模式入口（CLI 与界面各自显式选择），**不调用** `miclink-direct.dll`，不改 ABI 3，不改音频管线与其它传输。

必须：
- **显式选择无线接口**：枚举无线接口并要求用户选择承担 P2P 的那一张；禁止自动挑选。默认**拒绝**当前承载默认路由 / 已连接互联网的接口（单网卡加入 P2P 会断网，已有实测依据）；若提供显式覆盖，必须在日志与证据中标注 `internet_nic_override=true` 及断网风险。
- Profile：`WPA2PSK` + `AES`、`connectionMode=manual`、`autoSwitch=false`，`nonBroadcast` 可切换；**只添加到所选接口**，不得添加到其它接口。
- 连接后有界等待该接口获得 IPv4，并把失败分类为：扫描不到 SSID（频段 / 隐藏 / 接口能力）、关联失败（口令或认证）、已关联但无 IPv4（DHCP）。
- 控制连接：TCP 连到手机组地址（默认期望 `192.168.49.1`，以手机界面显示的地址为准，不写死）端口沿用控制端口（默认 8125）；**源地址绑定**到所选接口的 P2P IPv4（沿用 `mode=1` 已有绑定逻辑）。
- 媒体：join 模式下 UDP 媒体 socket **绑定到 P2P 本机 IPv4**（不再 `INADDR_ANY`），对账端口 `media_port+1` 同理；建议使用固定 `--media-port` 以便防火墙放行。实现时必须复核对账通道的启用条件（当前按传输编号判断），不得让 join 模式静默失去对账通道。
- 防火墙：手机→电脑的 UDP 媒体入站需要放行。规则必须限定作用域（名称前缀 `MicLink-Direct-`，远端地址限组子网如 `192.168.49.0/24`）；需要管理员权限时显式提示。**应用本体不静默修改防火墙**；由本地入口脚本在显式开关下创建，并纳入回滚。
- 路由：默认不改 metric / 路由；仅当检测到 P2P 默认路由劫持上网时，才调整**所选接口**的 metric，并在回滚中还原。

不得：不带 `interface` 的 `netsh wlan disconnect`；禁用或删除上网网卡及其 profile；全局重置 Wi-Fi 或配对；把 profile 装到上网网卡；关闭防火墙或添加任意来源规则。

### 4.3 组凭据传递（v1 决定）

SSID 与口令由用户从手机界面读出、在电脑侧输入（带外人工传递）。v1 **不依赖** ADB / USB / 云 / 二维码。ADB 只用于验证取证，不进入产品路径。

### 4.4 不变的部分

音频与控制协议、端口、Opus 编码、虚拟麦克风驱动、现有 Wi-Fi / 热点 / USB / 蓝牙传输、日志与主题公共代码均不变。

## 5. 逐环节可测判据

每环节独立取证、独立结论；缺证据记 **BLOCKED（未验证）**，不得记 PASS。所有命令输出需保留原文与时间戳。

| 环节 | 通过判据 | 取证方式 | 失败归类 |
|---|---|---|---|
| ① 手机建组 | `createGroup` 成功回调；`requestGroupInfo` 非空且 `networkName` 形如 `DIRECT-…`；`isGroupOwner=true`；组接口（`p2p-*`）上读到本机 IPv4；手机界面显示 SSID 与口令；建组前无既有组被接管 | 手机应用日志（attempt / phase / 接口 / 地址，**不含口令**）；`adb shell ip -br addr`、`adb shell dumpsys wifi`（仅诊断） | 建组失败 / 已有组未断开 / 无组接口地址 |
| ② 2.4GHz 落频 | 电脑所选无线网卡能扫描到该 SSID，且信道属于 2.4GHz（信道 1–13 / 2412–2472 MHz）；手机侧频段记录与之一致 | 电脑 `netsh wlan show networks interface="<所选接口>" mode=bssid`；手机侧 `dumpsys wifi`（诊断，不作为唯一依据） | **频段不匹配**（GO 落 5GHz）。不得记为网卡或驱动故障 |
| ③ PC WPA2-PSK 加入 | 所选接口 `State=connected` 且 SSID 等于手机组 SSID；该接口持有组子网 IPv4（如 `192.168.49.x`）；上网网卡仍 `connected`、SSID 与 IP 不变；`route print` 中组子网为 on-link 且默认路由仍指向原网关；`ping -S <P2P_IP> <手机组地址>` 0% 丢包、TTL=64；`arp -a` 中对端 MAC 挂在所选接口 | `netsh wlan show interfaces`、`Get-NetIPAddress`、`route print -4`、`ping -S`、`arp -a`；加入前后各采一次上网连通 | 扫描不到 / 关联失败 / 无 IPv4 / **上网被中断（假共存）** |
| ④ TCP/UDP 通联 | 控制 TCP 连接建立，本地地址与远端地址**同属组子网**且本地地址不是上网网卡地址；手机→电脑 UDP 媒体在电脑绑定 P2P 地址的 socket 上收到；对账通道（`media_port+1`）可回执 | `netstat -ano` / `Get-NetTCPConnection`（含 PID 归属）；电脑与手机双端日志；必要时用 debug 探针做 TCP 回显 + 10 个有序 UDP 回显 | 链路未通 / 控制未建立 / 媒体无包（先查防火墙入站与绑定地址） |
| ⑤ 音频握手 | 手机控制服务器在组接口上接受连接；HELLO / CONFIG / START 完成且 CONFIG 携带媒体端口；`UdpSender` 目标为电脑 TCP 源地址；电脑收到 WO Mic 格式 C 媒体包，序号连续、无异常丢包；电脑侧虚拟麦克风有采集 | 手机日志（`packetsSent`、媒体目标）、电脑日志（媒体收包计数、对账报告、录音电平） | 握手未完成 / 握手完成但无媒体 / 媒体有但驱动无采集 |

## 6. 防误判判据

### 6.1 真实 P2P 组 vs 共享虚拟 WLAN / 路由器 LAN

必须**同时**满足，缺一即不得判通过：
1. 电脑所选接口关联的 SSID 等于手机 `group.networkName`（`DIRECT-` 前缀），而不是路由器 SSID、热点 SSID 或虚拟 WLAN。
2. 电脑所选接口 IPv4 与手机**组接口** IPv4 同属手机 GO 分配的子网且互不相同；不得用手机 `wlan0` 地址充当组地址。
3. 控制连接的本地与远端地址都在该子网内，且本地地址不是上网网卡地址。
4. `arp -a` 中对端 MAC 挂在所选接口；`ping` 对端 TTL=64（直连，未过路由器）。

以下一律**不得**记为本路径通过：两台 AVD 共享虚拟 WLAN 连通、同一路由器 LAN、手机热点、USB/ADB 端口转发、蓝牙。`docs/development/DIRECT-DIAGNOSTICS.md` 中「共享虚拟 WLAN 连通不能算 P2P 通过」的既有约定继续适用。

### 6.2 配对失败 vs 链路失败 vs 音频失败

- join 路径**不经过系统配对**。WinRT 路径的 `过程=GroupOwnerNegotiation`、`方式=1`、`Failed(19)`、`0x80070002`、约 30 秒耗时等字段**不适用于**本路径，不得用来解释本路径的失败；本路径的失败也不得记为「系统配对失败」。
- 三段分别记录、分别结论：**链路**（组 / 关联 / IPv4）→ **控制**（TCP 8125 连接与 HELLO/CONFIG/START）→ **媒体**（UDP 收包、序号、对账）。控制未建立时不得声称音频失败；控制已建立而媒体无包时只记媒体段失败（先查电脑防火墙入站、媒体端口与绑定地址），不得回退归因为建组或配对。
- 「扫描不到 SSID」与「关联失败」必须分开：前者指向频段 / 隐藏 / 接口能力，后者指向口令或认证。

### 6.3 本地对联 vs 云端 CI / 模拟器

- 每份证据必须带 scope 标签：`path=phone-go+pc-wpa2-join`、`physical=true`、`windows_pairing_tested=false`（本路径不测系统配对，恒为 false）、APK/EXE 的 SHA256 与提交、SDK/NDK/JDK 版本、网卡型号与驱动版本、手机型号与系统版本、接口名（运行时探测，不写死）。
- GitHub Actions、双 AVD 模拟、`direct-validation.yml`、`lab.yml`、Tailscale / Lab 的任何结果都**不得**作为本路径通过的证据；本路径没有云端入口。
- 本地脚本「跑完无报错」不等于实体通过：脚本必须输出每环节原始取证；缺证据记 BLOCKED。

### 6.4 协议不可移植

WorkBuddy 轮次的 TCP 8899 / UDP 8900 分帧（TEXT / PING / FILE / AUDIO）证据**不能**当作 MicOpen 控制或媒体协议通过的证据。MicOpen 必须用自己的控制握手、格式 C 媒体包与对账通道在这条链路上重新取证。

### 6.5 上网不中断（双条件，沿用该轮铁律）

P2P 连通与上网连通必须**成对**取证（同一时间窗口，建议间隔 < 60 秒），公网 ping 必须用 `-S <上网网卡地址>` 强制源 IP：

| P2P 连通 | 上网连通 | 结论 |
|---|---|---|
| 通 | 通 | PASS（真共存） |
| 通 | 不通 | FAIL（假共存，禁止判 PASS） |
| 不通 | 通 | FAIL |
| 不通 | 不通 | BLOCKED |

### 6.6 频段

「电脑能扫到 SSID」是必要非充分条件，必须继续确认关联成功且获得 IPv4。手机 GO 落 5GHz 时记为**频段不匹配**，不得记为网卡或驱动故障。

## 7. 本地验证入口契约（t4/t5）

- **单个本地脚本**，位于 `source/.github/` 之外（建议 `source/tools/direct-local/`），在 Windows 本机直接运行，优先兼容 PowerShell 5.1，不依赖 WSL、Python 或云端。**不得**新增或修改 `.github/workflows/*`、`.github/scripts/*`。
- 阶段：基线快照 → 预检（SDK / JDK / Gradle、adb 设备、无线接口清单与上网网卡识别、防火墙现状）→ 构建或复用 debug APK（复用必须校验 SHA256 与提交一致）→ 手机建组 → 电脑加入 → §5 判据 → 证据包 → 定向回滚。
- **fail-closed**：任一判据不满足即非零退出并写明失败环节；缺证据记 BLOCKED；不得用「无报错」代替判据。
- 脚本不得 push、不得调用 GitHub API、不得使用 SSH / Tailscale / Lab、不得创建 Release、不得读写凭据。
- 证据包内容：原始命令输出、时间戳、scope 标签、构件哈希、网卡与手机信息、回滚前后快照。

## 8. 定向回滚边界

**电脑（只针对所选 P2P 接口）**：断开该接口的 DIRECT 连接；删除该接口上以该组 SSID 命名的 profile；删除本次创建的 `MicLink-Direct-*` 防火墙规则；还原本次修改的接口 metric 或手工路由。**禁止**：不带 `interface` 的 `netsh wlan disconnect`；禁用 / 删除上网网卡或其 profile；`netsh wlan delete profile *`；全局重置 Wi-Fi 或配对。

**手机**：停止时只移除本会话创建的组；不接管、不删除既有组或无法确认归属的组；不清系统配对、不重置全局 Wi-Fi。残留持久组仅告警（该轮实测重启手机后消失）。

**代码**：join 路径是增量、显式入口；回滚 = 撤销增量提交或关闭新入口。`client/direct/*` 与现有 `WifiDirectTransport` 的组客户端行为保持不变；不改写 `feat/wifi-direct`、`feat/wifi-direct-phone-initiated` 的历史，不强推，不新建 Release。

**验证**：回滚后重采 after 快照，与 before 基线比对（沿用该轮 before/after 口径）。

## 9. 本机环境与 SDK 核对记录

SDK 路径：`<workspace>\.toolcache\android\sdk`（2026-12-16 自原 WorkBuddy `toolchain\sdk` 迁入）。核对方式：`sdkmanager --list_installed`（`JAVA_HOME` 指向 `.toolcache\android\jdk-17.0.9`）+ 各包 `source.properties`；本任务**未执行任何下载或安装**。

| 组件 | 要求 | 本机核对结果 |
|---|---|---|
| platforms;android-37.0 | 需要 | 已安装，Version 2（Android SDK Platform 37.0） |
| build-tools;36.0.0 | 需要 | 已安装，36.0.0 |
| cmake;3.22.1 | 需要 | 已安装，3.22.1 |
| ndk;28.2.13676358 | 需要 | 已安装，28.2.13676358 |
| 其它 | — | platform-tools 37.0.3、platforms;android-34（Version 3）、build-tools;34.0.0；`.temp` 为空，无 java / sdkmanager 进程 |
| cmdline-tools | — | 12.0，运行时会打印「SDK XML version 4」警告（与 `DIRECT-DIAGNOSTICS.md` 记录的 12.0 已知问题一致；本轮只做本地构建，不建 AVD） |

结论：四项 SDK 组件均已安装并核对通过。captain 的「安装完成」正式通知尚未收到，如与本记录不一致以通知为准。

其它工具链事实（影响 t2–t5，需 captain / 作者决定，本任务不安装）：

- 无 WSL；PATH 上无 `gcc` / `g++` / `clang` / `cl` / `cmake` / `ninja` / `python`；`Program Files` 下无 Visual Studio。`client/build.sh` 的 mingw 交叉编译路线与 `miclink-direct.dll` 的 VS2022 + C++/WinRT 路线在本机均不可用；join 路径不需要 WinRT，但仍需要 C 编译器才能编译 `client/`。
- Android：wrapper 要求 Gradle 9.3.1（迁移的 `toolchain` 内只有 Gradle 8.9），需联网下载；`android/app/src/main/cpp/opus/` 缺失，`dependencies/opus-1.6.1-reference.tar.gz` 可在本地解压使用；JDK 17 可用 `.toolcache\android\jdk-17.0.9`。
- ADB：`.toolcache\android\sdk\platform-tools\adb.exe`（1.0.41；与原 `hdb_tools\platform-tools\adb.exe` 哈希一致）。
- Python：仅有 DSH 运行时路径可用，不在 PATH。

## 10. 待确认事项

1. Windows 侧 C 编译器（mingw-w64 或 MSVC Build Tools）是否安装 —— 不解决则 t3/t4 无法在本地编译 Windows 客户端。
2. 是否允许 Gradle 9.3.1 联网下载；Opus 是否使用本地 1.6.1 包。
3. 实机手机是否仍为荣耀 8X（ADB 设备 `<device-serial>`），是否需要 OPPO 复测。
4. 第二张 USB 无线网卡（RTL8188EU）是否仍在本机；接口名必须运行时探测，不写死 `WLAN 2`。
5. v1 采用「人工读 SSID / 口令并输入」的带外传递是否接受。
6. 本地脚本是否允许以管理员权限创建限定作用域的防火墙规则。

## 11. 证据来源

- `source/AGENTS.md`、`source/docs/development/DIRECT-DIAGNOSTICS.md`、`source/docs/development/DIRECT-BRANCHES.md`、`source/docs/development/DIRECT-TESTING.md`、`source/docs/WIFI-DIRECT.md`、`source/docs/TRANSPORTS.md`、`source/docs/BUILD.md`
- `verification/external-review/REPORT.md`
- `source/android/app/src/main/java/com/miclink/open/{WifiDirectTransport,DirectAttempt,DirectGroupOwnership,MicCaptureService,UdpSender}.kt`、`source/client/src/{transport.c,engine.c}`、`source/client/direct/direct.h`
- `verification/reference/workbuddy-2026-12-08/.workbuddy/memory/2026-12-08.md`、`wifi_p2p/dualnic_plan.md`、`wifi_p2p/dualnic_evidence.md`
